/*
 Copyright (c) 2014, The Cinder Project

 This code is intended to be used with the Cinder C++ library, http://libcinder.org

 Redistribution and use in source and binary forms, with or without modification, are permitted provided that
 the following conditions are met:

    * Redistributions of source code must retain the above copyright notice, this list of conditions and
	the following disclaimer.
    * Redistributions in binary form must reproduce the above copyright notice, this list of conditions and
	the following disclaimer in the documentation and/or other materials provided with the distribution.

 THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED
 WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A
 PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
 ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED
 TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
 NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 POSSIBILITY OF SUCH DAMAGE.
*/

#include "cinder/Cinder.h"
#if ( _WIN32_WINNT >= _WIN32_WINNT_VISTA )

#include "cinder/audio/msw/FileMediaFoundation.h"
#include "cinder/audio/dsp/Converter.h"
#include "cinder/audio/Exception.h"
#include "cinder/Log.h"

#include <mfidl.h>
#include <mfapi.h>
#include <mfreadwrite.h>
#include <propvarutil.h>

#include <cmath>
#include <limits>
#include <mutex>

#pragma comment(lib, "mf.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "mfreadwrite.lib")

// TODO: try to minimize the number of copies between IMFSourceReader::ReadSample's IMFSample and loading audio::Buffer
// - currently uses an intermediate vector<float>
// - want to have minimal copies when loading a buffer for BufferPlayerNodeNode, so
// - this is on hold until audio::Converter is re-addressed

using namespace std;
using namespace ci;

namespace cinder { namespace audio { namespace msw {

bool MediaFoundationInitializer::sIsMfInitialized = false;

namespace {

std::mutex& getMfInitMutex()
{
	static std::mutex sMutex;
	return sMutex;
}

struct ScopedPropVariant {
	::PROPVARIANT value;

	ScopedPropVariant()
	{
		::PropVariantInit( &value );
	}
	~ScopedPropVariant()
	{
		::PropVariantClear( &value );
	}

	ScopedPropVariant( const ScopedPropVariant & ) = delete;
	ScopedPropVariant& operator=( const ScopedPropVariant & ) = delete;
};

struct ScopedMediaBufferLock {
	::IMFMediaBuffer*	mBuffer = nullptr;
	BYTE*				mData = nullptr;
	DWORD				mCurrentLength = 0;

	ScopedMediaBufferLock( ::IMFMediaBuffer *buffer, bool queryLength )
	{
		HRESULT hr = buffer->Lock( &mData, NULL, queryLength ? &mCurrentLength : NULL );
		if( FAILED( hr ) )
			throw AudioFileExc( "Failed to lock IMFMediaBuffer.", hr );
		mBuffer = buffer;
	}

	~ScopedMediaBufferLock()
	{
		if( mBuffer ) {
			HRESULT hr = mBuffer->Unlock();
			CI_ASSERT( SUCCEEDED( hr ) );
		}
	}

	ScopedMediaBufferLock( const ScopedMediaBufferLock & ) = delete;
	ScopedMediaBufferLock& operator=( const ScopedMediaBufferLock & ) = delete;
};

bool isFloatWaveFormat( const ::WAVEFORMATEX &wfx )
{
	if( wfx.wFormatTag == WAVE_FORMAT_IEEE_FLOAT )
		return true;
	if( wfx.wFormatTag == WAVE_FORMAT_EXTENSIBLE && wfx.cbSize >= sizeof( ::WAVEFORMATEXTENSIBLE ) - sizeof( ::WAVEFORMATEX ) ) {
		const auto &ext = reinterpret_cast<const ::WAVEFORMATEXTENSIBLE &>( wfx );
		return ext.SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
	}
	return false;
}

bool isPcmWaveFormat( const ::WAVEFORMATEX &wfx )
{
	if( wfx.wFormatTag == WAVE_FORMAT_PCM )
		return true;
	if( wfx.wFormatTag == WAVE_FORMAT_EXTENSIBLE && wfx.cbSize >= sizeof( ::WAVEFORMATEXTENSIBLE ) - sizeof( ::WAVEFORMATEX ) ) {
		const auto &ext = reinterpret_cast<const ::WAVEFORMATEXTENSIBLE &>( wfx );
		return ext.SubFormat == KSDATAFORMAT_SUBTYPE_PCM;
	}
	return false;
}

::GUID getMfAudioFormat( SampleType sampleType )
{
	switch( sampleType ) {
		case SampleType::INT_16:	return ::MFAudioFormat_PCM;
		case SampleType::INT_24:	return ::MFAudioFormat_PCM;
		case SampleType::FLOAT_32:	return ::MFAudioFormat_Float;
		default: break;
	}

	CI_ASSERT_NOT_REACHABLE();
	return MFAudioFormat_PCM;
}

size_t getBytesPerSample( SampleType sampleType )
{
	switch( sampleType ) {
		case SampleType::INT_16:	return 2;
		case SampleType::INT_24:	return 3;
		case SampleType::FLOAT_32:	return 4;
		default: break;
	}

	CI_ASSERT_NOT_REACHABLE();
	return 0;
}

} // anonymous namespace

// ----------------------------------------------------------------------------------------------------
// SourceFileMediaFoundation
// ----------------------------------------------------------------------------------------------------

SourceFileMediaFoundation::SourceFileMediaFoundation()
	: SourceFile( 0 ), mCanSeek( false ), mSeconds( 0 ), mReadBufferPos( 0 ), mFramesRemainingInReadBuffer( 0 )
{
}

SourceFileMediaFoundation::SourceFileMediaFoundation( const DataSourceRef &dataSource, size_t sampleRate )
	: SourceFile( sampleRate ), mDataSource( dataSource ), mCanSeek( false ), mSeconds( 0 ), mReadBufferPos( 0 ), mFramesRemainingInReadBuffer( 0 )
{
	MediaFoundationInitializer::initMediaFoundation();
	initReader();
}

SourceFileRef SourceFileMediaFoundation::cloneWithSampleRate( size_t sampleRate ) const
{
	auto result = make_shared<SourceFileMediaFoundation>( mDataSource, sampleRate );
	result->setupSampleRateConversion();

	return result;
}

SourceFileMediaFoundation::~SourceFileMediaFoundation()
{
}

size_t SourceFileMediaFoundation::performRead( Buffer *buffer, size_t bufferFrameOffset, size_t numFramesNeeded )
{
	CI_ASSERT( buffer->getNumFrames() >= bufferFrameOffset + numFramesNeeded );

	size_t readCount = 0;
	while( readCount < numFramesNeeded ) {
		// first drain any frames that were previously read from an IMFSample
		if( mFramesRemainingInReadBuffer ) {
			size_t remainingToDrain = std::min( mFramesRemainingInReadBuffer, numFramesNeeded );
			size_t writeOffset = bufferFrameOffset + readCount;
			buffer->copyOffset( mReadBuffer, remainingToDrain, writeOffset, mReadBufferPos );

			mReadBufferPos += remainingToDrain;
			mFramesRemainingInReadBuffer -= remainingToDrain;
			readCount += remainingToDrain;
			continue; // check if we've filled the requested number of frames
		}

		CI_ASSERT( ! mFramesRemainingInReadBuffer );

		mReadBufferPos = 0;
		bool endOfFile;
		size_t outNumFrames = processNextReadSample( &endOfFile );
		if( ! outNumFrames ) {
			if( endOfFile ) {
				// Whoops, IMFSourceReader::ReadSample() must of reported EOF before we reached the expected number of frames. I've seen this happen with mp3s.
				// - so we'll just zero out the remaining frames directly in the destination buffer.
				size_t remaining = numFramesNeeded - readCount;
				size_t writeOffset = bufferFrameOffset + readCount;
				for( size_t ch = 0; ch < buffer->getNumChannels(); ch++ )
					memset( buffer->getChannel( ch ) + writeOffset, 0, remaining * sizeof( float ) );

				readCount += remaining;
				break;
			}
			else {
				CI_LOG_W( "Could not read the expected number of samples: " << numFramesNeeded << ", readCount: " << readCount );
				break;
			}
		}
		else if( outNumFrames + readCount > numFramesNeeded ) {
			// if the IMFSample num frames is over the specified buffer size, 
			// record how many samples are left over and use up what was asked for.
			mFramesRemainingInReadBuffer = outNumFrames + readCount - numFramesNeeded;
			outNumFrames = numFramesNeeded - readCount;
		}

		size_t writeOffset = bufferFrameOffset + readCount;
		buffer->copyOffset( mReadBuffer, outNumFrames, writeOffset, 0 );

		mReadBufferPos += outNumFrames;
		readCount += outNumFrames;
	}

	return readCount;
}

void SourceFileMediaFoundation::performSeek( size_t readPositionFrames )
{
	if( ! mCanSeek ) {
		if( readPositionFrames == 0 && mReadPos == 0 )
			return;
		throw AudioFileExc( "SourceFileMediaFoundation: Source is not seekable." );
	}

	double positionSeconds = (double)readPositionFrames / (double)mSampleRate;
	if( readPositionFrames >= mFileNumFrames || positionSeconds > mSeconds )
		throw AudioFileExc( "SourceFileMediaFoundation: Seek position out of bounds." );

	LONGLONG position = secondsToHundredNanoSeconds( positionSeconds );
	ScopedPropVariant seekVar;
	HRESULT hr = ::InitPropVariantFromInt64( position, &seekVar.value );
	if( FAILED( hr ) )
		throw AudioFileExc( "SourceFileMediaFoundation: Failed to initialize seek PROPVARIANT.", hr );

	hr = mSourceReader->SetCurrentPosition( GUID_NULL, seekVar.value );
	if( FAILED( hr ) )
		throw AudioFileExc( "SourceFileMediaFoundation: IMFSourceReader::SetCurrentPosition() failed.", hr );

	mReadBufferPos = mFramesRemainingInReadBuffer = 0;
	mSeekTargetFrame = readPositionFrames;
	mPendingSeekTrim = true;
}

// TODO: test setting MF_LOW_LATENCY attribute
void SourceFileMediaFoundation::initReader()
{
	CI_ASSERT( mDataSource );
	mFramesRemainingInReadBuffer = 0;

	::IMFAttributes *attributes = nullptr;
	HRESULT hr = ::MFCreateAttributes( &attributes, 1 );
	if( FAILED( hr ) )
		throw AudioFileExc( "SourceFileMediaFoundation: Failed to create MF attributes.", hr );
	auto attributesPtr = ci::msw::makeComUnique( attributes );

	::IMFSourceReader *sourceReader = nullptr;

	if( mDataSource->isFilePath() ) {
		hr = ::MFCreateSourceReaderFromURL( mDataSource->getFilePath().wstring().c_str(), attributesPtr.get(), &sourceReader );
		if( FAILED( hr ) ) {
			string errorString = string( "SourceFileMediaFoundation: Failed to create SourceReader from URL: " ) +  mDataSource->getFilePath().string(); 
			if( hr == HRESULT_FROM_WIN32( ERROR_FILE_NOT_FOUND ) )
				errorString += ", file not found.";
			throw AudioFileExc( errorString, hr );
		}
	}
	else {
		mComIStream = ci::msw::makeComUnique( new ci::msw::ComIStream( mDataSource->createStream() ) );
		::IMFByteStream *byteStream = nullptr;
		hr = ::MFCreateMFByteStreamOnStream( mComIStream.get(), &byteStream );
		if( FAILED( hr ) )
			throw AudioFileExc( "SourceFileMediaFoundation: Failed to create MFByteStream.", hr );
		mByteStream = ci::msw::makeComUnique( byteStream );

		hr = ::MFCreateSourceReaderFromByteStream( byteStream, attributesPtr.get(), &sourceReader );
		if( FAILED( hr ) )
			throw AudioFileExc( "SourceFileMediaFoundation: Failed to create SourceReader from resource.", hr );
	}

	mSourceReader = ci::msw::makeComUnique( sourceReader );

	// get file's native format to pick preferred output subtype
	::IMFMediaType *nativeType = nullptr;
	::WAVEFORMATEX *nativeFormatRaw = nullptr;
	UINT32 formatSize = 0;
	hr = mSourceReader->GetNativeMediaType( MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, &nativeType );
	if( FAILED( hr ) )
		throw AudioFileExc( "SourceFileMediaFoundation: Failed to get native media type.", hr );
	auto nativeTypeUnique = ci::msw::makeComUnique( nativeType );

	hr = ::MFCreateWaveFormatExFromMFMediaType( nativeType, &nativeFormatRaw, &formatSize );
	if( FAILED( hr ) )
		throw AudioFileExc( "SourceFileMediaFoundation: Failed to create WAVEFORMATEX from native media type.", hr );
	unique_ptr<::WAVEFORMATEX, decltype( &::CoTaskMemFree )> nativeFormat( nativeFormatRaw, &::CoTaskMemFree );

	GUID outputSubType = MFAudioFormat_PCM; // default to PCM int, upgrade to float for 32-bit sources (float or int32)
	if( nativeFormat->wBitsPerSample == 32 )
		outputSubType = MFAudioFormat_Float;

	// set output type, which loads the proper decoder:
	::IMFMediaType *outputType = nullptr;
	hr = ::MFCreateMediaType( &outputType );
	if( FAILED( hr ) )
		throw AudioFileExc( "SourceFileMediaFoundation: Failed to create output media type.", hr );
	auto outputTypeRef = ci::msw::makeComUnique( outputType );
	hr = outputTypeRef->SetGUID( MF_MT_MAJOR_TYPE, MFMediaType_Audio );
	if( FAILED( hr ) )
		throw AudioFileExc( "SourceFileMediaFoundation: Failed to set major media type.", hr );
	hr = outputTypeRef->SetGUID( MF_MT_SUBTYPE, outputSubType );
	if( FAILED( hr ) )
		throw AudioFileExc( "SourceFileMediaFoundation: Failed to set output media subtype.", hr );

	hr = mSourceReader->SetCurrentMediaType( MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, outputTypeRef.get() );
	if( FAILED( hr ) )
		throw AudioFileExc( "SourceFileMediaFoundation: Failed to set current media type.", hr );

	// after the decoder is loaded, query the complete negotiated output type
	::IMFMediaType *completeOutputType = nullptr;
	hr = mSourceReader->GetCurrentMediaType( MF_SOURCE_READER_FIRST_AUDIO_STREAM, &completeOutputType );
	if( FAILED( hr ) )
		throw AudioFileExc( "SourceFileMediaFoundation: Failed to get complete output media type.", hr );
	auto completeOutputTypeUnique = ci::msw::makeComUnique( completeOutputType );

	::WAVEFORMATEX *formatRaw = nullptr;
	hr = ::MFCreateWaveFormatExFromMFMediaType( completeOutputType, &formatRaw, &formatSize );
	if( FAILED( hr ) )
		throw AudioFileExc( "SourceFileMediaFoundation: Failed to create WAVEFORMATEX from output media type.", hr );
	unique_ptr<::WAVEFORMATEX, decltype( &::CoTaskMemFree )> format( formatRaw, &::CoTaskMemFree );

	mNumChannels = format->nChannels;
	mSampleRate = format->nSamplesPerSec;
	if( mNumChannels == 0 || mSampleRate == 0 )
		throw AudioFormatExc( "SourceFileMediaFoundation: Negotiated output format has 0 channels or 0 sample rate." );

	if( isFloatWaveFormat( *format ) && format->wBitsPerSample == 32 ) {
		mSampleType = SampleType::FLOAT_32;
	}
	else if( isPcmWaveFormat( *format ) && format->wBitsPerSample == 24 ) {
		mSampleType = SampleType::INT_24;
	}
	else if( isPcmWaveFormat( *format ) && format->wBitsPerSample == 16 ) {
		mSampleType = SampleType::INT_16;
	}
	else {
		throw AudioFormatExc( "SourceFileMediaFoundation: Unsupported negotiated PCM format: " + waveFormatToString( *format ) );
	}

	mBytesPerSample = getBytesPerSample( mSampleType );
	mReadBuffer.setSize( getMaxFramesPerRead(), mNumChannels );

	// get seconds:
	ScopedPropVariant durationProp;
	hr = mSourceReader->GetPresentationAttribute( MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &durationProp.value );
	if( FAILED( hr ) || ( durationProp.value.vt != VT_UI8 && durationProp.value.vt != VT_I8 ) )
		throw AudioFileExc( "SourceFileMediaFoundation: Failed to get presentation duration.", hr );
	LONGLONG duration = ( durationProp.value.vt == VT_UI8 ) ? static_cast<LONGLONG>( durationProp.value.uhVal.QuadPart ) : durationProp.value.hVal.QuadPart;
	
	mSeconds = hundredNanoSecondsToSeconds( duration );
	double totalFrames = std::round( mSeconds * (double)mSampleRate );
	if( totalFrames < 0.0 || totalFrames >= static_cast<double>( numeric_limits<size_t>::max() ) )
		throw AudioFileExc( "SourceFileMediaFoundation: Audio duration exceeds representable frame count." );
	mNumFrames = mFileNumFrames = static_cast<size_t>( totalFrames );

	ScopedPropVariant seekProp;
	hr = mSourceReader->GetPresentationAttribute( MF_SOURCE_READER_MEDIASOURCE, MF_SOURCE_READER_MEDIASOURCE_CHARACTERISTICS, &seekProp.value );
	if( SUCCEEDED( hr ) && seekProp.value.vt == VT_UI4 ) {
		ULONG flags = seekProp.value.ulVal;
		mCanSeek = ( ( flags & MFMEDIASOURCE_CAN_SEEK ) == MFMEDIASOURCE_CAN_SEEK );
	}
	else {
		mCanSeek = false;
	}
}

size_t SourceFileMediaFoundation::processNextReadSample( bool *endOfFile )
{
	*endOfFile = false;

	while( true ) {
		::IMFSample *mediaSample = nullptr;
		DWORD streamFlags = 0;
		LONGLONG timeStamp = 0;
		HRESULT hr = mSourceReader->ReadSample( MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, NULL, &streamFlags, &timeStamp, &mediaSample );
		if( FAILED( hr ) )
			throw AudioFileExc( "SourceFileMediaFoundation: IMFSourceReader::ReadSample() failed.", hr );

		auto samplePtr = ci::msw::makeComUnique( mediaSample );

		if( streamFlags & MF_SOURCE_READERF_ERROR )
			throw AudioFileExc( "SourceFileMediaFoundation: IMFSourceReader reported stream error." );
		if( streamFlags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED ) {
			CI_LOG_W( "type change unhandled" );
			return 0;
		}
		if( streamFlags & MF_SOURCE_READERF_ENDOFSTREAM ) {
			mPendingSeekTrim = false;
			*endOfFile = true;
			return 0;
		}
		if( ! samplePtr ) {
			if( streamFlags & MF_SOURCE_READERF_STREAMTICK )
				continue;
			// out of samples
			return 0;
		}

		DWORD bufferCount = 0;
		hr = samplePtr->GetBufferCount( &bufferCount );
		if( FAILED( hr ) )
			throw AudioFileExc( "SourceFileMediaFoundation: IMFSample::GetBufferCount() failed.", hr );
		if( bufferCount == 0 )
			return 0;

		CI_ASSERT( bufferCount == 1 ); // just looking out for a file type with more than one buffer.. haven't seen one yet.

		// get the buffer
		::IMFMediaBuffer *mediaBuffer = nullptr;
		hr = samplePtr->ConvertToContiguousBuffer( &mediaBuffer );
		if( FAILED( hr ) || ! mediaBuffer )
			throw AudioFileExc( "SourceFileMediaFoundation: IMFSample::ConvertToContiguousBuffer() failed.", hr );
		auto mediaBufferPtr = ci::msw::makeComUnique( mediaBuffer );

		ScopedMediaBufferLock bufferLock( mediaBufferPtr.get(), true );
		BYTE *audioData = bufferLock.mData;
		DWORD audioDataLength = bufferLock.mCurrentLength;

		size_t numChannels = mNumChannels;
		size_t numFramesRead = audioDataLength / ( mBytesPerSample * numChannels );

		// After a seek, compressed codecs (e.g. MP3/AAC) may return frames starting before the requested timestamp.
		// Discard frames preceding mSeekTargetFrame so reads begin accurately at the seek target.
		size_t trimFrames = 0;
		if( mPendingSeekTrim ) {
			if( timeStamp >= 0 ) {
				size_t sampleStartFrame = hundredNanoSecondsToFrames( timeStamp, mSampleRate );
				if( sampleStartFrame + numFramesRead <= mSeekTargetFrame )
					continue;
				if( sampleStartFrame < mSeekTargetFrame )
					trimFrames = mSeekTargetFrame - sampleStartFrame;
			}
			mPendingSeekTrim = false;
		}

		size_t keptFrames = numFramesRead - trimFrames;
		const BYTE *trimmedAudioData = audioData + trimFrames * mBytesPerSample * numChannels;

		mReadBuffer.setNumFrames( keptFrames );

		if( mSampleType == SampleType::FLOAT_32 ) {
			const float *sourceFloatSamples = (const float *)trimmedAudioData;
			if( numChannels == 1 )
				memcpy( mReadBuffer.getData(), sourceFloatSamples, keptFrames * sizeof( float ) );
			else
				dsp::deinterleave( sourceFloatSamples, mReadBuffer.getData(), mReadBuffer.getNumFrames(), numChannels, keptFrames );
		}
		else if( mSampleType == SampleType::INT_16 ) {
			const int16_t *sourceInt16Samples = (const int16_t *)trimmedAudioData;
			dsp::deinterleave( sourceInt16Samples, mReadBuffer.getData(), mReadBuffer.getNumFrames(), numChannels, keptFrames );
		}
		else if( mSampleType == SampleType::INT_24 ) {
			const char *sourceInt24Samples = (const char *)trimmedAudioData;
			if( numChannels == 1 )
				dsp::convertInt24ToFloat( sourceInt24Samples, mReadBuffer.getData(), keptFrames );
			else
				dsp::deinterleaveInt24ToFloat( sourceInt24Samples, mReadBuffer.getData(), mReadBuffer.getNumFrames(), numChannels, keptFrames );
		}
		else
			CI_ASSERT_NOT_REACHABLE();

		return keptFrames;
	}
}

// From what I can tell, there is no straightforward way to ask Media Foundation for a list of extensions that relate to the decoders it supports
// So instead we create the list by hand, with microsoft's supported audio formats webpage as reference: http://msdn.microsoft.com/en-us/library/windows/desktop/dd757927(v=vs.85).aspx 
// To note, I tried MFTEnumEx and was able to get a list of GUID's for codecs, but not extensions. Also, it appears this method is unavailable in Windows Runtime.
// static
vector<std::string> SourceFileMediaFoundation::getSupportedExtensions()
{
	vector<std::string> result;
	result.push_back( "3g2" );
	result.push_back( "3gp2" );
	result.push_back( "3gp" );
	result.push_back( "3gpp" );
	result.push_back( "m4a" );
	result.push_back( "m4v" );
	result.push_back( "mp4v" );
	result.push_back( "mp4" );
	result.push_back( "m2ts" );
	result.push_back( "asf" );
	result.push_back( "wm" );
	result.push_back( "wmv" );
	result.push_back( "wma" );
	result.push_back( "aac" );
	result.push_back( "adt" );
	result.push_back( "adts" );
	result.push_back( "mp3" );
	result.push_back( "wav" );
	result.push_back( "avi" );
	result.push_back( "ac3" );
	result.push_back( "ec3" );
	return result;
}

// ----------------------------------------------------------------------------------------------------
// TargetFileMediaFoundation
// ----------------------------------------------------------------------------------------------------

TargetFileMediaFoundation::TargetFileMediaFoundation( const DataTargetRef &dataTarget, size_t sampleRate, size_t numChannels, SampleType sampleType, const std::string &extension )
	: TargetFile( sampleRate, numChannels, sampleType ), mStreamIndex( 0 )
{
	MediaFoundationInitializer::initMediaFoundation();

	::IMFSinkWriter *sinkWriter = nullptr;
	HRESULT hr = ::MFCreateSinkWriterFromURL( dataTarget->getFilePath().wstring().c_str(), NULL, NULL, &sinkWriter );
	if( FAILED( hr ) ) {
		string errorString = string( "TargetFileMediaFoundation: Failed to create SinkWriter from URL: " ) +  dataTarget->getFilePath().string(); 
		if( hr == HRESULT_FROM_WIN32( ERROR_FILE_NOT_FOUND ) )
			errorString += ", file not found.";
		throw AudioFileExc( errorString, hr );
	}

	mSinkWriter = ci::msw::makeComUnique( sinkWriter );

	mSampleSize = getBytesPerSample( mSampleType );
	const auto bitsPerSample = 8 * mSampleSize;
	const auto blockAlignment = mNumChannels * mSampleSize;
	const auto averageBytesPerSecond = mSampleRate * blockAlignment;

	// Set the output media type.

	IMFMediaType *mediaType = nullptr;
	hr = ::MFCreateMediaType( &mediaType );
	if( FAILED( hr ) )
		throw AudioFileExc( "TargetFileMediaFoundation: Failed to create media type.", hr );
	auto mediaTypeManaged = ci::msw::makeComUnique( mediaType );

	const ::GUID audioFormat = getMfAudioFormat( mSampleType );
	if( FAILED( hr = mediaType->SetGUID( MF_MT_MAJOR_TYPE, MFMediaType_Audio ) )
		|| FAILED( hr = mediaType->SetGUID( MF_MT_SUBTYPE, audioFormat ) )
		|| FAILED( hr = mediaType->SetUINT32( MF_MT_AUDIO_SAMPLES_PER_SECOND, static_cast<UINT32>( mSampleRate ) ) )
		|| FAILED( hr = mediaType->SetUINT32( MF_MT_AUDIO_BITS_PER_SAMPLE, static_cast<UINT32>( bitsPerSample ) ) )
		|| FAILED( hr = mediaType->SetUINT32( MF_MT_AUDIO_BLOCK_ALIGNMENT, static_cast<UINT32>( blockAlignment ) ) )
		|| FAILED( hr = mediaType->SetUINT32( MF_MT_AUDIO_AVG_BYTES_PER_SECOND, static_cast<UINT32>( averageBytesPerSecond ) ) )
		|| FAILED( hr = mediaType->SetUINT32( MF_MT_AUDIO_NUM_CHANNELS, static_cast<UINT32>( mNumChannels ) ) )
		|| FAILED( hr = mediaType->SetUINT32( MF_MT_ALL_SAMPLES_INDEPENDENT, 1 ) )
		|| FAILED( hr = mediaType->SetUINT32( MF_MT_FIXED_SIZE_SAMPLES, 1 ) ) )
	{
		throw AudioFileExc( "TargetFileMediaFoundation: Failed to configure output media type.", hr );
	}

	hr = mSinkWriter->AddStream( mediaType, &mStreamIndex );
	if( FAILED( hr ) )
		throw AudioFileExc( "TargetFileMediaFoundation: Failed to add stream to SinkWriter.", hr );

	// Tell the sink writer to start accepting data.
	hr = mSinkWriter->BeginWriting();
	if( FAILED( hr ) )
		throw AudioFileExc( "TargetFileMediaFoundation: Failed to begin writing.", hr );
}

TargetFileMediaFoundation::~TargetFileMediaFoundation()
{
	if( mSinkWriter && mNumFramesWritten > 0 ) {
		HRESULT hr = mSinkWriter->Finalize();
		CI_VERIFY( hr == S_OK );
	}
}

void TargetFileMediaFoundation::performWrite( const Buffer *buffer, size_t numFrames, size_t frameOffset )
{
	if( ! buffer )
		throw AudioFileExc( "TargetFileMediaFoundation: Null buffer." );
	if( buffer->getNumChannels() != mNumChannels )
		throw AudioFormatExc( "TargetFileMediaFoundation: Buffer channel count (" + to_string( buffer->getNumChannels() ) + ") does not match target channel count (" + to_string( mNumChannels ) + ")." );
	if( frameOffset > buffer->getNumFrames() || numFrames > buffer->getNumFrames() - frameOffset )
		throw AudioFileExc( "TargetFileMediaFoundation: Write frame range out of bounds." );

	const uint64_t bytesPerFrame = static_cast<uint64_t>( mNumChannels ) * static_cast<uint64_t>( mSampleSize );
	if( bytesPerFrame > 0 && static_cast<uint64_t>( numFrames ) > static_cast<uint64_t>( numeric_limits<DWORD>::max() ) / bytesPerFrame )
		throw AudioFileExc( "TargetFileMediaFoundation: Write byte size exceeds DWORD limit." );
	const DWORD bufferSizeBytes = static_cast<DWORD>( static_cast<uint64_t>( numFrames ) * bytesPerFrame );

	// create media sample
	::IMFSample *mediaSample = nullptr;
	HRESULT hr = ::MFCreateSample( &mediaSample );
	if( FAILED( hr ) )
		throw AudioFileExc( "TargetFileMediaFoundation: Failed to create media sample.", hr );

	auto samplePtr = ci::msw::makeComUnique( mediaSample );

	const LONGLONG sampleTime = secondsToHundredNanoSeconds( (double)mNumFramesWritten / (double)mSampleRate );
	const LONGLONG endTime = secondsToHundredNanoSeconds( (double)( mNumFramesWritten + numFrames ) / (double)mSampleRate );
	const LONGLONG sampleDuration = endTime - sampleTime;
	if( FAILED( hr = mediaSample->SetSampleDuration( sampleDuration ) )
		|| FAILED( hr = mediaSample->SetSampleTime( sampleTime ) ) )
	{
		throw AudioFileExc( "TargetFileMediaFoundation: Failed to set sample timing.", hr );
	}

	// create media buffer and fill with audio samples.
	::IMFMediaBuffer *mediaBuffer = nullptr;
	hr = ::MFCreateMemoryBuffer( bufferSizeBytes, &mediaBuffer );
	if( FAILED( hr ) )
		throw AudioFileExc( "TargetFileMediaFoundation: Failed to create memory buffer.", hr );
	auto mediaBufferPtr = ci::msw::makeComUnique( mediaBuffer );

	if( FAILED( hr = mediaBuffer->SetCurrentLength( bufferSizeBytes ) ) )
		throw AudioFileExc( "TargetFileMediaFoundation: Failed to set memory buffer length.", hr );

	if( FAILED( hr = mediaSample->AddBuffer( mediaBuffer ) ) )
		throw AudioFileExc( "TargetFileMediaFoundation: Failed to add buffer to media sample.", hr );

	{
		ScopedMediaBufferLock bufferLock( mediaBuffer, false );
		BYTE *audioData = bufferLock.mData;

		const float *sourceData = buffer->getData() + frameOffset;
		if( mSampleType == SampleType::FLOAT_32 ) {
			float *destFloatSamples = (float *)audioData;
			if( mNumChannels == 1 )
				memcpy( destFloatSamples, sourceData, numFrames * mSampleSize );
			else
				dsp::interleave( sourceData, destFloatSamples, buffer->getNumFrames(), mNumChannels, numFrames );
		}
		else if( mSampleType == SampleType::INT_16 ) {
			int16_t *destInt16Samples = (int16_t *)audioData;
			dsp::interleave( sourceData, destInt16Samples, buffer->getNumFrames(), mNumChannels, numFrames );
		}
		else if( mSampleType == SampleType::INT_24 ) {
			char *destInt24Samples = (char *)audioData;
			if( mNumChannels == 1 )
				dsp::convertFloatToInt24( sourceData, destInt24Samples, numFrames );
			else
				dsp::interleaveFloatToInt24( sourceData, destInt24Samples, buffer->getNumFrames(), mNumChannels, numFrames );
		}
		else
			CI_ASSERT_NOT_REACHABLE();
	}

	hr = mSinkWriter->WriteSample( mStreamIndex, mediaSample );
	if( FAILED( hr ) )
		throw AudioFileExc( "TargetFileMediaFoundation: Failed to write sample.", hr );

	mNumFramesWritten += numFrames;
}

// ----------------------------------------------------------------------------------------------------
// MediaFoundationImpl (Startup / Shutdown)
// ----------------------------------------------------------------------------------------------------

// static
void MediaFoundationInitializer::initMediaFoundation()
{
	// COM initialization is per-thread. If the caller already initialized COM on this thread
	// (e.g. via a scoped CoInitializeEx/CoUninitialize), leave their apartment untouched;
	// otherwise initialize COM via Cinder's helper so bare worker threads work out of the box.
	::APTTYPE aptType = APTTYPE_CURRENT;
	::APTTYPEQUALIFIER aptQualifier = APTTYPEQUALIFIER_NONE;
	HRESULT aptHr = ::CoGetApartmentType( &aptType, &aptQualifier );
	if( aptHr == CO_E_NOTINITIALIZED || ( SUCCEEDED( aptHr ) && aptQualifier == APTTYPEQUALIFIER_IMPLICIT_MTA ) )
		ci::msw::initializeCom();

	std::lock_guard<std::mutex> lock( getMfInitMutex() );
	if( ! sIsMfInitialized ) {
		HRESULT hr = ::MFStartup( MF_VERSION );
		if( FAILED( hr ) )
			throw AudioFileExc( "Failed to initialize Media Foundation.", hr );
		sIsMfInitialized = true;
	}
}

// static
void MediaFoundationInitializer::shutdownMediaFoundation()
{
	std::lock_guard<std::mutex> lock( getMfInitMutex() );
	if( sIsMfInitialized ) {
		HRESULT hr = ::MFShutdown();
		CI_ASSERT( SUCCEEDED( hr ) );
		sIsMfInitialized = false;
	}
}

} } } // namespace cinder::audio::msw

#endif // ( _WIN32_WINNT >= 0x0600 )