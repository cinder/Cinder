#include "catch.hpp"

#include "cinder/Cinder.h"
#include "cinder/Filesystem.h"
#include "cinder/audio/msw/FileMediaFoundation.h"
#include "cinder/audio/Buffer.h"
#include "cinder/audio/Exception.h"
#include "cinder/audio/Source.h"
#include "cinder/audio/Target.h"

#include <windows.h>
#include <objbase.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <thread>
#include <vector>

using namespace std;
using namespace cinder;
using namespace cinder::audio;

#if defined( CINDER_MSW )

namespace {

fs::path makeUniqueTempWavPath( const string &tag )
{
	static atomic<uint64_t> sCounter{ 0 };
	uint64_t id = sCounter.fetch_add( 1 );
	string filename = "cinder_mf_" + tag + "_" + to_string( ::GetCurrentProcessId() ) + "_" + to_string( id ) + ".wav";
	return fs::temp_directory_path() / filename;
}

struct ScopedTempFile {
	fs::path path;
	~ScopedTempFile()
	{
		std::error_code ec;
		fs::remove( path, ec );
	}
};

// Generates a non-periodic multi-channel signal (linear ramp + frequency-swept chirp)
// so that shifting by any fractional or integer duration produces a large sample difference.
ci::audio::Buffer makeNonPeriodicBuffer( size_t totalFrames, size_t numChannels, size_t sampleRate )
{
	ci::audio::Buffer buf( totalFrames, numChannels );
	for( size_t i = 0; i < totalFrames; i++ ) {
		double t = double( i ) / double( sampleRate );
		double progress = double( i ) / double( totalFrames );
		for( size_t ch = 0; ch < numChannels; ch++ ) {
			double ramp = -0.6 + 1.2 * progress;
			double chirp = 0.25 * sin( 2.0 * 3.14159265358979323846 * ( 113.0 + 37.0 * ch + 180.0 * progress ) * t );
			if( ch % 2 == 1 )
				ramp = -ramp;
			buf.getChannel( ch )[i] = static_cast<float>( ramp + chirp );
		}
	}
	return buf;
}

double maxAbsDiff( const ci::audio::Buffer &a, size_t aOffset, const ci::audio::Buffer &b, size_t bOffset, size_t numFrames )
{
	REQUIRE( a.getNumChannels() == b.getNumChannels() );
	double maxErr = 0.0;
	for( size_t ch = 0; ch < a.getNumChannels(); ch++ ) {
		const float *pa = a.getChannel( ch ) + aOffset;
		const float *pb = b.getChannel( ch ) + bOffset;
		for( size_t i = 0; i < numFrames; i++ ) {
			REQUIRE( std::isfinite( pa[i] ) );
			REQUIRE( std::isfinite( pb[i] ) );
			maxErr = std::max( maxErr, (double)fabs( (double)pa[i] - (double)pb[i] ) );
		}
	}
	return maxErr;
}

struct WavFormatHeader {
	uint16_t formatTag = 0;
	uint16_t numChannels = 0;
	uint32_t sampleRate = 0;
	uint16_t bitsPerSample = 0;
};

WavFormatHeader readWavFmtChunk( const fs::path &path )
{
	ifstream file( path, ios::binary );
	REQUIRE( file.is_open() );

	char riff[12];
	file.read( riff, 12 );
	REQUIRE( file.good() );
	REQUIRE( memcmp( riff, "RIFF", 4 ) == 0 );
	REQUIRE( memcmp( riff + 8, "WAVE", 4 ) == 0 );

	while( file.good() ) {
		char chunkId[4];
		uint32_t chunkSize = 0;
		file.read( chunkId, 4 );
		file.read( reinterpret_cast<char *>( &chunkSize ), 4 );
		if( ! file.good() )
			break;

		if( memcmp( chunkId, "fmt ", 4 ) == 0 ) {
			REQUIRE( chunkSize >= 16 );
			vector<uint8_t> fmtData( chunkSize );
			file.read( reinterpret_cast<char *>( fmtData.data() ), chunkSize );
			REQUIRE( file.good() );

			WavFormatHeader hdr;
			memcpy( &hdr.formatTag, fmtData.data() + 0, 2 );
			memcpy( &hdr.numChannels, fmtData.data() + 2, 2 );
			memcpy( &hdr.sampleRate, fmtData.data() + 4, 4 );
			memcpy( &hdr.bitsPerSample, fmtData.data() + 14, 2 );
			return hdr;
		}
		file.seekg( static_cast<std::streamoff>( chunkSize + ( chunkSize & 1 ) ), ios::cur );
	}
	FAIL( "fmt chunk not found in WAV file" );
	return WavFormatHeader{};
}

void writeInt32PcmWav( const fs::path &path, const vector<int32_t> &interleavedSamples, uint16_t numChannels, uint32_t sampleRate )
{
	ofstream file( path, ios::binary );
	REQUIRE( file.is_open() );

	const uint16_t bitsPerSample = 32;
	const uint16_t blockAlign = numChannels * ( bitsPerSample / 8 );
	const uint32_t byteRate = sampleRate * blockAlign;
	const uint32_t dataSize = static_cast<uint32_t>( interleavedSamples.size() * sizeof( int32_t ) );
	const uint32_t riffSize = 36 + dataSize;
	const uint32_t fmtSize = 16;
	const uint16_t pcmTag = 1; // WAVE_FORMAT_PCM

	file.write( "RIFF", 4 );
	file.write( reinterpret_cast<const char *>( &riffSize ), 4 );
	file.write( "WAVE", 4 );
	file.write( "fmt ", 4 );
	file.write( reinterpret_cast<const char *>( &fmtSize ), 4 );
	file.write( reinterpret_cast<const char *>( &pcmTag ), 2 );
	file.write( reinterpret_cast<const char *>( &numChannels ), 2 );
	file.write( reinterpret_cast<const char *>( &sampleRate ), 4 );
	file.write( reinterpret_cast<const char *>( &byteRate ), 4 );
	file.write( reinterpret_cast<const char *>( &blockAlign ), 2 );
	file.write( reinterpret_cast<const char *>( &bitsPerSample ), 2 );
	file.write( "data", 4 );
	file.write( reinterpret_cast<const char *>( &dataSize ), 4 );
	file.write( reinterpret_cast<const char *>( interleavedSamples.data() ), dataSize );
	REQUIRE( file.good() );
}

} // anonymous namespace

TEST_CASE( "audio/msw/MediaFoundationInitializer cold concurrent startup" )
{
	// Generate a small standalone WAV via raw file I/O (without invoking Media Foundation)
	// so worker threads race cold Media Foundation startup on fresh threads with no external asset.
	ScopedTempFile temp{ makeUniqueTempWavPath( "cold_concurrent" ) };
	const uint32_t sr = 44100;
	const size_t totalFrames = 4410; // 0.1 s
	vector<int32_t> pcm32( totalFrames );
	for( size_t i = 0; i < totalFrames; i++ ) {
		double s = 0.5 * sin( 2.0 * 3.14159265358979323846 * 440.0 * double( i ) / double( sr ) );
		pcm32[i] = static_cast<int32_t>( std::llround( s * 2147483647.0 ) );
	}
	writeInt32PcmWav( temp.path, pcm32, 1, sr );
	const fs::path sourcePath = temp.path;

	// Shut down Media Foundation so all worker threads race cold initialization
	// and exercise per-thread COM initialization on fresh threads.
	audio::msw::MediaFoundationInitializer::shutdownMediaFoundation();

	const int numThreads = 4;
	atomic<int> readyCount{ 0 };
	atomic<bool> go{ false };
	atomic<int> succeeded{ 0 };
	vector<thread> threads;
	threads.reserve( numThreads );

	vector<string> threadErrors( numThreads );
	for( int t = 0; t < numThreads; t++ ) {
		threads.emplace_back( [&, t]() {
			// Balance COM initialization cleanly within the worker thread's normal scope
			struct ScopedComInit {
				bool initialized = false;
				ScopedComInit()
				{
					HRESULT hr = ::CoInitializeEx( nullptr, COINIT_MULTITHREADED );
					initialized = ( hr == S_OK || hr == S_FALSE );
				}
				~ScopedComInit()
				{
					if( initialized )
						::CoUninitialize();
				}
			} comInit;

			readyCount.fetch_add( 1 );
			while( ! go.load( std::memory_order_acquire ) )
				this_thread::yield();

			try {
				SourceFileRef sf = load( loadFile( sourcePath ) );
				ci::audio::BufferRef buf = sf->loadBuffer();
				if( ! buf || buf->getNumFrames() <= 1000 ) {
					threadErrors[t] = "unexpected frame count: " + to_string( buf ? buf->getNumFrames() : 0 );
					return;
				}
				// Verify actual non-zero decoded audio rather than an all-zero buffer
				float peak = 0.0f;
				const float *data = buf->getChannel( 0 );
				for( size_t i = 0; i < buf->getNumFrames(); i++ )
					peak = std::max( peak, fabsf( data[i] ) );
				if( peak > 0.01f )
					succeeded.fetch_add( 1 );
				else
					threadErrors[t] = "peak too low: " + to_string( peak );
			}
			catch( const std::exception &ex ) {
				threadErrors[t] = ex.what();
			}
			catch( ... ) {
				threadErrors[t] = "unknown exception";
			}
		} );
	}

	while( readyCount.load() < numThreads )
		this_thread::yield();
	go.store( true, std::memory_order_release );

	for( auto &th : threads )
		th.join();

	for( int t = 0; t < numThreads; t++ ) {
		INFO( "thread " << t << " error: " << threadErrors[t] );
		CHECK( threadErrors[t].empty() );
	}
	CHECK( succeeded.load() == numThreads );
}

TEST_CASE( "audio/msw/SourceFileMediaFoundation seek and target write" )
{
	SECTION( "fractional second seek lands on exact non-periodic samples" )
	{
		ScopedTempFile temp{ makeUniqueTempWavPath( "seek_nonperiodic" ) };
		const size_t sr = 44100;
		const size_t ch = 1;
		const size_t totalFrames = sr * 3; // 3.0 s

		ci::audio::Buffer expected = makeNonPeriodicBuffer( totalFrames, ch, sr );
		{
			auto target = TargetFile::create( temp.path, sr, ch, SampleType::INT_16 );
			target->write( &expected );
		}

		SourceFileRef source = load( loadFile( temp.path ) );
		source->setMaxFramesPerRead( sr );
		ci::audio::BufferRef truth = source->loadBuffer();
		REQUIRE( truth->getNumFrames() == totalFrames );

		const size_t targetFrame = size_t( 1.5 * (double)sr );
		const size_t truncatedFrame = size_t( 1.0 * (double)sr );

		// Prove the test signal genuinely distinguishes 1.5 s from 1.0 s
		double diffFromTruncated = maxAbsDiff( *truth, targetFrame, *truth, truncatedFrame, sr );
		REQUIRE( diffFromTruncated > 0.15 );

		source->seek( targetFrame );
		REQUIRE( source->getReadPosition() == targetFrame );

		ci::audio::BufferDynamic buf( sr, ch );
		size_t numRead = source->read( &buf );
		REQUIRE( numRead == sr );

		double errAtTarget = maxAbsDiff( buf, 0, *truth, targetFrame, numRead );
		double errAtTruncated = maxAbsDiff( buf, 0, *truth, truncatedFrame, numRead );
		INFO( "errAtTarget: " << errAtTarget << ", errAtTruncated: " << errAtTruncated );
		CHECK( errAtTarget < 0.001 );
		CHECK( errAtTruncated > 0.15 );

		// Public out-of-bounds seek leaves read position unchanged
		size_t posBefore = source->getReadPosition();
		source->seek( totalFrames + 12345 );
		REQUIRE( source->getReadPosition() == posBefore );

		// Direct backend performSeek out-of-bounds throws instead of corrupting state
		auto *mfSource = dynamic_cast<audio::msw::SourceFileMediaFoundation *>( source.get() );
		REQUIRE( mfSource != nullptr );
		CHECK_THROWS_AS( mfSource->performSeek( totalFrames + 12345 ), AudioFileExc );
	}

	SECTION( "multi-block write honors non-monotonic frameOffset independently of output position" )
	{
		ScopedTempFile temp{ makeUniqueTempWavPath( "write_offset_int16" ) };
		const size_t sr = 44100;
		const size_t ch = 2;
		const size_t blockFrames = 22050; // 0.5 s fractional duration per block
		const size_t totalFrames = blockFrames * 3;

		ci::audio::Buffer src = makeNonPeriodicBuffer( totalFrames, ch, sr );

		// Write blocks out of order [block 1, block 2, block 0] so frameOffset != cumulative output offset
		const size_t order[3] = { blockFrames, blockFrames * 2, 0 };
		{
			auto target = TargetFile::create( temp.path, sr, ch, SampleType::INT_16 );
			for( size_t offset : order )
				target->write( &src, blockFrames, offset );
		}

		// Build expected output buffer in the written order
		ci::audio::Buffer expected( totalFrames, ch );
		for( size_t i = 0; i < 3; i++ )
			expected.copyOffset( src, blockFrames, i * blockFrames, order[i] );

		// Prove repeating block 0 would fail loudly
		CHECK( maxAbsDiff( src, 0, expected, 0, blockFrames ) > 0.2 );

		SourceFileRef reread = load( loadFile( temp.path ) );
		REQUIRE( reread->getSampleRate() == sr );
		REQUIRE( reread->getNumChannels() == ch );

		ci::audio::BufferRef actual = reread->loadBuffer();
		REQUIRE( actual->getNumFrames() == totalFrames );
		CHECK( maxAbsDiff( *actual, 0, expected, 0, totalFrames ) < 0.001 );
	}

	SECTION( "target file stereo INT_24 and FLOAT_32 multi-block write round trips" )
	{
		const size_t sr = 48000;
		const size_t ch = 2;
		const size_t blockFrames = 12000; // 0.25 s blocks
		const size_t totalFrames = blockFrames * 3;
		ci::audio::Buffer expected = makeNonPeriodicBuffer( totalFrames, ch, sr );

		const SampleType types[] = { SampleType::INT_24, SampleType::FLOAT_32 };
		for( SampleType sampleType : types ) {
			ScopedTempFile temp{ makeUniqueTempWavPath( sampleType == SampleType::INT_24 ? "write_int24" : "write_f32" ) };
			{
				auto target = TargetFile::create( temp.path, sr, ch, sampleType );
				for( size_t offset = 0; offset < totalFrames; offset += blockFrames )
					target->write( &expected, blockFrames, offset );
			}

			WavFormatHeader hdr = readWavFmtChunk( temp.path );
			CHECK( hdr.numChannels == ch );
			CHECK( hdr.sampleRate == sr );
			if( sampleType == SampleType::INT_24 ) {
				CHECK( hdr.bitsPerSample == 24 );
				CHECK( ( hdr.formatTag == WAVE_FORMAT_PCM || hdr.formatTag == WAVE_FORMAT_EXTENSIBLE ) );
			}
			else {
				CHECK( hdr.bitsPerSample == 32 );
				CHECK( ( hdr.formatTag == WAVE_FORMAT_IEEE_FLOAT || hdr.formatTag == WAVE_FORMAT_EXTENSIBLE ) );
			}

			SourceFileRef reread = load( loadFile( temp.path ) );
			REQUIRE( reread->getSampleRate() == sr );
			REQUIRE( reread->getNumChannels() == ch );

			ci::audio::BufferRef actual = reread->loadBuffer();
			REQUIRE( actual->getNumFrames() == totalFrames );

			double err = maxAbsDiff( *actual, 0, expected, 0, totalFrames );
			INFO( "sampleType=" << (int)sampleType << ", maxErr=" << err );
			CHECK( err < ( sampleType == SampleType::INT_24 ? 2e-6 : 1e-6 ) );
		}
	}

	SECTION( "exact frame count preserved when duration does not divide 100ns ticks evenly" )
	{
		ScopedTempFile temp{ makeUniqueTempWavPath( "exact_4096_44100" ) };
		const size_t sr = 44100;
		const size_t totalFrames = 4096; // 4096 / 44100 s = 928798.185... ticks
		ci::audio::Buffer expected = makeNonPeriodicBuffer( totalFrames, 1, sr );
		{
			auto target = TargetFile::create( temp.path, sr, 1, SampleType::INT_16 );
			target->write( &expected );
		}

		SourceFileRef reread = load( loadFile( temp.path ) );
		CHECK( reread->getNumFrames() == totalFrames );
		ci::audio::BufferRef actual = reread->loadBuffer();
		REQUIRE( actual->getNumFrames() == totalFrames );
		CHECK( maxAbsDiff( *actual, 0, expected, 0, totalFrames ) < 0.001 );
	}

	SECTION( "32-bit integer PCM WAV decodes cleanly" )
	{
		ScopedTempFile temp{ makeUniqueTempWavPath( "read_int32_pcm" ) };
		const uint32_t sr = 48000;
		const uint16_t ch = 2;
		const size_t totalFrames = 4800;

		ci::audio::Buffer expected = makeNonPeriodicBuffer( totalFrames, ch, sr );
		vector<int32_t> pcm32( totalFrames * ch );
		for( size_t i = 0; i < totalFrames; i++ ) {
			for( size_t c = 0; c < ch; c++ ) {
				double v = std::max( -1.0, std::min( 1.0, (double)expected.getChannel( c )[i] ) );
				pcm32[i * ch + c] = static_cast<int32_t>( std::llround( v * 2147483647.0 ) );
			}
		}
		writeInt32PcmWav( temp.path, pcm32, ch, sr );

		SourceFileRef source = load( loadFile( temp.path ) );
		REQUIRE( source->getSampleRate() == sr );
		REQUIRE( source->getNumChannels() == ch );
		ci::audio::BufferRef actual = source->loadBuffer();
		REQUIRE( actual->getNumFrames() == totalFrames );
		CHECK( maxAbsDiff( *actual, 0, expected, 0, totalFrames ) < 1e-5 );
	}

	SECTION( "target file validates channel mismatch" )
	{
		ScopedTempFile temp{ makeUniqueTempWavPath( "write_bad_ch" ) };
		ci::audio::Buffer mono( 1024, 1 );
		mono.zero();

		auto target = TargetFile::create( temp.path, 44100, 2, SampleType::INT_16 );
		CHECK_THROWS_AS( target->write( &mono ), AudioFormatExc );
	}
}

#endif // defined( CINDER_MSW )
