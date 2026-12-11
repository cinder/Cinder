#include "catch.hpp"

#include "cinder/audio/msw/MswUtil.h"

#include <cstring>
#include <cstdint>
#include <string>
#include <vector>

using namespace std;
using namespace cinder::audio;
using namespace cinder::audio::msw;

// KSDATAFORMAT subformat GUID values (normally from ksmedia.h); defined locally
// to avoid initguid / header-ordering hazards in this translation unit.
static const GUID sSubFormatPcm		= { 0x00000001, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };
static const GUID sSubFormatIeeeFloat = { 0x00000003, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };

TEST_CASE( "audio/msw/MswUtil" )
{
	SECTION( "makeWaveFormat: FLOAT_32 non-extensible uses WAVE_FORMAT_IEEE_FLOAT" )
	{
		auto wfx = makeWaveFormat( SampleType::FLOAT_32, 44100, 2, 32, /* useExtensible = */ false );
		CHECK( wfx.Format.wFormatTag == WAVE_FORMAT_IEEE_FLOAT );
		CHECK( wfx.SubFormat == sSubFormatIeeeFloat );
		CHECK( wfx.Format.wBitsPerSample == 32 );
		CHECK( wfx.Format.nBlockAlign == 8 );
		CHECK( wfx.Format.nAvgBytesPerSec == 44100 * 8 );

		// non-extensible int remains PCM with cbSize == 0
		auto pcm = makeWaveFormat( SampleType::INT_16, 48000, 1, 16, false );
		CHECK( pcm.Format.wFormatTag == WAVE_FORMAT_PCM );
		CHECK( pcm.Format.cbSize == 0 );

		auto pcm24 = makeWaveFormat( SampleType::INT_24, 48000, 2, 24, false );
		CHECK( pcm24.Format.wFormatTag == WAVE_FORMAT_PCM );
		CHECK( pcm24.Format.cbSize == 0 );
		CHECK( pcm24.Format.wBitsPerSample == 24 );
		CHECK( pcm24.Format.nBlockAlign == 6 );

		// extensible variants
		auto extFloat = makeWaveFormat( SampleType::FLOAT_32, 48000, 2, 32, true );
		CHECK( extFloat.Format.wFormatTag == WAVE_FORMAT_EXTENSIBLE );
		CHECK( extFloat.SubFormat == sSubFormatIeeeFloat );
		CHECK( extFloat.Format.cbSize == sizeof( ::WAVEFORMATEXTENSIBLE ) - sizeof( ::WAVEFORMATEX ) );

		auto extPcm24 = makeWaveFormat( SampleType::INT_24, 48000, 2, 24, true );
		CHECK( extPcm24.Format.wFormatTag == WAVE_FORMAT_EXTENSIBLE );
		CHECK( extPcm24.SubFormat == sSubFormatPcm );
		CHECK( extPcm24.Samples.wValidBitsPerSample == 24 );

		// 24-bit valid samples inside a 32-bit container
		auto extPcm24In32 = makeWaveFormat( SampleType::INT_24, 48000, 2, 32, true );
		CHECK( extPcm24In32.Format.wBitsPerSample == 32 );
		CHECK( extPcm24In32.Samples.wValidBitsPerSample == 24 );
	}

	SECTION( "copyWaveFormat: full extensible round-trip" )
	{
		auto src = makeWaveFormat( SampleType::INT_16, 48000, 2, 16, true );

		::WAVEFORMATEXTENSIBLE dst;
		memset( &dst, 0, sizeof( dst ) );
		copyWaveFormat( src.Format, &dst.Format );

		CHECK( dst.Format.wFormatTag == src.Format.wFormatTag );
		CHECK( dst.Format.nChannels == 2 );
		CHECK( dst.Format.nSamplesPerSec == 48000 );
		CHECK( dst.Format.nBlockAlign == src.Format.nBlockAlign );
		CHECK( dst.Format.cbSize == src.Format.cbSize );
		CHECK( dst.Samples.wValidBitsPerSample == 16 );
		CHECK( dst.dwChannelMask == src.dwChannelMask );
		CHECK( dst.SubFormat == src.SubFormat );
	}

	SECTION( "copyWaveFormat: never writes past the source's declared extent" )
	{
		// A malformed / truncated extensible source that only declares cbSize extra bytes.
		// copyWaveFormat() must not read or write beyond sizeof(WAVEFORMATEX) + cbSize.
		auto src = makeWaveFormat( SampleType::INT_16, 48000, 2, 16, true );

		const WORD extraBytes = 4;
		vector<uint8_t> rawBuf( sizeof( ::WAVEFORMATEX ) + extraBytes, 0xEE );
		auto *truncSrc = reinterpret_cast<::WAVEFORMATEX *>( rawBuf.data() );
		*truncSrc = src.Format;
		truncSrc->cbSize = extraBytes;

		::WAVEFORMATEXTENSIBLE dst;
		memset( &dst, 0xAB, sizeof( dst ) ); // fill with canary

		copyWaveFormat( *truncSrc, &dst.Format );

		// everything past the copied extent must be untouched canary
		const auto *bytes = reinterpret_cast<const uint8_t *>( &dst );
		const size_t copiedExtent = sizeof( ::WAVEFORMATEX ) + extraBytes;
		for( size_t i = copiedExtent; i < sizeof( dst ); i++ ) {
			INFO( "byte at offset " << i << " was overwritten (copied past the source's declared extent)" );
			REQUIRE( bytes[i] == 0xAB );
		}
		CHECK( dst.Format.cbSize == extraBytes );

		// Oversized cbSize is clamped so destination cbSize matches bytes actually copied
		vector<uint8_t> oversizedBuf( sizeof( ::WAVEFORMATEXTENSIBLE ) + 32, 0xCC );
		auto *oversizedSrc = reinterpret_cast<::WAVEFORMATEXTENSIBLE *>( oversizedBuf.data() );
		*oversizedSrc = src;
		oversizedSrc->Format.cbSize = sizeof( ::WAVEFORMATEXTENSIBLE ) - sizeof( ::WAVEFORMATEX ) + 32;

		::WAVEFORMATEXTENSIBLE dstClamped;
		memset( &dstClamped, 0, sizeof( dstClamped ) );
		copyWaveFormat( oversizedSrc->Format, &dstClamped.Format );
		CHECK( dstClamped.Format.cbSize == sizeof( ::WAVEFORMATEXTENSIBLE ) - sizeof( ::WAVEFORMATEX ) );
	}

	SECTION( "waveFormatToString: each field printed once and truncated cbSize handled safely" )
	{
		auto wfx = makeWaveFormat( SampleType::FLOAT_32, 48000, 2, 32, true );
		string str = waveFormatToString( wfx );

		size_t pos = 0;
		int validBitsCount = 0;
		while( ( pos = str.find( ".Samples.wValidBitsPerSample:", pos ) ) != string::npos ) {
			validBitsCount++;
			pos += 5;
		}
		CHECK( validBitsCount == 1 );

		CHECK( str.find( ".dwChannelMask:" ) != string::npos );

		// Truncated extensible header must not read past cbSize
		::WAVEFORMATEX trunc = wfx.Format;
		trunc.cbSize = 4;
		string truncStr = waveFormatToString( trunc );
		CHECK( truncStr.find( "WAVE_FORMAT_EXTENSIBLE" ) != string::npos );
		CHECK( truncStr.find( ".SubFormat:" ) == string::npos );
	}

	SECTION( "secondsToHundredNanoSeconds: fractional, negative, and large seconds preserved" )
	{
		CHECK( secondsToHundredNanoSeconds( 1.9 ) == 19000000 );
		CHECK( secondsToHundredNanoSeconds( 0.5 ) == 5000000 );
		CHECK( secondsToHundredNanoSeconds( 2.25 ) == 22500000 );
		CHECK( secondsToHundredNanoSeconds( 10.0 ) == 100000000 );
		CHECK( secondsToHundredNanoSeconds( -1.5 ) == -15000000 );
		CHECK( secondsToHundredNanoSeconds( 3600.25 ) == 36002500000LL );
	}

	SECTION( "hundredNanoSecondsToSeconds: round trip" )
	{
		CHECK( hundredNanoSecondsToSeconds( 19000000 ) == Approx( 1.9 ).margin( 0.0001 ) );
		CHECK( hundredNanoSecondsToSeconds( 5000000 ) == Approx( 0.5 ).margin( 0.0001 ) );
	}

	SECTION( "frames <-> hundred nanoseconds round trip" )
	{
		const size_t frameCounts[] = { 64, 512, 1023 };
		for( size_t frames : frameCounts ) {
			::REFERENCE_TIME time = framesToHundredNanoSeconds( frames, 48000 );
			INFO( "frames: " << frames );
			REQUIRE( hundredNanoSecondsToFrames( time, 48000 ) == frames );
		}
	}
}
