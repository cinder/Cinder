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

#if( _WIN32_WINNT >= 0x0600 ) // Requires Windows Vista+

#include "cinder/audio/msw/ContextWasapi.h"
#include "cinder/audio/msw/DeviceManagerWasapi.h"
#include "cinder/audio/msw/MswUtil.h"
#include "cinder/audio/Context.h"
#include "cinder/audio/SampleType.h"
#include "cinder/audio/dsp/Dsp.h"
#include "cinder/audio/dsp/RingBuffer.h"
#include "cinder/audio/dsp/Converter.h"
#include "cinder/audio/Exception.h"
#include "cinder/msw/CinderMsw.h"
#include "cinder/CinderAssert.h"
#include "cinder/Log.h"
#include "cinder/Utilities.h"

#include <Audioclient.h>
#include <mmdeviceapi.h>
#include <avrt.h>
#pragma comment(lib, "avrt.lib")

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <memory>
#include <thread>

#if( _WIN32_WINNT >= 0x0A00 ) // Windows 10
	#define HAVE_AUDIO_CLIENT_3
#endif

//#define LOG_XRUN( stream )	CI_LOG_I( stream )
#define LOG_XRUN( stream )	    ( (void)( 0 ) )
//#define LOG_AUDIOCLIENT( stream )	CI_LOG_I( stream )
#define LOG_AUDIOCLIENT( stream )	    ( (void)( 0 ) )
#define ASSERT_HR_OK( hr ) CI_ASSERT_MSG( hr == S_OK, hresultToString( hr ) )

using namespace std;

namespace cinder { namespace audio { namespace msw {

namespace {

const size_t RINGBUFFER_PADDING_FACTOR = 2;

enum class WasapiSampleFormat {
	FLOAT_32,
	INT_32,
	INT_24_IN_32,
	INT_24,
	INT_16
};

// According to the docs, the only guaranteed way to find an acceptable format is to try IAudioClient::IsFormatSupported() repeatedly until you find one.
// - PKEY_AudioEngine_DeviceFormat docs state that it should not be used for the format in exclusive mode as it still might not be acceptable.
// - Documentation on 'Device Formats' recommends that we try all possible formats as both WAVEFORMATEXTENSIBLE and WAVEFORMATEX.
struct PossibleFormat {
	WasapiSampleFormat	mSampleFormat;
	size_t				mBitsPerSample;
	size_t				mValidBitsPerSample;
	bool				mUseExtensible;
};

const array<PossibleFormat, 8> possibleFormats = { {
	{ WasapiSampleFormat::FLOAT_32,		32, 32, true },
	{ WasapiSampleFormat::INT_32,		32, 32, true },
	{ WasapiSampleFormat::INT_32,		32, 32, false },
	{ WasapiSampleFormat::INT_24_IN_32,	32, 24, true },
	{ WasapiSampleFormat::INT_24,		24, 24, true },
	{ WasapiSampleFormat::INT_24,		24, 24, false },
	{ WasapiSampleFormat::INT_16,		16, 16, true },
	{ WasapiSampleFormat::INT_16,		16, 16, false }
} };

size_t bytesPerSampleFor( WasapiSampleFormat fmt )
{
	switch( fmt ) {
		case WasapiSampleFormat::FLOAT_32:
		case WasapiSampleFormat::INT_32:
		case WasapiSampleFormat::INT_24_IN_32:	return 4;
		case WasapiSampleFormat::INT_24:		return 3;
		case WasapiSampleFormat::INT_16:		return 2;
		default:								CI_ASSERT_NOT_REACHABLE(); return 4;
	}
}

::WAVEFORMATEXTENSIBLE makePossibleWaveFormat( const PossibleFormat &possibleFormat, size_t sampleRate, size_t numChannels, DWORD channelMask )
{
	if( possibleFormat.mSampleFormat == WasapiSampleFormat::INT_32 ) {
		::WAVEFORMATEXTENSIBLE wfx = {};
		wfx.Format.wFormatTag		= possibleFormat.mUseExtensible ? WAVE_FORMAT_EXTENSIBLE : WAVE_FORMAT_PCM;
		wfx.Format.nChannels		= static_cast<WORD>( numChannels );
		wfx.Format.nSamplesPerSec	= static_cast<DWORD>( sampleRate );
		wfx.Format.wBitsPerSample	= 32;
		wfx.Format.nBlockAlign		= static_cast<WORD>( numChannels * 4 );
		wfx.Format.nAvgBytesPerSec	= wfx.Format.nSamplesPerSec * wfx.Format.nBlockAlign;
		wfx.Format.cbSize			= possibleFormat.mUseExtensible ? static_cast<WORD>( sizeof( ::WAVEFORMATEXTENSIBLE ) - sizeof( ::WAVEFORMATEX ) ) : 0;
		wfx.Samples.wValidBitsPerSample = 32;
		wfx.dwChannelMask			= channelMask;
		wfx.SubFormat				= KSDATAFORMAT_SUBTYPE_PCM;
		return wfx;
	}

	SampleType sampleType = SampleType::FLOAT_32;
	if( possibleFormat.mSampleFormat == WasapiSampleFormat::INT_24_IN_32 || possibleFormat.mSampleFormat == WasapiSampleFormat::INT_24 )
		sampleType = SampleType::INT_24;
	else if( possibleFormat.mSampleFormat == WasapiSampleFormat::INT_16 )
		sampleType = SampleType::INT_16;

	auto wfx = makeWaveFormat( sampleType, sampleRate, numChannels, possibleFormat.mBitsPerSample, possibleFormat.mUseExtensible );
	if( possibleFormat.mUseExtensible )
		wfx.dwChannelMask = channelMask;
	return wfx;
}

inline int32_t floatToInt32Sample( float s, uint32_t mask )
{
	if( ! std::isfinite( s ) )
		return 0;
	if( s >= 1.0f )
		return static_cast<int32_t>( 0x7FFFFFFFu & mask );
	if( s <= -1.0f )
		return INT32_MIN; // low bits are already zero
	const int64_t scaled = std::llround( static_cast<double>( s ) * 2147483648.0 );
	const uint32_t clamped = ( scaled >= INT32_MAX ) ? 0x7FFFFFFFu
		: ( scaled <= INT32_MIN ) ? 0x80000000u
		: static_cast<uint32_t>( static_cast<int32_t>( scaled ) );
	return static_cast<int32_t>( clamped & mask );
}

void interleaveFloatToInt32( const float *src, int32_t *dst, size_t numFrames, size_t numChannels, uint32_t mask )
{
	for( size_t ch = 0; ch < numChannels; ch++ ) {
		const float *chSrc = src + ch * numFrames;
		for( size_t i = 0; i < numFrames; i++ )
			dst[i * numChannels + ch] = floatToInt32Sample( chSrc[i], mask );
	}
}

void deinterleaveInt32ToFloat( const int32_t *src, float *dst, size_t numFrames, size_t numChannels, uint32_t mask )
{
	const double scale = 1.0 / 2147483648.0;
	for( size_t ch = 0; ch < numChannels; ch++ ) {
		float *chDst = dst + ch * numFrames;
		for( size_t i = 0; i < numFrames; i++ ) {
			const int32_t sample = static_cast<int32_t>( static_cast<uint32_t>( src[i * numChannels + ch] ) & mask );
			chDst[i] = static_cast<float>( static_cast<double>( sample ) * scale );
		}
	}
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

struct ScopedComThread {
	bool initialized = false;

	ScopedComThread()
	{
		HRESULT hr = ::CoInitializeEx( nullptr, COINIT_MULTITHREADED );
		if( SUCCEEDED( hr ) )
			initialized = true;
		else if( hr != RPC_E_CHANGED_MODE )
			CI_LOG_W( "CoInitializeEx failed on WASAPI render thread: " << hresultToString( hr ) );
	}
	~ScopedComThread()
	{
		if( initialized )
			::CoUninitialize();
	}

	ScopedComThread( const ScopedComThread & ) = delete;
	ScopedComThread& operator=( const ScopedComThread & ) = delete;
};

struct ScopedMmcss {
	::HANDLE handle = nullptr;

	explicit ScopedMmcss( ::HANDLE avrtHandle )
		: handle( avrtHandle )
	{
	}
	~ScopedMmcss()
	{
		if( handle )
			::AvRevertMmThreadCharacteristics( handle );
	}

	ScopedMmcss( const ScopedMmcss & ) = delete;
	ScopedMmcss& operator=( const ScopedMmcss & ) = delete;
};

bool isDeviceLostHr( HRESULT hr )
{
	return hr == AUDCLNT_E_DEVICE_INVALIDATED
		|| hr == AUDCLNT_E_SERVICE_NOT_RUNNING
		|| hr == AUDCLNT_E_RESOURCES_INVALIDATED;
}

bool resolveSampleFormat( const ::WAVEFORMATEX &wfx, WasapiSampleFormat *outFormat )
{
	bool isFloat = ( wfx.wFormatTag == WAVE_FORMAT_IEEE_FLOAT );
	bool isPcm = ( wfx.wFormatTag == WAVE_FORMAT_PCM );
	WORD validBits = wfx.wBitsPerSample;

	if( wfx.wFormatTag == WAVE_FORMAT_EXTENSIBLE && wfx.cbSize >= sizeof( ::WAVEFORMATEXTENSIBLE ) - sizeof( ::WAVEFORMATEX ) ) {
		const auto &ext = reinterpret_cast<const ::WAVEFORMATEXTENSIBLE &>( wfx );
		isFloat = ( ext.SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT );
		isPcm = ( ext.SubFormat == KSDATAFORMAT_SUBTYPE_PCM );
		if( ext.Samples.wValidBitsPerSample != 0 )
			validBits = ext.Samples.wValidBitsPerSample;
	}

	if( isFloat && wfx.wBitsPerSample == 32 ) {
		*outFormat = WasapiSampleFormat::FLOAT_32;
		return true;
	}
	if( isPcm && wfx.wBitsPerSample == 32 && validBits == 32 ) {
		*outFormat = WasapiSampleFormat::INT_32;
		return true;
	}
	if( isPcm && wfx.wBitsPerSample == 32 && validBits == 24 ) {
		*outFormat = WasapiSampleFormat::INT_24_IN_32;
		return true;
	}
	if( isPcm && wfx.wBitsPerSample == 24 && validBits == 24 ) {
		*outFormat = WasapiSampleFormat::INT_24;
		return true;
	}
	if( isPcm && wfx.wBitsPerSample == 16 && validBits == 16 ) {
		*outFormat = WasapiSampleFormat::INT_16;
		return true;
	}

	return false;
}

} // anonymous namespace

struct WasapiAudioClientImpl {
	WasapiAudioClientImpl( bool exclusiveMode );

#if defined( HAVE_AUDIO_CLIENT_3 )
	unique_ptr<::IAudioClient3, ci::msw::ComDeleter>	mAudioClient;
#else
	unique_ptr<::IAudioClient, ci::msw::ComDeleter>		mAudioClient;
#endif

	size_t				mNumFramesBuffered, mAudioClientNumFrames, mNumChannels;
	WasapiSampleFormat	mSampleFormat;
	size_t				mBytesPerSample;
	bool				mExclusiveMode;

	std::atomic<bool>		mAudioClientInvalidated{ false };
	std::atomic<uint64_t>	mStreamGeneration{ 0 };

  protected:
	void initAudioClient( const DeviceRef &device, size_t numChannels, HANDLE eventHandle );

  private:
	  void createAudioClient( ::IMMDevice *immDevice );
	  bool tryFormat( const PossibleFormat &possibleFormat, size_t sampleRate, size_t numChannels, DWORD channelMask, ::WAVEFORMATEXTENSIBLE *result, WasapiSampleFormat *resolvedFormat, bool *isClosestMatch ) const;
	  bool tryInit( ::REFERENCE_TIME requestedDuration, const ::WAVEFORMATEX &format, ::IMMDevice *immDevice, bool eventDriven, bool autoConvertPcm, HRESULT *lastHr );

#if defined( HAVE_AUDIO_CLIENT_3 )
	  bool testWin10SharedModeLowLatency( const ::WAVEFORMATEX &format );
#endif
};

struct WasapiRenderClientImpl : public WasapiAudioClientImpl {
	WasapiRenderClientImpl( OutputDeviceNodeWasapi *outputDeviceNode, bool exclusiveMode );
	~WasapiRenderClientImpl();

	void init();
	void uninit();

	::HANDLE	mRenderSamplesReadyEvent = nullptr;
	::HANDLE	mRenderShouldQuitEvent = nullptr;
	::HANDLE	mRenderThread = nullptr;
	DWORD		mRenderThreadId = 0;

	std::unique_ptr<dsp::RingBufferT<char>>	mRingBuffer; // storage for raw samples attained from mRenderClient::GetBuffer()
	std::mutex								mLifecycleMutex;
	std::mutex								mStartStopMutex;
	std::atomic<bool>						mStreamStarted{ false };
	std::atomic<bool>						mNeedsRingBufferReset{ false };
	std::atomic<uint64_t>					mLastStartTickMs{ 0 };
	std::atomic<uint64_t>					mPlaybackEpoch{ 0 };
	std::atomic<int>						mConsecutiveStallCount{ 0 };

private:
	struct RenderThreadInitContext {
		WasapiRenderClientImpl*	renderer = nullptr;
		::HANDLE				readyEvent = nullptr;
		HRESULT					hr = S_OK;
	};

	void initRenderClient();
	void runRenderThread( RenderThreadInitContext *initCtx );
	bool renderAudio( uint64_t expectedGeneration, ::IAudioRenderClient *renderClient );
	::HANDLE increaseThreadPriority();
	bool getWriteFramesAvailable( size_t *outFrames );

	static DWORD __stdcall renderThreadEntryPoint( LPVOID Context );

	OutputDeviceNodeWasapi*	mOutputDeviceNode; // weak pointer to parent
	bool*					mSelfDestructFlag = nullptr; // points to a local on the render thread; written only on self-thread uninit()
	std::condition_variable	mLifecycleCv;
	bool					mJoining = false;
};

struct WasapiCaptureClientImpl : public WasapiAudioClientImpl {
	WasapiCaptureClientImpl( InputDeviceNodeWasapi *inputDeviceNode, bool exclusiveMode );
	~WasapiCaptureClientImpl();

	void init();
	void uninit();
	void captureAudio();
	void clearBuffersLocked()
	{
		if( mConverter )
			mConverter->clear();
		for( auto &rb : mRingBuffers )
			rb.clear();
		mNumFramesBuffered = 0;
	}

	unique_ptr<::IAudioCaptureClient, ci::msw::ComDeleter>	mCaptureClient;

	vector<dsp::RingBufferT<float>>				mRingBuffers; // storage for converted samples attained from mCaptureClient::GetBuffer()
	std::mutex									mCaptureMutex; // serializes uninit() against in-flight process() / captureAudio() without touching Context::mMutex
	std::mutex									mStartStopMutex; // serializes Start()/Stop() and failed-start rollback without locking across uninit() or ctx->getMutex()

  private:
	void initCapture();
	void uninitLocked();

	std::unique_ptr<dsp::Converter>		mConverter;
	BufferDynamic						mReadBuffer, mConvertedReadBuffer;
	size_t								mMaxReadFrames;

	InputDeviceNodeWasapi*		mInputDeviceNode; // weak pointer to parent
};

// ----------------------------------------------------------------------------------------------------
// WasapiAudioClientImpl
// ----------------------------------------------------------------------------------------------------

WasapiAudioClientImpl::WasapiAudioClientImpl( bool exclusiveMode )
	: mExclusiveMode( exclusiveMode ), mAudioClientNumFrames( 0 ), mNumFramesBuffered( 0 ), mNumChannels( 0 ), mSampleFormat( WasapiSampleFormat::FLOAT_32 ), mBytesPerSample( 0 )
{
}

void WasapiAudioClientImpl::createAudioClient( ::IMMDevice *immDevice )
{
	mAudioClient = nullptr;
	if( ! immDevice )
		throw WasapiExc( "Cannot create IAudioClient from null IMMDevice." );

#if defined( HAVE_AUDIO_CLIENT_3 )
	auto iid = __uuidof( ::IAudioClient3 );
	::IAudioClient3 *audioClient = nullptr;
#else
	auto iid = __uuidof( ::IAudioClient );
	::IAudioClient *audioClient = nullptr;
#endif

	HRESULT hr = immDevice->Activate( iid, CLSCTX_ALL, NULL, (void**)&audioClient );
	if( FAILED( hr ) || ! audioClient )
		throw WasapiExc( "Failed to activate IAudioClient", hr );

	mAudioClient = ci::msw::makeComUnique( audioClient );
}

// FIXME: if the user asks for a mono input in exclusive mode, IsFormatSupported() might fail as it wants to return a stereo format
bool WasapiAudioClientImpl::tryFormat( const PossibleFormat &possibleFormat, size_t sampleRate, size_t numChannels, DWORD channelMask, ::WAVEFORMATEXTENSIBLE *result, WasapiSampleFormat *resolvedFormat, bool *isClosestMatch ) const
{
	auto wfx = makePossibleWaveFormat( possibleFormat, sampleRate, numChannels, channelMask );
	::AUDCLNT_SHAREMODE shareMode = mExclusiveMode ? ::AUDCLNT_SHAREMODE_EXCLUSIVE : ::AUDCLNT_SHAREMODE_SHARED;

	::WAVEFORMATEX *closestMatchRaw = nullptr;
	HRESULT hr = mAudioClient->IsFormatSupported( shareMode, &wfx.Format, mExclusiveMode ? nullptr : &closestMatchRaw );
	unique_ptr<::WAVEFORMATEX, decltype( &::CoTaskMemFree )> closestMatch( closestMatchRaw, &::CoTaskMemFree );

	if( hr == S_OK ) {
		copyWaveFormat( wfx.Format, &result->Format );
		*resolvedFormat = possibleFormat.mSampleFormat;
		*isClosestMatch = false;
		return true;
	}
	else if( hr == S_FALSE ) {
		if( ! closestMatch )
			return false;
		//LOG_AUDIOCLIENT( "closestMatch WAVEFORMATEX: " << waveFormatToString( *closestMatch ) );

		if( closestMatch->nSamplesPerSec == wfx.Format.nSamplesPerSec ) {
			WasapiSampleFormat matchFormat;
			if( ! resolveSampleFormat( *closestMatch, &matchFormat ) )
				return false;

			copyWaveFormat( *closestMatch, &result->Format );
			*resolvedFormat = matchFormat;
			*isClosestMatch = true;
			return true;
		}
		else {
			// skipping closestMatch with different samplerate.
			return false;
		}
	}
	else if( hr == AUDCLNT_E_UNSUPPORTED_FORMAT ) {
		return false;
	}
	else {
		throw WasapiExc( "Failed to check if format is supported", hr );
	}
}

bool WasapiAudioClientImpl::tryInit( ::REFERENCE_TIME requestedDuration, const ::WAVEFORMATEX &format, ::IMMDevice *immDevice, bool eventDriven, bool autoConvertPcm, HRESULT *lastHr )
{
#if defined( HAVE_AUDIO_CLIENT_3 )
	//return testWin10SharedModeLowLatency( format );
#endif

	::REFERENCE_TIME periodicity = mExclusiveMode ? requestedDuration : 0;
	DWORD streamFlags = eventDriven ? AUDCLNT_STREAMFLAGS_EVENTCALLBACK : 0;
#if defined( AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM )
	if( autoConvertPcm && ! mExclusiveMode ) {
		streamFlags |= AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM;
	#if defined( AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY )
		streamFlags |= AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
	#endif
	}
#else
	(void)autoConvertPcm;
#endif
	::AUDCLNT_SHAREMODE shareMode = mExclusiveMode ? ::AUDCLNT_SHAREMODE_EXCLUSIVE : ::AUDCLNT_SHAREMODE_SHARED;

	HRESULT hr = mAudioClient->Initialize( shareMode, streamFlags, requestedDuration, periodicity, &format, NULL );
	*lastHr = hr;
	if( hr == S_OK ) {
		return true;
	}
	else if( hr == AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED ) {
		// need to query GetBufferSize() again to see what the aligned size should be
		UINT32 alignedBufferSize = 0;
		hr = mAudioClient->GetBufferSize( &alignedBufferSize );
		if( FAILED( hr ) || alignedBufferSize == 0 )
			throw WasapiExc( "Failed to query aligned buffer size", hr );

		CI_LOG_W( "Initialize attempt failed with AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED. alignedBufferSize: " << alignedBufferSize );

		// throw away this IAudioClient and try again with aligned buffer size
		createAudioClient( immDevice );

		requestedDuration = framesToHundredNanoSeconds( alignedBufferSize, format.nSamplesPerSec );
		periodicity = mExclusiveMode ? requestedDuration : 0;
		hr = mAudioClient->Initialize( shareMode, streamFlags, requestedDuration, periodicity, &format, NULL );
		*lastHr = hr;
		if( hr == S_OK ) {
			return true;
		}
		else if( isDeviceLostHr( hr ) ) {
			throw WasapiExc( "IAudioClient::Initialize() failed because the device was invalidated", hr );
		}
	}
	else if( hr == E_INVALIDARG ) {
		CI_LOG_W( "Initialize attempt failed with E_INVALIDARG. It's likely that this format isn't actually supported, so skipping it. WAVEFORMATEX: " << waveFormatToString( format ) );
		createAudioClient( immDevice ); // throw away the current IAudioClient and create a new one
		return false;
	}
	else if( hr == AUDCLNT_E_UNSUPPORTED_FORMAT ) {
		CI_LOG_W( "Initialize attempt failed with AUDCLNT_E_UNSUPPORTED_FORMAT, skipping it. WAVEFORMATEX: " << waveFormatToString( format ) );
		createAudioClient( immDevice ); // throw away the current IAudioClient and create a new one
		return false;
	}
	else if( isDeviceLostHr( hr ) ) {
		throw WasapiExc( "IAudioClient::Initialize() failed because the device was invalidated", hr );
	}

	CI_LOG_W( "IAudioClient::Initialize() failed: " << hresultToString( hr ) << " (0x" << hex << hr << dec << ")" );
	createAudioClient( immDevice );
	return false;
}

#if defined( HAVE_AUDIO_CLIENT_3 )
// experimenting with Windows 10 IAudioClient3 api to adjust the latency (buffer size) in shared mode
// - so far I don't have a device that has updated drivers to make use of this.
// https://msdn.microsoft.com/en-us/library/windows/hardware/mt298187(v=vs.85).aspx?f=255&MSPPError=-2147217396#Windows_Audio_Session_API_WASAPI
bool WasapiAudioClientImpl::testWin10SharedModeLowLatency( const ::WAVEFORMATEX &format )
{
	// 2. Setting the audio client properties - note that low latency offload is not supported

	AudioClientProperties audioProps = { 0 };
	audioProps.cbSize = sizeof( AudioClientProperties );
	audioProps.eCategory = AudioCategory_Media;

	// if the device has System.Devices.AudioDevice.RawProcessingSupported set to true and you want to use raw mode
	// audioProps.Options |= AUDCLNT_STREAMOPTIONS_RAW;
	//
	// if it is important to avoid resampling in the audio engine, set this flag
	// audioProps.Options |= AUDCLNT_STREAMOPTIONS_MATCH_FORMAT;

	HRESULT hr = mAudioClient->SetClientProperties( &audioProps );
	ASSERT_HR_OK( hr );

	// 3. Querying the legal periods

	::WAVEFORMATEX *mixFormat;
	hr = mAudioClient->GetMixFormat( &mixFormat ); // TODO: free mixFormat if it is used
	ASSERT_HR_OK( hr );

	LOG_AUDIOCLIENT( "mix format: " << waveFormatToString( *mixFormat ) );

	// The wfx parameter below is optional (Its needed only for MATCH_FORMAT clients). Otherwise, wfx will be assumed 
	// to be the current engine format based on the processing mode for this stream
	//WAVEFORMATEX *matchFormat = nullptr;
	UINT32 defaultPeriodInFrames;
	UINT32 fundamentalPeriodInFrames;
	UINT32 minPeriodInFrames;
	UINT32 maxPeriodInFrames;
	hr = mAudioClient->GetSharedModeEnginePeriod( mixFormat, &defaultPeriodInFrames, &fundamentalPeriodInFrames, &minPeriodInFrames, &maxPeriodInFrames );
	ASSERT_HR_OK( hr );

	LOG_AUDIOCLIENT( "defaultPeriodInFrames:" << defaultPeriodInFrames << ", fundamentalPeriodInFrames: " << fundamentalPeriodInFrames << ", minPeriodInFrames: " << minPeriodInFrames << ", maxPeriodInFrames: " << maxPeriodInFrames );

	::WAVEFORMATEX *currentFormat;
	UINT32 currentPeriodInFrames;
	hr = mAudioClient->GetCurrentSharedModeEnginePeriod( &currentFormat, &currentPeriodInFrames );
	ASSERT_HR_OK( hr );
	LOG_AUDIOCLIENT( "currentPeriodInFrames: " << currentPeriodInFrames << ", currentFormat: " << waveFormatToString( *currentFormat ) );

	// legal periods are any multiple of fundamentalPeriodInFrames between 
	// minPeriodInFrames and maxPeriodInFrames, inclusive
	// the Windows shared-mode engine uses defaultPeriodInFrames unless an audio client // has specifically requested otherwise

	// 4. Initializing a low-latency client
	UINT32 desiredPeriodInFrames = minPeriodInFrames;
	hr = mAudioClient->InitializeSharedAudioStream(	AUDCLNT_STREAMFLAGS_EVENTCALLBACK, desiredPeriodInFrames, &format, nullptr );
	if( hr == AUDCLNT_E_ENGINE_PERIODICITY_LOCKED ) {
		// engine is already running at a different period; call m_AudioClient->GetSharedModeEnginePeriod to see what it is
		LOG_AUDIOCLIENT( "IAudioClient::InitializeSharedAudioStream() returned AUDCLNT_E_ENGINE_PERIODICITY_LOCKED" );
	} else {
		ASSERT_HR_OK( hr );
	}

	return true;
}

#endif // defined( HAVE_AUDIO_CLIENT_3 )

void WasapiAudioClientImpl::initAudioClient( const DeviceRef &device, size_t numChannels, ::HANDLE eventHandle )
{
	DeviceManagerWasapi *manager = dynamic_cast<DeviceManagerWasapi *>( Context::deviceManager() );
	CI_ASSERT( manager );

	shared_ptr<::IMMDevice> immDevice = manager->getIMMDevice( device );
	if( ! immDevice )
		throw WasapiExc( "Failed to acquire IMMDevice for '" + device->getName() + "'." );

	createAudioClient( immDevice.get() );

	HRESULT hr = S_OK;
	size_t sampleRate = device->getSampleRate();
	if( sampleRate == 0 )
		throw WasapiExc( "Cannot initialize IAudioClient for device '" + device->getName() + "' with 0 sample rate." );

	// In exclusive mode on multi-channel endpoints (e.g. 5.1/7.1 DACs), some drivers require the endpoint's
	// native speaker channel mask from PKEY_AudioEngine_DeviceFormat rather than 0.
	DWORD preferredChannelMask = 0;
	if( mExclusiveMode ) {
		::IPropertyStore *properties = nullptr;
		if( SUCCEEDED( immDevice->OpenPropertyStore( STGM_READ, &properties ) ) && properties ) {
			auto propertiesPtr = ci::msw::makeComUnique( properties );
			ScopedPropVariant formatVar;
			if( SUCCEEDED( properties->GetValue( PKEY_AudioEngine_DeviceFormat, &formatVar.value ) )
				&& formatVar.value.vt == VT_BLOB && formatVar.value.blob.pBlobData
				&& formatVar.value.blob.cbSize >= sizeof( ::WAVEFORMATEXTENSIBLE ) ) {
				const auto *rawFormat = reinterpret_cast<const ::WAVEFORMATEX *>( formatVar.value.blob.pBlobData );
				if( rawFormat->wFormatTag == WAVE_FORMAT_EXTENSIBLE
					&& rawFormat->cbSize >= sizeof( ::WAVEFORMATEXTENSIBLE ) - sizeof( ::WAVEFORMATEX )
					&& rawFormat->nChannels == numChannels ) {
					preferredChannelMask = reinterpret_cast<const ::WAVEFORMATEXTENSIBLE *>( rawFormat )->dwChannelMask;
				}
			}
		}
	}

	// Try all possible WAVEFORMATEX formats until we find those that are supported
	// - even though IsFormatSupported() might indicate that this one will work, Initialize() may still fail.
	// - so build a list of 'supported formats' and keep trying to Initialize() until one succeeds.
	vector<pair<WasapiSampleFormat, ::WAVEFORMATEXTENSIBLE>> supportedFormats;
	for( const auto &possibleFormat : possibleFormats ) {
		::WAVEFORMATEXTENSIBLE wfx;
		WasapiSampleFormat resolvedFormat = possibleFormat.mSampleFormat;
		bool isClosestMatch = false;
		if( tryFormat( possibleFormat, sampleRate, numChannels, preferredChannelMask, &wfx, &resolvedFormat, &isClosestMatch ) ) {
			supportedFormats.push_back( { resolvedFormat, wfx } );
			//LOG_AUDIOCLIENT( "supported WAVEFORMATEX: " << waveFormatToString( wfx ) );
		}
		// Keep a zero-mask fallback candidate when probing with a non-zero preferred channel mask,
		// since IsFormatSupported() can accept the preferred mask while Initialize() rejects it.
		if( preferredChannelMask != 0 && possibleFormat.mUseExtensible ) {
			::WAVEFORMATEXTENSIBLE zeroMaskWfx;
			WasapiSampleFormat zeroMaskResolved = possibleFormat.mSampleFormat;
			bool zeroMaskClosest = false;
			if( tryFormat( possibleFormat, sampleRate, numChannels, 0, &zeroMaskWfx, &zeroMaskResolved, &zeroMaskClosest ) ) {
				supportedFormats.push_back( { zeroMaskResolved, zeroMaskWfx } );
			}
		}
	}

	auto describeAudioEngineFormat = [&]() -> string {
		string audioEngineFormatStr = "(unavailable)";
		::IPropertyStore *properties = nullptr;
		HRESULT propHr = immDevice->OpenPropertyStore( STGM_READ, &properties );
		if( SUCCEEDED( propHr ) && properties ) {
			auto propertiesPtr = ci::msw::makeComUnique( properties );
			ScopedPropVariant formatVar;
			propHr = properties->GetValue( PKEY_AudioEngine_DeviceFormat, &formatVar.value );
			if( SUCCEEDED( propHr ) && formatVar.value.vt == VT_BLOB && formatVar.value.blob.pBlobData && formatVar.value.blob.cbSize >= sizeof( ::WAVEFORMATEX ) ) {
				::WAVEFORMATEX *rawFormat = (::WAVEFORMATEX *)formatVar.value.blob.pBlobData;
				const size_t availableExtra = formatVar.value.blob.cbSize - sizeof( ::WAVEFORMATEX );
				::WAVEFORMATEXTENSIBLE safeFormat = {};
				::WAVEFORMATEX headerCopy = *rawFormat;
				headerCopy.cbSize = static_cast<WORD>( std::min<size_t>( rawFormat->cbSize, availableExtra ) );
				if( headerCopy.wFormatTag == WAVE_FORMAT_EXTENSIBLE && headerCopy.cbSize >= sizeof( ::WAVEFORMATEXTENSIBLE ) - sizeof( ::WAVEFORMATEX ) ) {
					copyWaveFormat( *rawFormat, &safeFormat.Format );
					audioEngineFormatStr = waveFormatToString( safeFormat );
				}
				else {
					audioEngineFormatStr = waveFormatToString( headerCopy );
				}
			}
		}
		return audioEngineFormatStr;
	};

	if( mExclusiveMode && supportedFormats.empty() ) {
		throw WasapiExc( "Failed to find a supported format. The PKEY_AudioEngine_DeviceFormat suggests that the format should be: " + describeAudioEngineFormat() );
	}

	mAudioClientNumFrames = device->getFramesPerBlock();
	if( mAudioClientNumFrames == 0 )
		throw WasapiExc( "Cannot initialize IAudioClient for device '" + device->getName() + "' with 0 frames per block." );

	// Check minimum device period
	::REFERENCE_TIME defaultDevicePeriod = 0; // engine time, this is for shared mode
	::REFERENCE_TIME minDevicePeriod = 0; // this is for exclusive mode
	hr = mAudioClient->GetDevicePeriod( &defaultDevicePeriod, &minDevicePeriod );
	if( hr == AUDCLNT_E_UNSUPPORTED_FORMAT ) {
		// noticed this once in a blue moon when a device is re-plugged in.
		CI_LOG_W( "IAudioClient::GetDevicePeriod() failed with return code AUDCLNT_E_UNSUPPORTED_FORMAT for Device named: '"
			<< device->getName() << "', input channels: " << device->getNumInputChannels() << ", output channels: " << device->getNumOutputChannels() );
	}
	else if( FAILED( hr ) ) {
		throw WasapiExc( "IAudioClient::GetDevicePeriod() failed", hr );
	}

	LOG_AUDIOCLIENT( "device: " << device->getName() << ", default device period: " << defaultDevicePeriod / 10000.0 << "ms, min device period: " << minDevicePeriod / 10000.0 << "ms" );

	::REFERENCE_TIME requestedDuration = framesToHundredNanoSeconds( mAudioClientNumFrames, sampleRate );
	if( minDevicePeriod && requestedDuration < minDevicePeriod ) {
		CI_LOG_W( "requested buffer duration (" << requestedDuration / 10000.0 << "ms) is less than minDevicePeriod (" << minDevicePeriod / 10000.0 );
		requestedDuration = minDevicePeriod;
	}

	// Now try to Initialize() with all supported formats until we succeed
	// - the IAudioClient instance must be recreated after a failed Initialize() attempt
	bool initializeSucceeded = false;
	bool eventDriven = eventHandle != nullptr;
	HRESULT lastInitHr = S_OK;
	for( const auto &supportedFormat : supportedFormats ) {
		auto &wfx = supportedFormat.second;

		initializeSucceeded = tryInit( requestedDuration, wfx.Format, immDevice.get(), eventDriven, /*autoConvertPcm=*/false, &lastInitHr );
		if( initializeSucceeded ) {
			LOG_AUDIOCLIENT( "Initialize() succeeded with requested duration: " << requestedDuration / 10000.0 << "ms, WAVEFORMATEX: " << waveFormatToString( wfx ) );

			mNumChannels = wfx.Format.nChannels;
			mSampleFormat = supportedFormat.first;
			mBytesPerSample = bytesPerSampleFor( mSampleFormat );
			break;
		}
	}

	const HRESULT nativeLastInitHr = lastInitHr;

#if defined( AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM )
	// In shared mode, when the requested sample rate (or channel layout) differs from the Windows Audio Engine
	// mix format, fall back to Windows' built-in PCM resampler / channel converter via AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM.
	if( ! initializeSucceeded && ! mExclusiveMode ) {
		// First try the endpoint's own mix format (same channel count and speaker mask as native shared mode)
		// at the requested sample rate so changing sample rate does not silently change channel layout or loudness.
		DWORD fallbackChannelMask = ( numChannels == 1 ) ? SPEAKER_FRONT_CENTER
			: ( numChannels == 2 ) ? ( SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT )
			: 0;

		::WAVEFORMATEX *mixFormatRaw = nullptr;
		if( SUCCEEDED( mAudioClient->GetMixFormat( &mixFormatRaw ) ) && mixFormatRaw ) {
			unique_ptr<::WAVEFORMATEX, decltype( &::CoTaskMemFree )> mixFormat( mixFormatRaw, &::CoTaskMemFree );
			if( mixFormat->wFormatTag == WAVE_FORMAT_EXTENSIBLE
				&& mixFormat->cbSize >= sizeof( ::WAVEFORMATEXTENSIBLE ) - sizeof( ::WAVEFORMATEX )
				&& mixFormat->nChannels == numChannels ) {
				fallbackChannelMask = reinterpret_cast<const ::WAVEFORMATEXTENSIBLE *>( mixFormat.get() )->dwChannelMask;
			}

			WasapiSampleFormat mixSampleFormat = WasapiSampleFormat::FLOAT_32;
			if( resolveSampleFormat( *mixFormat, &mixSampleFormat ) ) {
				::WAVEFORMATEXTENSIBLE mixWfx = {};
				copyWaveFormat( *mixFormat, &mixWfx.Format );
				mixWfx.Format.nSamplesPerSec = static_cast<DWORD>( sampleRate );
				mixWfx.Format.nAvgBytesPerSec = mixWfx.Format.nSamplesPerSec * mixWfx.Format.nBlockAlign;
				if( tryInit( requestedDuration, mixWfx.Format, immDevice.get(), eventDriven, /*autoConvertPcm=*/true, &lastInitHr ) ) {
					CI_LOG_I( "WASAPI shared-mode stream initialized with AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM at " << sampleRate << " Hz, " << mixWfx.Format.nChannels << " ch." );
					mNumChannels = mixWfx.Format.nChannels;
					mSampleFormat = mixSampleFormat;
					mBytesPerSample = bytesPerSampleFor( mSampleFormat );
					initializeSucceeded = true;
				}
			}
		}

		if( ! initializeSucceeded ) {
			const array<PossibleFormat, 3> autoConvertFormats = { {
				{ WasapiSampleFormat::FLOAT_32, 32, 32, true },
				{ WasapiSampleFormat::INT_16,   16, 16, true },
				{ WasapiSampleFormat::INT_16,   16, 16, false }
			} };

			for( const auto &candidate : autoConvertFormats ) {
				auto wfx = makePossibleWaveFormat( candidate, sampleRate, numChannels, fallbackChannelMask );
				initializeSucceeded = tryInit( requestedDuration, wfx.Format, immDevice.get(), eventDriven, /*autoConvertPcm=*/true, &lastInitHr );
				if( initializeSucceeded ) {
					CI_LOG_I( "WASAPI shared-mode stream initialized with AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM at " << sampleRate << " Hz, " << wfx.Format.nChannels << " ch." );
					mNumChannels = wfx.Format.nChannels;
					mSampleFormat = candidate.mSampleFormat;
					mBytesPerSample = bytesPerSampleFor( mSampleFormat );
					break;
				}
			}
		}
	}
#endif

	if( ! initializeSucceeded ) {
		if( supportedFormats.empty() )
			throw WasapiExc( "Failed to find a supported format. The PKEY_AudioEngine_DeviceFormat suggests that the format should be: " + describeAudioEngineFormat(), lastInitHr );
		throw WasapiExc( "Failed to initialize IAudioClient. Tried " + to_string( supportedFormats.size() ) + " supported formats.", nativeLastInitHr );
	}

	if( eventHandle ) {
		// enable event driven rendering.
		hr = mAudioClient->SetEventHandle( eventHandle );
		if( FAILED( hr ) ) {
			throw WasapiExc( "Failed to SetEventHandle()", hr );
		}
	}

	// get the true number of audio frames. Note that GetBufferSize() can only be called after IAudioClient::Initialize(),
	// which is why it isn't done by DeviceManagerWasapi when it is parsing all Devices.
	UINT32 actualNumFrames = 0;
	hr = mAudioClient->GetBufferSize( &actualNumFrames );
	if( FAILED( hr ) || actualNumFrames == 0 ) {
		throw WasapiExc( "Failed to query IAudioClient::GetBufferSize()", hr );
	}

	mAudioClientNumFrames = actualNumFrames; // update with the actual size
	mNumFramesBuffered = 0;
	mAudioClientInvalidated = false;

	LOG_AUDIOCLIENT( "init complete. mAudioClientNumFrames: " << mAudioClientNumFrames << ", Device frames: " << device->getFramesPerBlock() );
}

// ----------------------------------------------------------------------------------------------------
// WasapiRenderClientImpl
// ----------------------------------------------------------------------------------------------------

WasapiRenderClientImpl::WasapiRenderClientImpl( OutputDeviceNodeWasapi *outputDeviceNode, bool exclusiveMode )
	: WasapiAudioClientImpl( exclusiveMode ), mOutputDeviceNode( outputDeviceNode )
{
	// create render events
	mRenderSamplesReadyEvent = ::CreateEvent( NULL, FALSE, FALSE, NULL );
	if( ! mRenderSamplesReadyEvent )
		throw WasapiExc( "Failed to create render samples-ready event." );

	// Manual-reset quit event so both WaitForMultipleObjects and renderInputs() observe it reliably until reset in init().
	mRenderShouldQuitEvent = ::CreateEvent( NULL, TRUE, FALSE, NULL );
	if( ! mRenderShouldQuitEvent ) {
		::CloseHandle( mRenderSamplesReadyEvent );
		mRenderSamplesReadyEvent = nullptr;
		throw WasapiExc( "Failed to create render quit event." );
	}
}

WasapiRenderClientImpl::~WasapiRenderClientImpl()
{
	uninit();

	if( mRenderSamplesReadyEvent ) {
		BOOL success = ::CloseHandle( mRenderSamplesReadyEvent );
		CI_ASSERT( success );
		mRenderSamplesReadyEvent = nullptr;
	}
	if( mRenderShouldQuitEvent ) {
		BOOL success = ::CloseHandle( mRenderShouldQuitEvent );
		CI_ASSERT( success );
		mRenderShouldQuitEvent = nullptr;
	}
}

void WasapiRenderClientImpl::init()
{
	uninit();

	// reset events in case they are in a signaled state from a previous use.
	BOOL success = ::ResetEvent( mRenderShouldQuitEvent );
	CI_ASSERT( success );
	success = ::ResetEvent( mRenderSamplesReadyEvent );
	CI_ASSERT( success );
	mStreamStarted = false;
	mNeedsRingBufferReset = false;
	mLastStartTickMs = 0;

	auto device = mOutputDeviceNode->getDevice();
	size_t numChannels = mOutputDeviceNode->getNumChannels();
	if( mExclusiveMode ) {
		// Force the number of channels to match the device
		size_t deviceNumChannels = device->getNumOutputChannels();
		if( numChannels != deviceNumChannels ) {
			numChannels = deviceNumChannels;
		}
	}

	try {
		initAudioClient( device, numChannels, mRenderSamplesReadyEvent );
		initRenderClient();
	}
	catch( ... ) {
		uninit();
		throw;
	}
}

void WasapiRenderClientImpl::uninit()
{
	mStreamGeneration.fetch_add( 1 );

	unique_lock<mutex> lock( mLifecycleMutex );
	// Wait if another control thread is already joining the render thread (never wait if we are that render thread).
	mLifecycleCv.wait( lock, [&]() { return ! mJoining || mRenderThreadId == ::GetCurrentThreadId(); } );

	if( mRenderThreadId != 0 && mRenderThreadId == ::GetCurrentThreadId() ) {
		if( mSelfDestructFlag ) {
			*mSelfDestructFlag = true;
			mSelfDestructFlag = nullptr;
		}
		if( mJoining )
			return; // A control thread already claimed the handle and will release resources after we exit.

		if( mRenderShouldQuitEvent ) {
			BOOL success = ::SetEvent( mRenderShouldQuitEvent );
			CI_ASSERT( success );
		}
		if( mRenderThread ) {
			::CloseHandle( mRenderThread );
			mRenderThread = nullptr;
		}
		mRenderThreadId = 0;
		mAudioClient.reset();
		mRingBuffer.reset();
		mNumFramesBuffered = 0;
		mAudioClientInvalidated = false;
		mStreamStarted = false;
		mNeedsRingBufferReset = false;
		mLastStartTickMs = 0;
		return;
	}

	::HANDLE threadToJoin = nullptr;
	if( mRenderThread ) {
		if( mRenderShouldQuitEvent ) {
			BOOL success = ::SetEvent( mRenderShouldQuitEvent );
			CI_ASSERT( success );
		}
		// Claim sole ownership of mRenderThread so no concurrent uninit() can close it while we join.
		threadToJoin = mRenderThread;
		mRenderThread = nullptr;
		mJoining = true;
	}
	lock.unlock();

	if( threadToJoin ) {
		::WaitForSingleObject( threadToJoin, INFINITE );
		::CloseHandle( threadToJoin );
	}

	lock.lock();
	mRenderThreadId = 0;
	mSelfDestructFlag = nullptr;
	mAudioClient.reset();
	mRingBuffer.reset();
	mNumFramesBuffered = 0;
	mAudioClientInvalidated = false;
	mStreamStarted = false;
	mNeedsRingBufferReset = false;
	mLastStartTickMs = 0;
	mJoining = false;
	lock.unlock();
	mLifecycleCv.notify_all();
}

void WasapiRenderClientImpl::initRenderClient()
{
	CI_ASSERT( mAudioClient );
	CI_ASSERT( mAudioClientNumFrames != 0 );

	// Size the ring buffer to accommodate both IAudioClient's buffer and at least one full graph block
	// so the fill loop (up to numWriteFramesAvailable - 1 + framesPerBlock) cannot overflow when framesPerBlock > mAudioClientNumFrames.
	size_t ringBufferFrames = std::max( mAudioClientNumFrames * RINGBUFFER_PADDING_FACTOR, mAudioClientNumFrames + mOutputDeviceNode->getFramesPerBlock() );
	size_t ringBufferSize = ringBufferFrames * mNumChannels * mBytesPerSample;
	mRingBuffer.reset( new dsp::RingBufferT<char>( ringBufferSize ) );

	::HANDLE readyEvent = ::CreateEvent( NULL, TRUE, FALSE, NULL );
	if( ! readyEvent )
		throw WasapiExc( "Failed to create render thread startup event." );

	RenderThreadInitContext initCtx;
	initCtx.renderer = this;
	initCtx.readyEvent = readyEvent;

	{
		lock_guard<mutex> lock( mLifecycleMutex );
		mRenderThread = ::CreateThread( NULL, 0, renderThreadEntryPoint, &initCtx, 0, &mRenderThreadId );
		if( ! mRenderThread ) {
			mRenderThreadId = 0;
			::CloseHandle( readyEvent );
			throw WasapiExc( "Failed to create WASAPI render thread." );
		}
	}

	::WaitForSingleObject( readyEvent, INFINITE );
	::CloseHandle( readyEvent );

	if( FAILED( initCtx.hr ) )
		throw WasapiExc( "Failed to acquire IAudioRenderClient service", initCtx.hr );
}

// static
DWORD WasapiRenderClientImpl::renderThreadEntryPoint( ::LPVOID lpParameter )
{
	RenderThreadInitContext *initCtx = static_cast<RenderThreadInitContext *>( lpParameter );
	initCtx->renderer->runRenderThread( initCtx );

	return 0;
}

void WasapiRenderClientImpl::runRenderThread( RenderThreadInitContext *initCtx )
{
	setThreadName( "cinder::audio::msw::ContextWasapi" );
	ScopedComThread comThread;

	// Acquire IAudioRenderClient on the render thread so GetService() and Release() always occur on the same thread.
	::IAudioRenderClient *rawRenderClient = nullptr;
	HRESULT serviceHr = mAudioClient->GetService( __uuidof( ::IAudioRenderClient ), (void **)&rawRenderClient );
	unique_ptr<::IAudioRenderClient, ci::msw::ComDeleter> renderClient;
	if( SUCCEEDED( serviceHr ) && rawRenderClient )
		renderClient = ci::msw::makeComUnique( rawRenderClient );
	else if( SUCCEEDED( serviceHr ) )
		serviceHr = E_POINTER;

	const uint64_t myGeneration = mStreamGeneration.load();
	bool destroyedOnThisThread = false;
	if( SUCCEEDED( serviceHr ) ) {
		mSelfDestructFlag = &destroyedOnThisThread;
		if( auto ctx = mOutputDeviceNode->getContext() ) {
			if( auto ctxWasapi = dynamic_cast<ContextWasapi *>( ctx.get() ) )
				ctxWasapi->registerAudioThreadId( mOutputDeviceNode, std::this_thread::get_id() );
		}
	}

	initCtx->hr = serviceHr;
	::SetEvent( initCtx->readyEvent );
	initCtx = nullptr; // initRenderClient() may return and destroy initCtx immediately after SetEvent()

	if( FAILED( serviceHr ) )
		return;

	ScopedMmcss mmcss( increaseThreadPriority() );

	HANDLE waitEvents[2] = { mRenderShouldQuitEvent, mRenderSamplesReadyEvent };
	const DWORD RENDER_WAIT_TIMEOUT_MS = 2000;
	bool running = true;

	auto disableOnFailure = [&]( bool markPendingResumeOnLoss ) {
		if( destroyedOnThisThread )
			return;
		{
			lock_guard<mutex> startStopLock( mStartStopMutex );
			mStreamStarted = false;
			if( mAudioClient )
				mAudioClient->Stop();
		}
		bool didDisable = false;
		if( auto ctx = mOutputDeviceNode->getContext() ) {
			if( auto ctxWasapi = dynamic_cast<ContextWasapi *>( ctx.get() ) ) {
				while( ! destroyedOnThisThread && mStreamGeneration.load() == myGeneration && ! ctxWasapi->tryDisableOutput( mOutputDeviceNode, &didDisable, markPendingResumeOnLoss ) )
					std::this_thread::yield();
			}
			else if( ctx->isEnabled() && ctx->getOutput().get() == mOutputDeviceNode ) {
				ctx->disable();
				if( markPendingResumeOnLoss && ! destroyedOnThisThread )
					mOutputDeviceNode->markPendingResume();
				didDisable = true;
			}
		}
		if( ! didDisable && ! destroyedOnThisThread && mStreamGeneration.load() == myGeneration && mOutputDeviceNode->isEnabled() ) {
			mOutputDeviceNode->disable();
			if( markPendingResumeOnLoss )
				mOutputDeviceNode->markPendingResume();
			didDisable = true;
		}
		if( markPendingResumeOnLoss && didDisable && ! destroyedOnThisThread ) {
			if( auto mgr = dynamic_pointer_cast<DeviceManagerWasapi>( Context::getDeviceManagerShared() ) )
				mgr->notifyStreamInvalidated();
		}
	};

	while( running ) {
		DWORD waitResult = ::WaitForMultipleObjects( 2, waitEvents, FALSE, RENDER_WAIT_TIMEOUT_MS );
		switch( waitResult ) {
			case WAIT_OBJECT_0 + 0:		// mRenderShouldQuitEvent
				running = false;
				break;
			case WAIT_OBJECT_0 + 1:		// mRenderSamplesReadyEvent
			{
				{
					// Hold a strong reference to the owning node across both renderAudio() and the catch
					// handlers so that if unwinding drops the last ContextRef on this thread, this impl
					// remains alive until our final member access completes.
					NodeRef keepAlive = mOutputDeviceNode->weak_from_this().lock();
					if( ! keepAlive ) {
						running = false;
						break;
					}
					try {
						if( ! renderAudio( myGeneration, renderClient.get() ) ) {
							if( ! destroyedOnThisThread && mAudioClientInvalidated && mStreamGeneration.load() == myGeneration )
								disableOnFailure( /*markPendingResumeOnLoss=*/true );
							running = false;
						}
					}
					catch( const std::exception &exc ) {
						CI_LOG_E( "Unhandled exception on WASAPI render thread: " << exc.what() );
						if( ! destroyedOnThisThread )
							mAudioClientInvalidated = true;
						disableOnFailure( /*markPendingResumeOnLoss=*/false );
						running = false;
					}
					catch( ... ) {
						CI_LOG_E( "Unknown exception on WASAPI render thread." );
						if( ! destroyedOnThisThread )
							mAudioClientInvalidated = true;
						disableOnFailure( /*markPendingResumeOnLoss=*/false );
						running = false;
					}
				}
				// If dropping keepAlive (or a callback inside renderAudio) triggered uninit/destruction on this
				// thread, 'this' and waitEvents may already be destroyed — exit immediately without touching members.
				if( destroyedOnThisThread )
					return;
				break;
			}
			case WAIT_TIMEOUT:
			{
				if( mStreamGeneration.load() != myGeneration ) {
					running = false;
					break;
				}
				{
					NodeRef keepAlive = mOutputDeviceNode->weak_from_this().lock();
					if( ! keepAlive ) {
						running = false;
						break;
					}
					bool shouldRecover = false;
					bool markPendingResume = true;
					{
						unique_lock<mutex> startStopLock( mStartStopMutex, std::try_to_lock );
						if( startStopLock.owns_lock() && mAudioClient ) {
							UINT32 padding = 0;
							HRESULT hr = mAudioClient->GetCurrentPadding( &padding );
							if( isDeviceLostHr( hr ) ) {
								CI_LOG_W( "IAudioClient::GetCurrentPadding() detected device/service loss during idle wait: " << hresultToString( hr ) << " (0x" << hex << hr << dec << ")" );
								mAudioClientInvalidated = true;
								shouldRecover = true;
								markPendingResume = true;
							}
							else if( mOutputDeviceNode->isEnabled() ) {
								const uint64_t startTick = mLastStartTickMs.load();
								if( startTick != 0 && ( ::GetTickCount64() - startTick ) >= RENDER_WAIT_TIMEOUT_MS ) {
									constexpr int MAX_CONSECUTIVE_STALL_RECOVERIES = 3;
									const int stallCount = mConsecutiveStallCount.fetch_add( 1 ) + 1;
									mAudioClientInvalidated = true;
									shouldRecover = true;
									if( stallCount <= MAX_CONSECUTIVE_STALL_RECOVERIES ) {
										CI_LOG_W( "WASAPI render event stalled for " << RENDER_WAIT_TIMEOUT_MS << " ms while enabled (attempt " << stallCount << "/" << MAX_CONSECUTIVE_STALL_RECOVERIES << "); triggering stream recovery." );
										markPendingResume = true;
									}
									else {
										CI_LOG_E( "WASAPI render event stalled repeatedly (" << stallCount << " times); disabling output." );
										mConsecutiveStallCount.store( 0 );
										markPendingResume = false;
									}
								}
							}
						}
					}
					if( shouldRecover ) {
						disableOnFailure( markPendingResume );
						running = false;
					}
				}
				if( destroyedOnThisThread )
					return;
				break;
			}
			default:
			{
				CI_LOG_E( "WaitForMultipleObjects failed on WASAPI render thread: " << ::GetLastError() );
				{
					NodeRef keepAlive = mOutputDeviceNode->weak_from_this().lock();
					if( keepAlive ) {
						mAudioClientInvalidated = true;
						disableOnFailure( /*markPendingResumeOnLoss=*/false );
					}
				}
				if( destroyedOnThisThread )
					return;
				running = false;
				break;
			}
		}
	}

	mSelfDestructFlag = nullptr;
}

// the current padding represents the number of frames queued on the audio endpoint, waiting to be sent to hardware.
// - in exclusive mode with AUDCLNT_STREAMFLAGS_EVENTCALLBACK enabled, each render loop there should be mAudioClientNumFrames
//   available, which was retrieved from mAudioClient->GetBufferSize()
bool WasapiRenderClientImpl::getWriteFramesAvailable( size_t *outFrames )
{
	if( mExclusiveMode ) {
		*outFrames = mAudioClientNumFrames;
		return true;
	}
	else {
		UINT32 numFramesPadding = 0;
		HRESULT hr = mAudioClient->GetCurrentPadding( &numFramesPadding );
		if( isDeviceLostHr( hr ) ) {
			CI_LOG_W( "IAudioClient::GetCurrentPadding() device invalidated: " << hresultToString( hr ) << " (0x" << hex << hr << dec << ")" );
			mAudioClientInvalidated = true;
			*outFrames = 0;
			return false;
		}
		else if( FAILED( hr ) ) {
			CI_LOG_W( "IAudioClient::GetCurrentPadding() failed transiently: " << hresultToString( hr ) << " (0x" << hex << hr << dec << ")" );
			*outFrames = 0;
			return true;
		}

		*outFrames = ( numFramesPadding <= mAudioClientNumFrames ) ? ( mAudioClientNumFrames - numFramesPadding ) : 0;
		return true;
	}
}

bool WasapiRenderClientImpl::renderAudio( uint64_t expectedGeneration, ::IAudioRenderClient *renderClient )
{
	if( mStreamGeneration.load() != expectedGeneration || mAudioClientInvalidated || ! mAudioClient || ! renderClient || ! mRingBuffer )
		return false;

	if( ! mOutputDeviceNode->isEnabled() || ! mStreamStarted.load() )
		return true;

	if( mNeedsRingBufferReset.exchange( false ) ) {
		mRingBuffer->clear();
		mNumFramesBuffered = 0;
	}

	size_t numWriteFramesAvailable = 0;
	uint64_t myPlaybackEpoch = 0;
	{
		lock_guard<mutex> startStopLock( mStartStopMutex );
		if( ! mOutputDeviceNode->isEnabled() || ! mStreamStarted.load() )
			return true;
		if( mStreamGeneration.load() != expectedGeneration || mAudioClientInvalidated || ! mAudioClient || ! renderClient || ! mRingBuffer )
			return false;
		myPlaybackEpoch = mPlaybackEpoch.load();
		if( ! getWriteFramesAvailable( &numWriteFramesAvailable ) )
			return false;
	}

	if( numWriteFramesAvailable == 0 )
		return true;

	while( mNumFramesBuffered < numWriteFramesAvailable ) {
		if( ! mOutputDeviceNode->isEnabled() || ! mStreamStarted.load() || mPlaybackEpoch.load() != myPlaybackEpoch )
			break;
		size_t prevBuffered = mNumFramesBuffered;
		if( ! mOutputDeviceNode->renderInputs( expectedGeneration ) )
			return false; // context is gone or stream was torn down; exit render thread cleanly
		if( mStreamGeneration.load() != expectedGeneration || mAudioClientInvalidated || ! mRingBuffer )
			return false; // torn down or replaced during renderInputs
		if( mNumFramesBuffered == prevBuffered )
			break; // stopped or ring buffer write failed; avoid spinning forever in Release
	}

	// Serialize GetBuffer()/ReleaseBuffer() with Stop()/Reset()/Start() so exclusive-mode drivers
	// never observe concurrent buffer commits during stream state transitions.
	lock_guard<mutex> startStopLock( mStartStopMutex );
	if( ! mOutputDeviceNode->isEnabled() || ! mStreamStarted.load() )
		return true;
	if( mStreamGeneration.load() != expectedGeneration || mAudioClientInvalidated || ! mAudioClient || ! renderClient || ! mRingBuffer )
		return false;

	bool writeSilent = false;
	if( mNeedsRingBufferReset.exchange( false ) ) {
		mRingBuffer->clear();
		mNumFramesBuffered = 0;
		if( ! mExclusiveMode )
			return true;
		writeSilent = true;
	}

	if( ! mExclusiveMode ) {
		size_t currentAvailable = 0;
		if( ! getWriteFramesAvailable( &currentAvailable ) )
			return false;
		numWriteFramesAvailable = std::min( { numWriteFramesAvailable, currentAvailable, mNumFramesBuffered } );
		if( numWriteFramesAvailable == 0 )
			return true;
	}
	else if( mNumFramesBuffered < numWriteFramesAvailable ) {
		writeSilent = true;
	}

	BYTE *renderBuffer = nullptr;
	HRESULT hr = renderClient->GetBuffer( static_cast<UINT32>( numWriteFramesAvailable ), &renderBuffer );
	if( isDeviceLostHr( hr ) ) {
		CI_LOG_W( "IAudioRenderClient::GetBuffer() device invalidated: " << hresultToString( hr ) << " (0x" << hex << hr << dec << ")" );
		mAudioClientInvalidated = true;
		return false;
	}
	else if( hr == AUDCLNT_E_BUFFER_ERROR ) {
		// Documented transient error on exclusive streams; preserve buffered samples and retry on next pass.
		CI_LOG_W( "IAudioRenderClient::GetBuffer() returned AUDCLNT_E_BUFFER_ERROR, retrying on next pass." );
		return true;
	}
	else if( FAILED( hr ) || ! renderBuffer ) {
		CI_LOG_W( "IAudioRenderClient::GetBuffer() failed transiently: " << hresultToString( hr ) << " (0x" << hex << hr << dec << ")" );
		return true;
	}

	bool readSuccess = false;
	if( ! writeSilent ) {
		size_t numReadSamples = numWriteFramesAvailable * mNumChannels;

		readSuccess = mRingBuffer->read( (char *)renderBuffer, numReadSamples * mBytesPerSample );
		CI_ASSERT( readSuccess ); // since this is sync read / write, the read should always succeed.

		if( readSuccess && mNumFramesBuffered >= numWriteFramesAvailable ) {
			mNumFramesBuffered -= numWriteFramesAvailable;
		}
		else {
			mRingBuffer->clear();
			mNumFramesBuffered = 0;
		}
	}

	DWORD bufferFlags = readSuccess ? 0 : AUDCLNT_BUFFERFLAGS_SILENT;
	hr = renderClient->ReleaseBuffer( (UINT32)numWriteFramesAvailable, bufferFlags );
	if( isDeviceLostHr( hr ) ) {
		CI_LOG_W( "IAudioRenderClient::ReleaseBuffer() device invalidated: " << hresultToString( hr ) << " (0x" << hex << hr << dec << ")" );
		mAudioClientInvalidated = true;
		return false;
	}
	else if( FAILED( hr ) ) {
		CI_LOG_W( "IAudioRenderClient::ReleaseBuffer() failed: " << hresultToString( hr ) << " (0x" << hex << hr << dec << ")" );
	}
	else {
		mConsecutiveStallCount.store( 0 );
	}

	return true;
}

// This uses the "Multimedia Class Scheduler Service" (MMCSS) to increase the priority of the current thread.
// The priority increase can be seen in the threads debugger, it should have Priority = "Time Critical"
::HANDLE WasapiRenderClientImpl::increaseThreadPriority()
{
	DWORD taskIndex = 0;
	::HANDLE avrtHandle = ::AvSetMmThreadCharacteristics( L"Pro Audio", &taskIndex );
	if( ! avrtHandle )
		CI_LOG_W( "Unable to enable MMCSS for 'Pro Audio', error: " << GetLastError() );
	return avrtHandle;
}

// ----------------------------------------------------------------------------------------------------
// WasapiCaptureClientImpl
// ----------------------------------------------------------------------------------------------------

WasapiCaptureClientImpl::WasapiCaptureClientImpl( InputDeviceNodeWasapi *inputDeviceNode, bool exclusiveMode )
	: WasapiAudioClientImpl( exclusiveMode ), mInputDeviceNode( inputDeviceNode ), mMaxReadFrames( 0 )
{
}

WasapiCaptureClientImpl::~WasapiCaptureClientImpl()
{
	uninit();
}

void WasapiCaptureClientImpl::init()
{
	lock_guard<mutex> lock( mCaptureMutex );
	uninitLocked();

	auto device = mInputDeviceNode->getDevice();
	size_t numChannels = mInputDeviceNode->getNumChannels();
	if( mExclusiveMode ) {
		// Force the number of channels to match the device
		size_t deviceNumChannels = device->getNumInputChannels();
		if( numChannels != deviceNumChannels ) {
			numChannels = deviceNumChannels;
		}
	}

	try {
		initAudioClient( device, numChannels, nullptr );
		initCapture();

		const size_t baseFrames = std::max( mAudioClientNumFrames, mInputDeviceNode->getFramesPerBlock() );
		mMaxReadFrames = size_t( baseFrames * mInputDeviceNode->getRingBufferPaddingFactor() );

		mReadBuffer.setSize( mMaxReadFrames, mNumChannels );

		if( device->getSampleRate() != mInputDeviceNode->getSampleRate() ) {
			mConverter = audio::dsp::Converter::create( device->getSampleRate(), mInputDeviceNode->getSampleRate(), mNumChannels, mNumChannels, mMaxReadFrames );
			mConvertedReadBuffer.setSize( mConverter->getDestMaxFramesPerBlock(), mNumChannels );
		}
		else {
			mConverter.reset();
		}

		const size_t destCapacityFrames = std::max( mMaxReadFrames, mConverter ? mConverter->getDestMaxFramesPerBlock() : mMaxReadFrames ) * RINGBUFFER_PADDING_FACTOR;
		mRingBuffers.clear();
		for( size_t ch = 0; ch < mNumChannels; ch++ )
			mRingBuffers.emplace_back( destCapacityFrames );
	}
	catch( ... ) {
		uninitLocked();
		throw;
	}
}

void WasapiCaptureClientImpl::uninit()
{
	// Serialize against any in-flight process() / captureAudio() on the audio thread
	// without acquiring Context::mMutex (which may already be held by Context::~Context() or Node::connectInput()).
	lock_guard<mutex> lock( mCaptureMutex );
	uninitLocked();
}

void WasapiCaptureClientImpl::uninitLocked()
{
	// Release() the maintained IAudioCaptureClient and IAudioClient
	mCaptureClient.reset();
	mAudioClient.reset();
	mRingBuffers.clear();
	mConverter.reset();
	mNumFramesBuffered = 0;
	mAudioClientInvalidated = false;
}

void WasapiCaptureClientImpl::initCapture()
{
	CI_ASSERT( mAudioClient );

	::IAudioCaptureClient *captureClient = nullptr;
	HRESULT hr = mAudioClient->GetService( __uuidof( ::IAudioCaptureClient ), (void**)&captureClient );
	if( FAILED( hr ) || ! captureClient )
		throw WasapiExc( "Failed to acquire IAudioCaptureClient service", hr );

	mCaptureClient = ci::msw::makeComUnique( captureClient );
}

void WasapiCaptureClientImpl::captureAudio()
{
	if( mAudioClientInvalidated || ! mAudioClient || ! mCaptureClient || mRingBuffers.empty() )
		return;

	// Per Microsoft WASAPI docs, GetNextPacketSize() is only supported in shared mode.
	// In exclusive mode, call GetBuffer() directly until AUDCLNT_S_BUFFER_EMPTY.
	UINT32 numPacketFrames = 0;
	if( ! mExclusiveMode ) {
		HRESULT hr = mCaptureClient->GetNextPacketSize( &numPacketFrames );
		if( isDeviceLostHr( hr ) ) {
			CI_LOG_W( "mCaptureClient->GetNextPacketSize() device invalidated: " << hresultToString( hr ) << " (0x" << hex << hr << dec << ")" );
			mAudioClientInvalidated = true;
			return;
		}
		else if( FAILED( hr ) ) {
			CI_LOG_W( "mCaptureClient->GetNextPacketSize() failed: " << hresultToString( hr ) << " (0x" << hex << hr << dec << ")" );
			return;
		}
	}

	while( mExclusiveMode || numPacketFrames > 0 ) {
		if( ! mExclusiveMode ) {
			size_t minAvailDestFrames = mRingBuffers[0].getAvailableWrite();
			for( size_t ch = 1; ch < mRingBuffers.size(); ch++ )
				minAvailDestFrames = std::min( minAvailDestFrames, mRingBuffers[ch].getAvailableWrite() );

			size_t estimatedDestFrames = mConverter
				? static_cast<size_t>( std::ceil( (double)numPacketFrames * (double)mConverter->getDestSampleRate() / (double)mConverter->getSourceSampleRate() ) )
				: static_cast<size_t>( numPacketFrames );
			if( numPacketFrames > mMaxReadFrames || estimatedDestFrames > minAvailDestFrames ) {
				LOG_XRUN( "[" << mInputDeviceNode->getContext()->getNumProcessedFrames() << "] buffer overrun. mNumFramesBuffered: " << mNumFramesBuffered << ", numPacketFrames: " << numPacketFrames << ", minAvailDestFrames: " << minAvailDestFrames );
				mInputDeviceNode->markOverrun();
				return;
			}
		}

		BYTE *audioBuffer = nullptr;
		UINT32 numFramesAvailable = 0;
		DWORD flags = 0;
		HRESULT hr = mCaptureClient->GetBuffer( &audioBuffer, &numFramesAvailable, &flags, NULL, NULL );
		if( hr == AUDCLNT_S_BUFFER_EMPTY )
			return;
		if( isDeviceLostHr( hr ) ) {
			CI_LOG_W( "mCaptureClient->GetBuffer() device invalidated: " << hresultToString( hr ) << " (0x" << hex << hr << dec << ")" );
			mAudioClientInvalidated = true;
			return;
		}
		else if( hr == AUDCLNT_E_BUFFER_ERROR ) {
			CI_LOG_W( "mCaptureClient->GetBuffer() returned AUDCLNT_E_BUFFER_ERROR, retrying on next pass." );
			return;
		}
		else if( FAILED( hr ) ) {
			CI_LOG_W( "mCaptureClient->GetBuffer() failed: " << hresultToString( hr ) << " (0x" << hex << hr << dec << ")" );
			return;
		}

		if( numFramesAvailable > 0 ) {
			mReadBuffer.setNumFrames( numFramesAvailable );

			const size_t numSamples = numFramesAvailable * mNumChannels;
			if( ( flags & AUDCLNT_BUFFERFLAGS_SILENT ) || ! audioBuffer ) {
				mReadBuffer.zero();
			}
			else if( mNumChannels == 1 ) {
				if( mSampleFormat == WasapiSampleFormat::INT_16 )
					dsp::convert( (int16_t *)audioBuffer, mReadBuffer.getData(), numSamples );
				else if( mSampleFormat == WasapiSampleFormat::INT_24 )
					dsp::convertInt24ToFloat( (char *)audioBuffer, mReadBuffer.getData(), numSamples );
				else if( mSampleFormat == WasapiSampleFormat::INT_32 )
					deinterleaveInt32ToFloat( (const int32_t *)audioBuffer, mReadBuffer.getData(), numFramesAvailable, 1, 0xFFFFFFFFu );
				else if( mSampleFormat == WasapiSampleFormat::INT_24_IN_32 )
					deinterleaveInt32ToFloat( (const int32_t *)audioBuffer, mReadBuffer.getData(), numFramesAvailable, 1, 0xFFFFFF00u );
				else if( mSampleFormat == WasapiSampleFormat::FLOAT_32 )
					memcpy( mReadBuffer.getData(), audioBuffer, numSamples * mBytesPerSample );
			}
			else {
				if( mSampleFormat == WasapiSampleFormat::INT_16 )
					dsp::deinterleave( (int16_t *)audioBuffer, mReadBuffer.getData(), numFramesAvailable, mNumChannels, numFramesAvailable );
				else if( mSampleFormat == WasapiSampleFormat::INT_24 )
					dsp::deinterleaveInt24ToFloat( (char *)audioBuffer, mReadBuffer.getData(), numFramesAvailable, mNumChannels, numFramesAvailable );
				else if( mSampleFormat == WasapiSampleFormat::INT_32 )
					deinterleaveInt32ToFloat( (const int32_t *)audioBuffer, mReadBuffer.getData(), numFramesAvailable, mNumChannels, 0xFFFFFFFFu );
				else if( mSampleFormat == WasapiSampleFormat::INT_24_IN_32 )
					deinterleaveInt32ToFloat( (const int32_t *)audioBuffer, mReadBuffer.getData(), numFramesAvailable, mNumChannels, 0xFFFFFF00u );
				else if( mSampleFormat == WasapiSampleFormat::FLOAT_32 )
					dsp::deinterleave( (float *)audioBuffer, mReadBuffer.getData(), numFramesAvailable, mNumChannels, numFramesAvailable );
			}

			const Buffer *writeSrc = &mReadBuffer;
			size_t framesToWrite = numFramesAvailable;
			if( mConverter ) {
				if( numFramesAvailable > mConverter->getSourceMaxFramesPerBlock() ) {
					mConverter = audio::dsp::Converter::create( mConverter->getSourceSampleRate(), mConverter->getDestSampleRate(), mNumChannels, mNumChannels, numFramesAvailable );
					mConvertedReadBuffer.setSize( mConverter->getDestMaxFramesPerBlock(), mNumChannels );
				}
				pair<size_t, size_t> count = mConverter->convert( &mReadBuffer, &mConvertedReadBuffer );
				writeSrc = &mConvertedReadBuffer;
				framesToWrite = count.second;
			}

			size_t minAvailWrite = mRingBuffers[0].getAvailableWrite();
			for( size_t ch = 1; ch < mRingBuffers.size(); ch++ )
				minAvailWrite = std::min( minAvailWrite, mRingBuffers[ch].getAvailableWrite() );

			if( framesToWrite > minAvailWrite ) {
				LOG_XRUN( "[" << mInputDeviceNode->getContext()->getNumProcessedFrames() << "] buffer overrun. framesToWrite: " << framesToWrite << ", minAvailWrite: " << minAvailWrite );
				mInputDeviceNode->markOverrun();
			}
			else if( framesToWrite > 0 ) {
				bool allWritten = true;
				for( size_t ch = 0; ch < mNumChannels; ch++ ) {
					if( ! mRingBuffers[ch].write( writeSrc->getChannel( ch ), framesToWrite ) )
						allWritten = false;
				}
				if( allWritten )
					mNumFramesBuffered += framesToWrite;
				else
					mInputDeviceNode->markOverrun();
			}
		}

		hr = mCaptureClient->ReleaseBuffer( numFramesAvailable );
		if( isDeviceLostHr( hr ) ) {
			CI_LOG_W( "mCaptureClient->ReleaseBuffer() device invalidated: " << hresultToString( hr ) << " (0x" << hex << hr << dec << ")" );
			mAudioClientInvalidated = true;
			return;
		}
		else if( FAILED( hr ) ) {
			CI_LOG_W( "mCaptureClient->ReleaseBuffer() failed: " << hresultToString( hr ) << " (0x" << hex << hr << dec << ")" );
			return;
		}

		if( mExclusiveMode ) {
			if( numFramesAvailable == 0 )
				break;
		}
		else {
			hr = mCaptureClient->GetNextPacketSize( &numPacketFrames );
			if( isDeviceLostHr( hr ) ) {
				CI_LOG_W( "mCaptureClient->GetNextPacketSize() device invalidated: " << hresultToString( hr ) << " (0x" << hex << hr << dec << ")" );
				mAudioClientInvalidated = true;
				return;
			}
			else if( FAILED( hr ) ) {
				CI_LOG_W( "mCaptureClient->GetNextPacketSize() failed: " << hresultToString( hr ) << " (0x" << hex << hr << dec << ")" );
				return;
			}
		}
	}
}

// ----------------------------------------------------------------------------------------------------
// OutputDeviceNodeWasapi
// ----------------------------------------------------------------------------------------------------

OutputDeviceNodeWasapi::OutputDeviceNodeWasapi( const DeviceRef &device, bool exclusiveMode, const Format &format )
	: OutputDeviceNode( device, format ), mRenderImpl( new WasapiRenderClientImpl( this, exclusiveMode ) )
{
}

OutputDeviceNodeWasapi::~OutputDeviceNodeWasapi()
{
	if( mRenderImpl )
		mRenderImpl->uninit();
}

bool OutputDeviceNodeWasapi::isDeviceClientHealthy() const
{
	if( ! getDevice() || ! isInitialized() || ! mRenderImpl )
		return false;

	lock_guard<mutex> lock( mRenderImpl->mLifecycleMutex );
	return mRenderImpl->mAudioClient != nullptr
		&& mRenderImpl->mRenderThread != nullptr
		&& ::WaitForSingleObject( mRenderImpl->mRenderThread, 0 ) == WAIT_TIMEOUT
		&& ! mRenderImpl->mAudioClientInvalidated.load();
}

void OutputDeviceNodeWasapi::initialize()
{
	DeviceRef device = getDevice();
	if( ! device ) {
		mRenderImpl->uninit();
		return;
	}
	if( auto *manager = dynamic_cast<DeviceManagerWasapi *>( Context::deviceManager() ) ) {
		if( ! manager->isDeviceActive( device ) ) {
			mRenderImpl->uninit();
			return;
		}
	}

	if( mRenderImpl->mAudioClient && mRenderImpl->mRenderThread && ! mRenderImpl->mAudioClientInvalidated ) {
		// Avoid extra hardware initialization, this can happen when we re-initializes the entire
		// graph because the frames per block had to be changed
		LOG_AUDIOCLIENT( "already initialized, returning." );
		return;
	}

	bool reconfigureSummingBuffers = false;

	try {
		mRenderImpl->init();

		if( getNumChannels() != mRenderImpl->mNumChannels ) {
			// specified channel count was unsuitable for IAudioClient.
			// kludge: Update OutputDeviceNode's channels to match the number requested from IAudioClient.
			// - this will call Node::uninitializeImpl(), but that won't do anything because we haven't completed our initialization yet.
			setNumChannels( mRenderImpl->mNumChannels );
			reconfigureSummingBuffers = true;
			mNeedsReconfigureConnections = true;
		}

		if( reconfigureSummingBuffers )
			setupProcessWithSumming();

		// this buffer is used to convert samples pulled from inputs into whatever format the IRenderClient needs, then pushed into a ring buffer
		mSampleBuffer.resize( getFramesPerBlock() * getNumChannels() * mRenderImpl->mBytesPerSample );
	}
	catch( ... ) {
		mRenderImpl->uninit();
		throw;
	}
}

void OutputDeviceNodeWasapi::uninitialize()
{
	mRenderImpl->uninit();
}

void OutputDeviceNodeWasapi::enableProcessing()
{
	DeviceRef device = getDevice();
	auto *manager = dynamic_cast<DeviceManagerWasapi *>( Context::deviceManager() );
	if( ! device || ( manager && ! manager->isDeviceActive( device ) ) ) {
		markPendingResume();
		clearEnabledState();
		return;
	}

	bool needsReinit = false;
	{
		lock_guard<mutex> lock( mRenderImpl->mLifecycleMutex );
		bool renderThreadDead = ( ! mRenderImpl->mRenderThread || ::WaitForSingleObject( mRenderImpl->mRenderThread, 0 ) == WAIT_OBJECT_0 );
		needsReinit = ( renderThreadDead || ! mRenderImpl->mAudioClient || mRenderImpl->mAudioClientInvalidated );
	}

	if( needsReinit ) {
		if( auto ctx = getContext() ) {
			if( ctx->isAudioThread() ) {
				CI_LOG_W( "Cannot reinitialize invalidated WASAPI output on the audio thread." );
				clearEnabledState();
				return;
			}
		}

		bool reinitOk = true;
		bool deviceLost = false;
		bool wasAutoEnabled = isAutoEnabled();
		if( wasAutoEnabled )
			setAutoEnabled( false );
		try {
			// Join any exiting render thread before reconfiguring buffers or connections.
			if( isInitialized() )
				uninitializeImpl();
			initializeImpl();
		}
		catch( const WasapiExc &exc ) {
			CI_LOG_E( "Output reinitialize failed in enableProcessing(): " << exc.what() );
			reinitOk = false;
			deviceLost = isDeviceLostHr( static_cast<HRESULT>( exc.getCode() ) ) || ( manager && ! manager->isDeviceActive( device ) );
		}
		catch( const std::exception &exc ) {
			CI_LOG_E( "Output reinitialize failed in enableProcessing(): " << exc.what() );
			reinitOk = false;
			deviceLost = ( manager && ! manager->isDeviceActive( device ) );
		}
		catch( ... ) {
			CI_LOG_E( "Output reinitialize failed in enableProcessing() with unknown exception." );
			reinitOk = false;
			deviceLost = ( manager && ! manager->isDeviceActive( device ) );
		}
		if( wasAutoEnabled )
			setAutoEnabled( true );

		if( ! reinitOk ) {
			clearEnabledState();
			if( deviceLost )
				markPendingResume();
			return;
		}
	}

	if( mNeedsReconfigureConnections ) {
		bool reconfigOk = true;
		try {
			configureConnections();
			mNeedsReconfigureConnections = false;
		}
		catch( const std::exception &exc ) {
			CI_LOG_E( "Output configureConnections() failed in enableProcessing(): " << exc.what() );
			reconfigOk = false;
		}
		catch( ... ) {
			CI_LOG_E( "Output configureConnections() failed in enableProcessing() with unknown exception." );
			reconfigOk = false;
		}
		if( ! reconfigOk ) {
			clearEnabledState();
			return;
		}
	}

	lock_guard<mutex> startStopLock( mRenderImpl->mStartStopMutex );
	if( ! isEnabled() )
		return;

	unique_ptr<::IAudioClient, ci::msw::ComDeleter> audioClient;
	{
		lock_guard<mutex> lock( mRenderImpl->mLifecycleMutex );
		if( mRenderImpl->mRenderThread && mRenderImpl->mAudioClient && ! mRenderImpl->mAudioClientInvalidated ) {
			::IAudioClient *raw = mRenderImpl->mAudioClient.get();
			raw->AddRef();
			audioClient = ci::msw::makeComUnique( raw );
		}
	}

	bool startFailed = false;
	bool startDeviceLost = false;
	if( ! audioClient ) {
		startFailed = true;
		startDeviceLost = ( manager && ! manager->isDeviceActive( device ) );
	}
	else {
		if( mRenderImpl->mRenderSamplesReadyEvent )
			::ResetEvent( mRenderImpl->mRenderSamplesReadyEvent );

		if( mRenderImpl->mExclusiveMode ) {
			// Exclusive event-driven streams expect the endpoint buffer to be primed before Start()
			// (both after Initialize() and after Stop()+Reset()) so the hardware DMA event loop starts reliably.
			::IAudioRenderClient *rawPrimeClient = nullptr;
			HRESULT primeHr = audioClient->GetService( __uuidof( ::IAudioRenderClient ), (void **)&rawPrimeClient );
			if( SUCCEEDED( primeHr ) && rawPrimeClient ) {
				auto primeClient = ci::msw::makeComUnique( rawPrimeClient );
				BYTE *primeBuffer = nullptr;
				const UINT32 primeFrames = static_cast<UINT32>( mRenderImpl->mAudioClientNumFrames );
				primeHr = primeClient->GetBuffer( primeFrames, &primeBuffer );
				if( SUCCEEDED( primeHr ) && primeBuffer )
					primeHr = primeClient->ReleaseBuffer( primeFrames, AUDCLNT_BUFFERFLAGS_SILENT );
			}
			if( isDeviceLostHr( primeHr ) ) {
				CI_LOG_W( "Output exclusive pre-fill failed with device invalidated: " << hresultToString( primeHr ) );
				mRenderImpl->mAudioClientInvalidated = true;
				startFailed = true;
				startDeviceLost = true;
			}
		}

		if( ! startFailed ) {
			HRESULT hr = audioClient->Start();
			if( hr == AUDCLNT_E_NOT_STOPPED ) {
				CI_LOG_W( "Output IAudioClient::Start() returned AUDCLNT_E_NOT_STOPPED (already running)." );
				mRenderImpl->mStreamStarted = true;
				mRenderImpl->mLastStartTickMs = ::GetTickCount64();
			}
			else if( isDeviceLostHr( hr ) ) {
				CI_LOG_W( "Output IAudioClient::Start() failed with device invalidated: " << hresultToString( hr ) );
				mRenderImpl->mAudioClientInvalidated = true;
				startFailed = true;
				startDeviceLost = true;
			}
			else if( FAILED( hr ) ) {
				CI_LOG_E( "Output IAudioClient::Start() failed: " << hresultToString( hr ) << " (0x" << hex << hr << dec << ")" );
				mRenderImpl->mAudioClientInvalidated = true;
				startFailed = true;
			}
			else {
				mRenderImpl->mStreamStarted = true;
				mRenderImpl->mLastStartTickMs = ::GetTickCount64();
			}
		}
	}

	if( startFailed ) {
		clearEnabledState();
		if( startDeviceLost ) {
			markPendingResume();
			if( manager )
				manager->notifyStreamInvalidated();
		}
	}
}

void OutputDeviceNodeWasapi::disableProcessing()
{
	lock_guard<mutex> startStopLock( mRenderImpl->mStartStopMutex );
	if( isEnabled() )
		return;

	unique_ptr<::IAudioClient, ci::msw::ComDeleter> audioClient;
	{
		lock_guard<mutex> lock( mRenderImpl->mLifecycleMutex );
		// Check mRenderThread first so we never read mAudioClient while initAudioClient() is creating/retrying it.
		if( ! mRenderImpl->mRenderThread || ! mRenderImpl->mAudioClient || mRenderImpl->mAudioClientInvalidated )
			return;
		::IAudioClient *raw = mRenderImpl->mAudioClient.get();
		raw->AddRef();
		audioClient = ci::msw::makeComUnique( raw );
	}

	mRenderImpl->mStreamStarted = false;
	HRESULT hr = audioClient->Stop();

	// Note: some drivers return undocumented non-S_OK codes (e.g. 0x10000000) or AUDCLNT_E_DEVICE_INVALIDATED on Stop()
	if( hr != S_OK && hr != S_FALSE ) {
		if( isDeviceLostHr( hr ) )
			mRenderImpl->mAudioClientInvalidated = true;
		string hrStr = hresultToString( hr );
		CI_LOG_W( "Output IAudioClient::Stop() returned non-OK hresult: 0x" << hex << hr << dec << ", as string: " << hrStr );
	}

	if( SUCCEEDED( hr ) && ! mRenderImpl->mAudioClientInvalidated ) {
		HRESULT resetHr = audioClient->Reset();
		if( isDeviceLostHr( resetHr ) ) {
			mRenderImpl->mAudioClientInvalidated = true;
			CI_LOG_W( "Output IAudioClient::Reset() device invalidated: " << hresultToString( resetHr ) );
		}
		else if( FAILED( resetHr ) ) {
			CI_LOG_W( "Output IAudioClient::Reset() failed: " << hresultToString( resetHr ) << " (0x" << hex << resetHr << dec << ")" );
		}
	}

	mRenderImpl->mPlaybackEpoch.fetch_add( 1 );
	mRenderImpl->mNeedsRingBufferReset = true;
	mRenderImpl->mLastStartTickMs = 0;
	if( mRenderImpl->mRenderSamplesReadyEvent )
		::ResetEvent( mRenderImpl->mRenderSamplesReadyEvent );
}

bool OutputDeviceNodeWasapi::renderInputs( uint64_t expectedGeneration )
{
	auto ctx = getContext();
	if( ! ctx )
		return false;

	// Avoid deadlocking if a control thread holds ctx->getMutex() while calling uninit() (which joins this thread).
	unique_lock<mutex> lock( ctx->getMutex(), std::try_to_lock );
	int spinCount = 0;
	while( ! lock.owns_lock() ) {
		if( mRenderImpl->mStreamGeneration.load() != expectedGeneration )
			return false;
		DWORD waitMs = ( spinCount++ < 4 ) ? 0 : 1;
		if( ::WaitForSingleObject( mRenderImpl->mRenderShouldQuitEvent, waitMs ) == WAIT_OBJECT_0 )
			return false;
		if( waitMs == 0 )
			std::this_thread::yield();
		if( lock.try_lock() )
			break;
	}

	// verify context still exists, since its destructor may have been holding the lock
	ctx = getContext();
	if( ! ctx )
		return false;

	auto isStreamActive = [&]() {
		return mRenderImpl->mStreamGeneration.load() == expectedGeneration
			&& ! mRenderImpl->mAudioClientInvalidated
			&& mRenderImpl->mRingBuffer != nullptr;
	};

	if( ! isStreamActive() )
		return false;

	if( ! isEnabled() || ! mRenderImpl->mStreamStarted.load() || mRenderImpl->mNeedsRingBufferReset.load() )
		return true; // stopped while waiting on graph lock; bail before advancing graph state

	bool completedBlock = false;
	struct AbortGuard {
		Context*	ctx;
		bool&		completed;
		~AbortGuard()
		{
			if( ! completed )
				ctx->abortProcess();
		}
	} abortGuard{ ctx.get(), completedBlock };

	ctx->preProcess();

	// A scheduled callback in preProcess() may have uninitialized, reinitialized, or disabled this output.
	if( ! isStreamActive() )
		return false;
	if( ! isEnabled() || ! mRenderImpl->mStreamStarted.load() || mRenderImpl->mNeedsRingBufferReset.load() )
		return true;

	auto internalBuffer = getInternalBuffer();
	if( ! internalBuffer || internalBuffer->isEmpty() )
		return false;
	internalBuffer->zero();
	pullInputs( internalBuffer );

	// A process callback may have uninitialized or reinitialized this output on the render thread.
	if( ! isStreamActive() )
		return false;

	if( checkNotClipping() )
		internalBuffer->zero();

	const auto &sampleFormat = mRenderImpl->mSampleFormat;
	const size_t numFrames = internalBuffer->getNumFrames();
	const size_t numChannels = internalBuffer->getNumChannels();
	const size_t requiredBytes = numFrames * numChannels * mRenderImpl->mBytesPerSample;
	if( mSampleBuffer.size() < requiredBytes )
		return false;
	if( sampleFormat == WasapiSampleFormat::FLOAT_32 ) {
		dsp::interleave( internalBuffer->getData(), (float *)mSampleBuffer.data(), numFrames, numChannels, numFrames );
	}
	else if( sampleFormat == WasapiSampleFormat::INT_32 ) {
		interleaveFloatToInt32( internalBuffer->getData(), (int32_t *)mSampleBuffer.data(), numFrames, numChannels, 0xFFFFFFFFu );
	}
	else if( sampleFormat == WasapiSampleFormat::INT_24_IN_32 ) {
		interleaveFloatToInt32( internalBuffer->getData(), (int32_t *)mSampleBuffer.data(), numFrames, numChannels, 0xFFFFFF00u );
	}
	else if( sampleFormat == WasapiSampleFormat::INT_16 ) {
		dsp::interleave( internalBuffer->getData(), (int16_t *)mSampleBuffer.data(), numFrames, numChannels, numFrames );
	}
	else if( sampleFormat == WasapiSampleFormat::INT_24 ) {
		if( numChannels == 1 )
			dsp::convertFloatToInt24( internalBuffer->getData(), mSampleBuffer.data(), numFrames );
		else
			dsp::interleaveFloatToInt24( internalBuffer->getData(), mSampleBuffer.data(), numFrames, numChannels, numFrames );
	}
	else {
		CI_ASSERT_NOT_REACHABLE();
	}

	bool writeSuccess = mRenderImpl->mRingBuffer->write( mSampleBuffer.data(), requiredBytes );
	CI_ASSERT( writeSuccess ); // Since this is sync read / write, the write should always succeed.
	if( writeSuccess )
		mRenderImpl->mNumFramesBuffered += numFrames;

	ctx->postProcess();
	completedBlock = true;
	return true;
}

// ----------------------------------------------------------------------------------------------------
// InputDeviceNodeWasapi
// ----------------------------------------------------------------------------------------------------

InputDeviceNodeWasapi::InputDeviceNodeWasapi( const DeviceRef &device, bool exclusiveMode, const Format &format )
	: InputDeviceNode( device, format ), mCaptureImpl( new WasapiCaptureClientImpl( this, exclusiveMode ) )
{
}

InputDeviceNodeWasapi::~InputDeviceNodeWasapi()
{
	if( mCaptureImpl )
		mCaptureImpl->uninit();
}

bool InputDeviceNodeWasapi::isDeviceClientHealthy() const
{
	if( ! getDevice() || ! isInitialized() || ! mCaptureImpl )
		return false;

	lock_guard<mutex> lock( mCaptureImpl->mCaptureMutex );
	return mCaptureImpl->mAudioClient != nullptr
		&& mCaptureImpl->mCaptureClient != nullptr
		&& ! mCaptureImpl->mAudioClientInvalidated.load();
}

void InputDeviceNodeWasapi::initialize()
{
	DeviceRef device = getDevice();
	if( ! device ) {
		mCaptureImpl->uninit();
		return;
	}
	if( auto *manager = dynamic_cast<DeviceManagerWasapi *>( Context::deviceManager() ) ) {
		if( ! manager->isDeviceActive( device ) ) {
			mCaptureImpl->uninit();
			return;
		}
	}

	try {
		mCaptureImpl->init();

		if( getNumChannels() != mCaptureImpl->mNumChannels ) {
			// Specified channel count was unsuitable for IAudioClient (e.g. stereo requested on mono mic,
			// or exclusive mode negotiated stereo when mono was requested).
			setNumChannels( mCaptureImpl->mNumChannels );
			setupProcessWithSumming();
		}

		// If the graph was torn down and rebuilt (e.g. output device/format change) while this input remained enabled,
		// restart the freshly created WASAPI capture client so audio capture resumes seamlessly.
		if( isEnabled() )
			enableProcessing();
	}
	catch( ... ) {
		mCaptureImpl->uninit();
		throw;
	}
}

void InputDeviceNodeWasapi::uninitialize()
{
	mCaptureImpl->uninit();
}

void InputDeviceNodeWasapi::enableProcessing()
{
	DeviceRef device = getDevice();
	auto *manager = dynamic_cast<DeviceManagerWasapi *>( Context::deviceManager() );
	if( ! device || ( manager && ! manager->isDeviceActive( device ) ) ) {
		markPendingResume();
		clearEnabledState();
		return;
	}

	bool needsReinit = false;
	{
		lock_guard<mutex> lock( mCaptureImpl->mCaptureMutex );
		needsReinit = ( ! mCaptureImpl->mAudioClient || mCaptureImpl->mAudioClientInvalidated );
	}

	if( needsReinit ) {
		if( auto ctx = getContext() ) {
			if( ctx->isAudioThread() ) {
				CI_LOG_W( "Cannot reinitialize invalidated WASAPI input on the audio thread." );
				clearEnabledState();
				return;
			}
		}

		bool reinitOk = true;
		bool deviceLost = false;
		try {
			// Reinitialize only the WASAPI capture client under mCaptureMutex; process() handles
			// any negotiated channel count mismatch safely without mutating graph buffers under ctx->getMutex().
			mCaptureImpl->init();
		}
		catch( const WasapiExc &exc ) {
			CI_LOG_E( "Input reinitialize failed in enableProcessing(): " << exc.what() );
			reinitOk = false;
			deviceLost = isDeviceLostHr( static_cast<HRESULT>( exc.getCode() ) ) || ( manager && ! manager->isDeviceActive( device ) );
		}
		catch( const std::exception &exc ) {
			CI_LOG_E( "Input reinitialize failed in enableProcessing(): " << exc.what() );
			reinitOk = false;
			deviceLost = ( manager && ! manager->isDeviceActive( device ) );
		}
		catch( ... ) {
			CI_LOG_E( "Input reinitialize failed in enableProcessing() with unknown exception." );
			reinitOk = false;
			deviceLost = ( manager && ! manager->isDeviceActive( device ) );
		}

		if( ! reinitOk ) {
			clearEnabledState();
			if( deviceLost )
				markPendingResume();
			return;
		}
	}

	lock_guard<mutex> startStopLock( mCaptureImpl->mStartStopMutex );
	bool failed = false;
	bool deviceLost = false;
	{
		lock_guard<mutex> lock( mCaptureImpl->mCaptureMutex );
		if( ! isEnabled() )
			return;
		if( ! mCaptureImpl->mAudioClient || mCaptureImpl->mAudioClientInvalidated ) {
			failed = true;
			deviceLost = ( manager && ! manager->isDeviceActive( device ) );
		}
		else {
			HRESULT hr = mCaptureImpl->mAudioClient->Start();
			if( hr == AUDCLNT_E_NOT_STOPPED ) {
				CI_LOG_W( "Input IAudioClient::Start() returned AUDCLNT_E_NOT_STOPPED (already running)." );
			}
			else if( isDeviceLostHr( hr ) ) {
				CI_LOG_W( "Input IAudioClient::Start() failed with device invalidated: " << hresultToString( hr ) );
				mCaptureImpl->mAudioClientInvalidated = true;
				failed = true;
				deviceLost = true;
			}
			else if( FAILED( hr ) ) {
				CI_LOG_E( "Input IAudioClient::Start() failed: " << hresultToString( hr ) << " (0x" << hex << hr << dec << ")" );
				mCaptureImpl->mAudioClientInvalidated = true;
				failed = true;
			}
		}
	}

	if( failed ) {
		clearEnabledState();
		if( deviceLost ) {
			markPendingResume();
			if( manager )
				manager->notifyStreamInvalidated();
		}
	}
}

void InputDeviceNodeWasapi::disableProcessing()
{
	lock_guard<mutex> startStopLock( mCaptureImpl->mStartStopMutex );
	lock_guard<mutex> lock( mCaptureImpl->mCaptureMutex );
	if( isEnabled() )
		return;
	if( ! mCaptureImpl->mAudioClient || mCaptureImpl->mAudioClientInvalidated )
		return;

	HRESULT hr = mCaptureImpl->mAudioClient->Stop();
	if( hr != S_OK && hr != S_FALSE ) {
		if( isDeviceLostHr( hr ) )
			mCaptureImpl->mAudioClientInvalidated = true;
		string hrStr = hresultToString( hr );
		CI_LOG_W( "Input IAudioClient::Stop() returned non-OK hresult: 0x" << hex << hr << dec << ", as string: " << hrStr );
	}

	if( SUCCEEDED( hr ) && ! mCaptureImpl->mAudioClientInvalidated ) {
		HRESULT resetHr = mCaptureImpl->mAudioClient->Reset();
		if( isDeviceLostHr( resetHr ) ) {
			mCaptureImpl->mAudioClientInvalidated = true;
			CI_LOG_W( "Input IAudioClient::Reset() device invalidated: " << hresultToString( resetHr ) );
		}
		else if( FAILED( resetHr ) ) {
			CI_LOG_W( "Input IAudioClient::Reset() failed: " << hresultToString( resetHr ) << " (0x" << hex << resetHr << dec << ")" );
		}
		mCaptureImpl->clearBuffersLocked();
	}
}

void InputDeviceNodeWasapi::process( Buffer *buffer )
{
	unique_lock<mutex> lock( mCaptureImpl->mCaptureMutex, std::try_to_lock );
	if( ! lock.owns_lock() || mCaptureImpl->mAudioClientInvalidated || ! mCaptureImpl->mCaptureClient ) {
		buffer->zero();
		return;
	}

	mCaptureImpl->captureAudio();
	if( mCaptureImpl->mAudioClientInvalidated ) {
		buffer->zero();
		lock.unlock();
		disable();
		markPendingResume();
		if( auto mgr = dynamic_pointer_cast<DeviceManagerWasapi>( Context::getDeviceManagerShared() ) )
			mgr->notifyStreamInvalidated();
		return;
	}

	const size_t framesNeeded = buffer->getNumFrames();
	if( mCaptureImpl->mNumFramesBuffered < framesNeeded ) {
		LOG_XRUN( "[" << getContext()->getNumProcessedFrames() << "] buffer underrun. failed to read from ringbuffer, mCaptureImpl->mNumFramesBuffered: " << mCaptureImpl->mNumFramesBuffered << ", framesNeeded: " << framesNeeded );
		markUnderrun();
		buffer->zero();
		return;
	}

	const size_t numCopyChannels = std::min( { getNumChannels(), buffer->getNumChannels(), mCaptureImpl->mRingBuffers.size() } );
	for( size_t ch = 0; ch < numCopyChannels; ch++ ) {
		bool readSuccess = mCaptureImpl->mRingBuffers[ch].read( buffer->getChannel( ch ), framesNeeded );
		CI_VERIFY( readSuccess );
	}
	// Drain any surplus negotiated channels so all ring buffers stay synchronized with mNumFramesBuffered
	for( size_t ch = numCopyChannels; ch < mCaptureImpl->mRingBuffers.size(); ch++ ) {
		float discard[256];
		size_t remaining = framesNeeded;
		while( remaining > 0 ) {
			size_t chunk = std::min( remaining, sizeof( discard ) / sizeof( discard[0] ) );
			bool readSuccess = mCaptureImpl->mRingBuffers[ch].read( discard, chunk );
			CI_VERIFY( readSuccess );
			remaining -= chunk;
		}
	}
	for( size_t ch = numCopyChannels; ch < buffer->getNumChannels(); ch++ )
		memset( buffer->getChannel( ch ), 0, framesNeeded * sizeof( float ) );

	mCaptureImpl->mNumFramesBuffered -= framesNeeded;
}

// ----------------------------------------------------------------------------------------------------
// ContextWasapi
// ----------------------------------------------------------------------------------------------------

ContextWasapi::ContextWasapi()
{
	ci::msw::initializeCom();
}

OutputDeviceNodeRef ContextWasapi::createOutputDeviceNode( const DeviceRef &device, const Node::Format &format )
{
	return makeNode( new OutputDeviceNodeWasapi( device, mExclusiveMode, format ) );
}

InputDeviceNodeRef ContextWasapi::createInputDeviceNode( const DeviceRef &device, const Node::Format &format )
{
	return makeNode( new InputDeviceNodeWasapi( device, mExclusiveMode, format ) );
}

// ----------------------------------------------------------------------------------------------------
// MARK: - WasapiExc
// ----------------------------------------------------------------------------------------------------

WasapiExc::WasapiExc( const std::string &description )
	: AudioExc( description )
{
}

WasapiExc::WasapiExc( const std::string &description, int32_t hr )
	: AudioExc( "", hr ) 
{
	stringstream ss;
	ss << description << " (HRESULT: " << hex << hr << dec << ", '" << hresultToString( hr ) << "')";
	setDescription( ss.str() );
}

} } } // namespace cinder::audio::msw

#endif // ( _WIN32_WINNT >= _WIN32_WINNT_VISTA )
