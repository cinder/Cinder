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

#include "asio/asio.hpp"

#include "cinder/audio/msw/DeviceManagerWasapi.h"
#include "cinder/audio/msw/MswUtil.h"
#include "cinder/CinderAssert.h"
#include "cinder/Log.h"
#include "cinder/msw/CinderMsw.h"
#include "cinder/app/AppBase.h"

#include <initguid.h> // must be included before mmdeviceapi.h for the pkey defines to be properly instantiated. Both must be first included from a translation unit.
#include <mmdeviceapi.h>
#include <Functiondiscoverykeys_devpkey.h>
#include <Audioclient.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <limits>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <utility>

using namespace std;

namespace cinder { namespace audio { namespace msw {

namespace {

constexpr auto kDefaultDebounceQuietWindow = chrono::milliseconds( 50 );
constexpr auto kDefaultDebounceMaxWindow   = chrono::milliseconds( 150 );
constexpr int  kMaxFailedScanRetries       = 2;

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

// Balanced per-scope COM initialization that respects existing STA/MTA apartments without leaking.
struct ScopedComInit {
	bool mShouldUninit = false;

	explicit ScopedComInit( DWORD coInit = COINIT_MULTITHREADED )
	{
		HRESULT hr = ::CoInitializeEx( nullptr, coInit );
		if( SUCCEEDED( hr ) )
			mShouldUninit = true;
		// RPC_E_CHANGED_MODE means this thread already initialized COM in the other apartment;
		// COM calls are valid and we must not call CoUninitialize().
	}
	~ScopedComInit()
	{
		if( mShouldUninit )
			::CoUninitialize();
	}

	ScopedComInit( const ScopedComInit & ) = delete;
	ScopedComInit& operator=( const ScopedComInit & ) = delete;
};

inline bool isPropertyKeyEqual( const ::PROPERTYKEY &a, const ::PROPERTYKEY &b )
{
	return a.pid == b.pid && ::IsEqualGUID( a.fmtid, b.fmtid ) != 0;
}

void extractWaveFormatDetails( const ::WAVEFORMATEX *format, size_t availableBytes,
	size_t *outChannels, size_t *outSampleRate, uint16_t *outBitsPerSample, uint16_t *outValidBitsPerSample, uint32_t *outChannelMask )
{
	if( ! format || availableBytes < sizeof( ::WAVEFORMATEX ) )
		return;

	*outChannels = format->nChannels;
	*outSampleRate = format->nSamplesPerSec;
	*outBitsPerSample = format->wBitsPerSample;
	*outValidBitsPerSample = format->wBitsPerSample;
	*outChannelMask = 0;

	if( format->wFormatTag == WAVE_FORMAT_EXTENSIBLE && availableBytes >= sizeof( ::WAVEFORMATEXTENSIBLE ) ) {
		const auto *ext = reinterpret_cast<const ::WAVEFORMATEXTENSIBLE *>( format );
		*outChannelMask = ext->dwChannelMask;
		if( ext->Samples.wValidBitsPerSample > 0 )
			*outValidBitsPerSample = ext->Samples.wValidBitsPerSample;
	}
}

string queryDefaultEndpointKey( ::IMMDeviceEnumerator *enumerator, ::EDataFlow flow )
{
	if( ! enumerator )
		return string();

	::IMMDevice *device = nullptr;
	HRESULT hr = enumerator->GetDefaultAudioEndpoint( flow, eConsole, &device );
	if( FAILED( hr ) || ! device )
		return string();

	auto devicePtr = ci::msw::makeComUnique( device );

	::LPWSTR idStrRaw = nullptr;
	hr = device->GetId( &idStrRaw );
	if( FAILED( hr ) || ! idStrRaw )
		return string();

	unique_ptr<WCHAR, decltype( &::CoTaskMemFree )> idStr( idStrRaw, &::CoTaskMemFree );
	return ci::msw::toUtf8String( idStr.get() );
}

} // anonymous namespace

// ----------------------------------------------------------------------------------------------------
// Internal Types
// ----------------------------------------------------------------------------------------------------

struct DeviceManagerWasapi::PendingBatch {
	bool			mDevicesDirty = false;
	bool			mForceDevicesChanged = false;
	bool			mDefaultOutputChanged = false;
	bool			mDefaultInputChanged = false;
	set<wstring>	mFormatChangedIds;
	int				mRetryCount = 0;

	bool empty() const
	{
		return ! mDevicesDirty && ! mForceDevicesChanged && ! mDefaultOutputChanged && ! mDefaultInputChanged && mFormatChangedIds.empty();
	}

	void mergeFrom( const PendingBatch &other )
	{
		mDevicesDirty = mDevicesDirty || other.mDevicesDirty;
		mForceDevicesChanged = mForceDevicesChanged || other.mForceDevicesChanged;
		mDefaultOutputChanged = mDefaultOutputChanged || other.mDefaultOutputChanged;
		mDefaultInputChanged = mDefaultInputChanged || other.mDefaultInputChanged;
		mFormatChangedIds.insert( other.mFormatChangedIds.begin(), other.mFormatChangedIds.end() );
	}
};

struct DeviceManagerWasapi::PendingDispatch {
	bool			mHasPending = false;
	uint64_t		mScanEpoch = 0;
	ScanResult		mScan;
	PendingBatch	mBatch;
};

struct DeviceManagerWasapi::DispatcherState {
	// Lock hierarchy:
	//   1. mDispatchMutex (briefly acquired to enter/exit dispatch or pop mPendingDispatch; NEVER held during signal emission)
	//   2. DeviceManagerWasapi::Impl::mMutex (device table & immutable snapshots; NEVER held during COM calls or signal emission)
	//   3. mMutex (leaf: mPending / mShuttingDown / mCv)
	//   4. mAppMutex (leaf: mApp / mAppCleanedUp / mAppDispatchInFlight)
	mutex					mDispatchMutex;
	condition_variable		mDispatchCv;
	DeviceManagerWasapi*	mOwner = nullptr;
	bool					mDispatching = false;
	thread::id				mDispatchThreadId;
	PendingDispatch			mPendingDispatch;
	atomic<bool>			mHasPendingHeadlessScan{ false };

	mutex					mMutex;
	condition_variable		mCv;
	atomic<bool>			mShuttingDown{ false };
	atomic<bool>			mHasSeenNotification{ false };
	PendingBatch			mPending;
	chrono::steady_clock::time_point mFirstEventTime;
	chrono::steady_clock::time_point mLastEventTime;
	chrono::milliseconds	mDebounceQuiet = kDefaultDebounceQuietWindow;
	chrono::milliseconds	mDebounceMax = kDefaultDebounceMaxWindow;

	mutex					mAppMutex;
	bool					mAppHadInstance = false;
	bool					mAppCleanedUp = false;
	bool					mAppDispatchInFlight = false;
	weak_ptr<asio::io_context> mAppIo;

	template<typename Fn>
	void enqueue( Fn &&updateFn )
	{
		{
			lock_guard<mutex> lock( mMutex );
			if( mShuttingDown.load( memory_order_acquire ) )
				return;

			const bool wasEmpty = mPending.empty();
			updateFn( mPending );
			if( mPending.empty() )
				return;

			mHasSeenNotification.store( true, memory_order_release );
			const auto now = chrono::steady_clock::now();
			if( wasEmpty )
				mFirstEventTime = now;
			mLastEventTime = now;
		}
		mCv.notify_one();
	}
};

// Heap-allocated COM callback object with real atomic reference counting so MMDeviceEnumerator
// can safely hold references across UnregisterEndpointNotificationCallback() without UAF.
class DeviceManagerWasapi::NotificationClient final : public ::IMMNotificationClient {
  public:
	explicit NotificationClient( const shared_ptr<DispatcherState> &state )
		: mState( state )
	{}

	// IUnknown
	STDMETHOD_( ULONG, AddRef )() override
	{
		return static_cast<ULONG>( mRefCount.fetch_add( 1, memory_order_relaxed ) + 1 );
	}

	STDMETHOD_( ULONG, Release )() override
	{
		ULONG refs = static_cast<ULONG>( mRefCount.fetch_sub( 1, memory_order_acq_rel ) - 1 );
		if( refs == 0 )
			delete this;
		return refs;
	}

	STDMETHOD( QueryInterface )( REFIID iid, void **object ) override
	{
		if( ! object )
			return E_POINTER;

		if( iid == IID_IUnknown || iid == __uuidof( ::IMMNotificationClient ) ) {
			*object = static_cast<::IMMNotificationClient *>( this );
			AddRef();
			return S_OK;
		}

		*object = nullptr;
		return E_NOINTERFACE;
	}

	// IMMNotificationClient -- all callbacks MUST remain non-blocking, noexcept across COM ABI, and leaf-lock only.
	STDMETHOD( OnDeviceStateChanged )( LPCWSTR /*deviceId*/, DWORD /*newState*/ ) override
	{
		try {
			if( auto state = mState.lock() ) {
				state->enqueue( []( PendingBatch &pending ) {
					pending.mDevicesDirty = true;
				} );
			}
		}
		catch( ... ) {
		}
		return S_OK;
	}

	STDMETHOD( OnDefaultDeviceChanged )( EDataFlow flow, ERole role, LPCWSTR /*newDefaultDeviceId*/ ) override
	{
		if( role != eConsole )
			return S_OK;

		try {
			if( auto state = mState.lock() ) {
				state->enqueue( [flow]( PendingBatch &pending ) {
					if( flow == eRender )
						pending.mDefaultOutputChanged = true;
					else if( flow == eCapture )
						pending.mDefaultInputChanged = true;
				} );
			}
		}
		catch( ... ) {
		}
		return S_OK;
	}

	STDMETHOD( OnDeviceAdded )( LPCWSTR /*deviceId*/ ) override
	{
		try {
			if( auto state = mState.lock() ) {
				state->enqueue( []( PendingBatch &pending ) {
					pending.mDevicesDirty = true;
				} );
			}
		}
		catch( ... ) {
		}
		return S_OK;
	}

	STDMETHOD( OnDeviceRemoved )( LPCWSTR /*deviceId*/ ) override
	{
		try {
			if( auto state = mState.lock() ) {
				state->enqueue( []( PendingBatch &pending ) {
					pending.mDevicesDirty = true;
				} );
			}
		}
		catch( ... ) {
		}
		return S_OK;
	}

	STDMETHOD( OnPropertyValueChanged )( LPCWSTR deviceId, const PROPERTYKEY key ) override
	{
		if( ! isPropertyKeyEqual( key, PKEY_AudioEngine_DeviceFormat ) )
			return S_OK;

		try {
			wstring endpointId = deviceId ? wstring( deviceId ) : wstring();
			if( auto state = mState.lock() ) {
				state->enqueue( [endpointId = move( endpointId )]( PendingBatch &pending ) {
					if( ! endpointId.empty() )
						pending.mFormatChangedIds.insert( endpointId );
					else
						pending.mDevicesDirty = true;
				} );
			}
		}
		catch( ... ) {
		}
		return S_OK;
	}

  private:
	~NotificationClient() = default;

	atomic<ULONG>				mRefCount{ 1 };
	weak_ptr<DispatcherState>	mState;
};

struct DeviceManagerWasapi::Impl {
	struct DeviceEntry {
		DeviceRef	mDevice;
		DeviceInfo	mInfo;
	};

	mutable mutex					mMutex;
	map<string, DeviceEntry>		mDeviceTable;
	// Deque of immutable active-device snapshots: push_back() never invalidates references to earlier elements,
	// so every const vector<DeviceRef>& returned by getDevices() remains valid and race-free for this manager's lifetime.
	deque<vector<DeviceRef>>		mSnapshots;
	bool							mDevicesPopulated = false;
	atomic<uint64_t>				mNextScanEpoch{ 0 };
	uint64_t						mLastCommittedTopologyEpoch = 0;
	uint64_t						mLastCommittedFormatEpoch = 0;
	string							mCurrentDefaultOutputKey;
	string							mCurrentDefaultInputKey;
	string							mLastScannedDefaultOutputKey;
	string							mLastScannedDefaultInputKey;

	bool							mNotificationsInitialized = false;
	set<string>						mLastNotifiedActiveKeySet;
	string							mLastNotifiedDefaultOutputKey;
	string							mLastNotifiedDefaultInputKey;
	map<string, HardwareFormat>		mLastNotifiedFormats;

	ScanFunc						mScanOverride;
	bool							mRegisterComCallback = true;

	shared_ptr<DispatcherState>		mDispatcherState;
	signals::Connection				mAppCleanupConn;
	thread							mCoalescerThread;

	// Startup handshake between constructor and coalescer thread (which owns COM callback registration/unregistration on one MTA thread).
	mutex							mStartupMutex;
	condition_variable				mStartupCv;
	bool							mWorkerReady = false;

	Impl( DeviceManagerWasapi *owner, ScanFunc scanOverride, bool registerComCallback,
		chrono::milliseconds debounceQuiet, chrono::milliseconds debounceMax )
		: mScanOverride( move( scanOverride ) )
		, mRegisterComCallback( registerComCallback )
		, mDispatcherState( make_shared<DispatcherState>() )
	{
		mSnapshots.emplace_back();
		mDispatcherState->mOwner = owner;
		mDispatcherState->mDebounceQuiet = debounceQuiet;
		mDispatcherState->mDebounceMax = debounceMax;
	}

	static bool syncAppStateLocked( const shared_ptr<DispatcherState> &state )
	{
		if( state->mShuttingDown.load( memory_order_acquire ) || state->mAppCleanedUp )
			return false;
		bool appExisted = false;
		bool appShuttingDown = false;
		auto io = app::AppBase::getActiveIoContext( &appExisted, &appShuttingDown );
		if( appShuttingDown ) {
			state->mAppHadInstance = true;
			state->mAppCleanedUp = true;
			state->mAppIo.reset();
			return false;
		}
		if( appExisted ) {
			state->mAppHadInstance = true;
			state->mAppIo = io;
			auto lockedIo = state->mAppIo.lock();
			if( ! lockedIo || lockedIo->stopped() ) {
				state->mAppCleanedUp = true;
				state->mAppIo.reset();
				return false;
			}
			return true;
		}
		return false;
	}

	static void scheduleAppDispatchLocked( const shared_ptr<DispatcherState> &state )
	{
		if( state->mShuttingDown.load( memory_order_acquire ) || state->mAppCleanedUp || state->mAppDispatchInFlight )
			return;

		syncAppStateLocked( state );
		if( ! state->mAppHadInstance || state->mAppCleanedUp )
			return;

		auto io = state->mAppIo.lock();
		if( ! io || io->stopped() ) {
			state->mAppCleanedUp = true;
			state->mAppIo.reset();
			return;
		}

		state->mAppDispatchInFlight = true;
		weak_ptr<DispatcherState> weakState = state;
		try {
			asio::post( *io, [weakState]() {
				auto lockedState = weakState.lock();
				if( ! lockedState )
					return;
				DeviceManagerWasapi::flushPendingDispatch( lockedState, /*fromAppDispatch=*/true );
			} );
		}
		catch( ... ) {
			state->mAppDispatchInFlight = false;
		}
	}

	static void scheduleAppDispatchIfNeeded( const shared_ptr<DispatcherState> &state )
	{
		lock_guard<mutex> appLock( state->mAppMutex );
		scheduleAppDispatchLocked( state );
	}

	void runCoalescerLoop()
	{
		ScopedComInit comInit( COINIT_MULTITHREADED );
		auto state = mDispatcherState;

		ci::msw::ManagedComPtr<::IMMDeviceEnumerator> enumeratorPtr;
		NotificationClient *notificationClient = nullptr;
		bool callbackRegistered = false;

		if( mRegisterComCallback ) {
			::IMMDeviceEnumerator *enumerator = nullptr;
			HRESULT hr = ::CoCreateInstance( __uuidof( ::MMDeviceEnumerator ), NULL, CLSCTX_ALL, __uuidof( ::IMMDeviceEnumerator ), (void **)&enumerator );
			if( FAILED( hr ) || ! enumerator ) {
				CI_LOG_E( "Failed to create IMMDeviceEnumerator: " << hresultToString( hr ) );
			}
			else {
				enumeratorPtr = ci::msw::makeComUnique( enumerator );
				notificationClient = new NotificationClient( state );
				hr = enumeratorPtr->RegisterEndpointNotificationCallback( notificationClient );
				if( FAILED( hr ) ) {
					CI_LOG_W( "Failed to register endpoint notification callback: " << hresultToString( hr ) );
					notificationClient->Release();
					notificationClient = nullptr;
				}
				else {
					callbackRegistered = true;
				}
			}
		}

		{
			lock_guard<mutex> lock( mStartupMutex );
			mWorkerReady = true;
		}
		mStartupCv.notify_all();

		for( ;; ) {
			PendingBatch batch;
			{
				unique_lock<mutex> lock( state->mMutex );
				state->mCv.wait( lock, [&] {
					return state->mShuttingDown.load( memory_order_acquire ) || ! state->mPending.empty();
				} );

				if( state->mShuttingDown.load( memory_order_acquire ) )
					break;

				for( ;; ) {
					const auto quietDeadline = state->mLastEventTime + state->mDebounceQuiet;
					const auto maxDeadline = state->mFirstEventTime + state->mDebounceMax;
					const auto deadline = ( quietDeadline < maxDeadline ) ? quietDeadline : maxDeadline;

					if( chrono::steady_clock::now() >= deadline )
						break;

					state->mCv.wait_until( lock, deadline );
					if( state->mShuttingDown.load( memory_order_acquire ) )
						break;
				}

				if( state->mShuttingDown.load( memory_order_acquire ) )
					break;

				batch = move( state->mPending );
				state->mPending = PendingBatch();
			}

			if( batch.empty() )
				continue;

			// Run the COM scan off the main thread so device churn never hitches the app loop.
			ScanResult scan;
			uint64_t scanEpoch = 0;
			try {
				DeviceManagerWasapi *owner = nullptr;
				{
					lock_guard<mutex> dispatchLock( state->mDispatchMutex );
					if( ! state->mOwner || state->mShuttingDown.load( memory_order_acquire ) )
						break;
					owner = state->mOwner;
				}
				// Safe: destructor joins this thread before clearing mOwner or destroying mImpl.
				scanEpoch = owner->mImpl->mNextScanEpoch.fetch_add( 1, memory_order_acq_rel ) + 1;
				scan = owner->runScan();
			}
			catch( const exception &exc ) {
				CI_LOG_E( "Exception while scanning WASAPI devices: " << exc.what() );
				scan.mSucceeded = false;
			}
			catch( ... ) {
				CI_LOG_E( "Unknown exception while scanning WASAPI devices." );
				scan.mSucceeded = false;
			}

			if( state->mShuttingDown.load( memory_order_acquire ) )
				break;

			if( ! scan.mSucceeded ) {
				if( batch.mRetryCount < kMaxFailedScanRetries ) {
					batch.mRetryCount++;
					state->enqueue( [&batch]( PendingBatch &pending ) {
						pending.mergeFrom( batch );
						pending.mRetryCount = max( pending.mRetryCount, batch.mRetryCount );
					} );
				}
				continue;
			}

			// Publish into PendingDispatch FIRST, then inspect mAppMutex so concurrent tryAttachToApp() cannot miss a wakeup.
			{
				lock_guard<mutex> dispatchLock( state->mDispatchMutex );
				if( state->mShuttingDown.load( memory_order_acquire ) )
					break;

				if( state->mPendingDispatch.mHasPending ) {
					state->mPendingDispatch.mBatch.mergeFrom( batch );
				}
				else {
					state->mPendingDispatch.mBatch = move( batch );
					state->mPendingDispatch.mHasPending = true;
				}
				if( scanEpoch >= state->mPendingDispatch.mScanEpoch ) {
					state->mPendingDispatch.mScanEpoch = scanEpoch;
					state->mPendingDispatch.mScan = move( scan );
				}
				state->mHasPendingHeadlessScan.store( true, memory_order_release );
			}

			bool dropForAppShutdown = false;
			{
				lock_guard<mutex> appLock( state->mAppMutex );
				const bool activeApp = syncAppStateLocked( state );
				if( state->mAppHadInstance ) {
					if( activeApp ) {
						state->mHasPendingHeadlessScan.store( false, memory_order_release );
						scheduleAppDispatchLocked( state );
					}
					else {
						dropForAppShutdown = true;
					}
				}
			}

			if( dropForAppShutdown ) {
				lock_guard<mutex> dispatchLock( state->mDispatchMutex );
				state->mPendingDispatch = PendingDispatch();
				state->mHasPendingHeadlessScan.store( false, memory_order_release );
			}
		}

		// Always unregister and release COM objects on the same MTA thread that created them.
		if( callbackRegistered && enumeratorPtr && notificationClient ) {
			HRESULT hr = enumeratorPtr->UnregisterEndpointNotificationCallback( notificationClient );
			if( FAILED( hr ) )
				CI_LOG_W( "UnregisterEndpointNotificationCallback failed: " << hresultToString( hr ) );
		}
		if( notificationClient ) {
			notificationClient->Release();
			notificationClient = nullptr;
		}
		enumeratorPtr.reset();
	}
};

// ----------------------------------------------------------------------------------------------------
// DeviceManagerWasapi Public
// ----------------------------------------------------------------------------------------------------

DeviceManagerWasapi::DeviceManagerWasapi()
	: DeviceManagerWasapi( ScanFunc(), /*registerComCallback=*/true, kDefaultDebounceQuietWindow, kDefaultDebounceMaxWindow )
{
}

DeviceManagerWasapi::DeviceManagerWasapi( ScanFunc scanOverride, bool registerComCallback,
	chrono::milliseconds debounceQuiet, chrono::milliseconds debounceMax )
	: mImpl( new Impl( this, move( scanOverride ), registerComCallback, debounceQuiet, debounceMax ) )
{
	tryAttachToApp();

	mImpl->mCoalescerThread = thread( &Impl::runCoalescerLoop, mImpl.get() );

	unique_lock<mutex> lock( mImpl->mStartupMutex );
	mImpl->mStartupCv.wait( lock, [&] { return mImpl->mWorkerReady; } );
}

DeviceManagerWasapi::~DeviceManagerWasapi()
{
	if( ! mImpl )
		return;

	if( app::AppBase::isMainThread() )
		mImpl->mAppCleanupConn.disconnect();

	auto state = mImpl->mDispatcherState;
	if( state ) {
		{
			lock_guard<mutex> appLock( state->mAppMutex );
			state->mAppIo.reset();
			state->mAppCleanedUp = true;
		}
		{
			lock_guard<mutex> lock( state->mMutex );
			state->mShuttingDown.store( true, memory_order_release );
		}
		state->mCv.notify_all();
	}

	// Join worker thread first (never runs user signals, so cannot be this thread; cleanly unregisters COM on its own MTA thread).
	if( mImpl->mCoalescerThread.joinable() )
		mImpl->mCoalescerThread.join();

	if( state ) {
		unique_lock<mutex> dispatchLock( state->mDispatchMutex );
		state->mOwner = nullptr;
		state->mPendingDispatch = PendingDispatch();
		state->mHasPendingHeadlessScan.store( false, memory_order_release );
		// If another thread is mid-flushPendingDispatch(), wait for it to finish before destroying mImpl.
		// If *this* thread is inside a signal slot that replaced/destroyed the manager, do not deadlock on self.
		if( state->mDispatching && state->mDispatchThreadId != this_thread::get_id() ) {
			state->mDispatchCv.wait( dispatchLock, [&] { return ! state->mDispatching; } );
		}
	}
}

void DeviceManagerWasapi::notifyStreamInvalidated()
{
	if( ! mImpl || ! mImpl->mDispatcherState )
		return;
	mImpl->mDispatcherState->enqueue( []( PendingBatch &pending ) {
		pending.mDevicesDirty = true;
		pending.mForceDevicesChanged = true;
	} );
}

void DeviceManagerWasapi::pollNotifications()
{
	tryAttachToApp();
	auto state = mImpl->mDispatcherState;
	{
		lock_guard<mutex> appLock( state->mAppMutex );
		Impl::syncAppStateLocked( state );
		if( state->mAppHadInstance ) {
			auto io = state->mAppIo.lock();
			if( state->mAppCleanedUp || ! io || io->stopped() || ! app::AppBase::isMainThread() )
				return;
		}
	}
	flushPendingDispatch( state, /*fromAppDispatch=*/false );
}

void DeviceManagerWasapi::onSignalAccessed()
{
	tryAttachToApp();
}

::IMMNotificationClient* DeviceManagerWasapi::createNotificationClient( const shared_ptr<DispatcherState> &state )
{
	return new NotificationClient( state );
}

::IMMNotificationClient* DeviceManagerWasapi::createTestNotificationClient() const
{
	return createNotificationClient( mImpl->mDispatcherState );
}

bool DeviceManagerWasapi::hasPendingDispatch() const
{
	auto state = mImpl->mDispatcherState;
	lock_guard<mutex> lock( state->mDispatchMutex );
	return state->mPendingDispatch.mHasPending;
}

uint64_t DeviceManagerWasapi::pendingDispatchEpoch() const
{
	auto state = mImpl->mDispatcherState;
	lock_guard<mutex> lock( state->mDispatchMutex );
	return state->mPendingDispatch.mHasPending ? state->mPendingDispatch.mScanEpoch : 0;
}

DeviceRef DeviceManagerWasapi::getDefaultOutput()
{
	tryAttachToApp();
	commitPendingHeadlessScanIfReady();

	if( mImpl->mScanOverride ) {
		ensureDevicesPopulated();
		lock_guard<mutex> lock( mImpl->mMutex );
		auto it = mImpl->mDeviceTable.find( mImpl->mCurrentDefaultOutputKey );
		if( it != mImpl->mDeviceTable.end() && it->second.mInfo.mActive )
			return it->second.mDevice;
		return nullptr;
	}

	ScopedComInit comInit( COINIT_MULTITHREADED );

	::IMMDeviceEnumerator *enumerator = nullptr;
	HRESULT hr = ::CoCreateInstance( __uuidof( ::MMDeviceEnumerator ), NULL, CLSCTX_ALL, __uuidof( ::IMMDeviceEnumerator ), (void **)&enumerator );
	if( FAILED( hr ) || ! enumerator )
		return nullptr;
	auto enumeratorPtr = ci::msw::makeComUnique( enumerator );

	string key = queryDefaultEndpointKey( enumerator, eRender );
	if( key.empty() ) {
		ensureDevicesPopulated();
		return nullptr;
	}

	{
		lock_guard<mutex> lock( mImpl->mMutex );
		if( mImpl->mDevicesPopulated ) {
			auto it = mImpl->mDeviceTable.find( key );
			if( it != mImpl->mDeviceTable.end() && it->second.mInfo.mActive )
				return it->second.mDevice;
			// Avoid repeatedly rescanning every endpoint if we already scanned this exact default key and it could not be activated.
			if( key == mImpl->mLastScannedDefaultOutputKey )
				return nullptr;
		}
	}

	refreshDevices();

	lock_guard<mutex> lock( mImpl->mMutex );
	auto it = mImpl->mDeviceTable.find( key );
	if( it != mImpl->mDeviceTable.end() && it->second.mInfo.mActive )
		return it->second.mDevice;

	return nullptr;
}

DeviceRef DeviceManagerWasapi::getDefaultInput()
{
	tryAttachToApp();
	commitPendingHeadlessScanIfReady();

	if( mImpl->mScanOverride ) {
		ensureDevicesPopulated();
		lock_guard<mutex> lock( mImpl->mMutex );
		auto it = mImpl->mDeviceTable.find( mImpl->mCurrentDefaultInputKey );
		if( it != mImpl->mDeviceTable.end() && it->second.mInfo.mActive )
			return it->second.mDevice;
		return nullptr;
	}

	ScopedComInit comInit( COINIT_MULTITHREADED );

	::IMMDeviceEnumerator *enumerator = nullptr;
	HRESULT hr = ::CoCreateInstance( __uuidof( ::MMDeviceEnumerator ), NULL, CLSCTX_ALL, __uuidof( ::IMMDeviceEnumerator ), (void **)&enumerator );
	if( FAILED( hr ) || ! enumerator )
		return nullptr;
	auto enumeratorPtr = ci::msw::makeComUnique( enumerator );

	string key = queryDefaultEndpointKey( enumerator, eCapture );
	if( key.empty() ) {
		ensureDevicesPopulated();
		return nullptr;
	}

	{
		lock_guard<mutex> lock( mImpl->mMutex );
		if( mImpl->mDevicesPopulated ) {
			auto it = mImpl->mDeviceTable.find( key );
			if( it != mImpl->mDeviceTable.end() && it->second.mInfo.mActive )
				return it->second.mDevice;
			if( key == mImpl->mLastScannedDefaultInputKey )
				return nullptr;
		}
	}

	refreshDevices();

	lock_guard<mutex> lock( mImpl->mMutex );
	auto it = mImpl->mDeviceTable.find( key );
	if( it != mImpl->mDeviceTable.end() && it->second.mInfo.mActive )
		return it->second.mDevice;

	return nullptr;
}

const std::vector<DeviceRef>& DeviceManagerWasapi::getDevices()
{
	tryAttachToApp();
	commitPendingHeadlessScanIfReady();
	ensureDevicesPopulated();

	lock_guard<mutex> lock( mImpl->mMutex );
	return mImpl->mSnapshots.back();
}

DeviceRef DeviceManagerWasapi::findDeviceByName( const string &name, bool supportsOutput, bool supportsInput )
{
	tryAttachToApp();
	commitPendingHeadlessScanIfReady();
	ensureDevicesPopulated();

	lock_guard<mutex> lock( mImpl->mMutex );
	const auto &active = mImpl->mSnapshots.back();
	for( const auto &dev : active ) {
		auto it = mImpl->mDeviceTable.find( dev->getKey() );
		if( it == mImpl->mDeviceTable.end() )
			continue;

		const DeviceInfo &info = it->second.mInfo;
		if( info.mName != name && dev->getName() != name )
			continue;
		if( supportsOutput && ( info.mUsage != DeviceInfo::Usage::OUTPUT || info.mNumChannels == 0 ) )
			continue;
		if( supportsInput && ( info.mUsage != DeviceInfo::Usage::INPUT || info.mNumChannels == 0 ) )
			continue;

		return dev;
	}

	return DeviceRef();
}

DeviceRef DeviceManagerWasapi::findDeviceByKey( const string &key )
{
	tryAttachToApp();
	commitPendingHeadlessScanIfReady();
	ensureDevicesPopulated();

	lock_guard<mutex> lock( mImpl->mMutex );
	auto it = mImpl->mDeviceTable.find( key );
	if( it != mImpl->mDeviceTable.end() && it->second.mInfo.mActive )
		return it->second.mDevice;

	return DeviceRef();
}

string DeviceManagerWasapi::getName( const DeviceRef &device )
{
	DeviceInfo info;
	if( ! copyDeviceInfo( device, &info ) )
		return string();

	return info.mName;
}

size_t DeviceManagerWasapi::getNumInputChannels( const DeviceRef &device )
{
	DeviceInfo info;
	if( ! copyDeviceInfo( device, &info ) || info.mUsage != DeviceInfo::Usage::INPUT )
		return 0;

	return info.mNumChannels;
}

size_t DeviceManagerWasapi::getNumOutputChannels( const DeviceRef &device )
{
	DeviceInfo info;
	if( ! copyDeviceInfo( device, &info ) || info.mUsage != DeviceInfo::Usage::OUTPUT )
		return 0;

	return info.mNumChannels;
}

size_t DeviceManagerWasapi::getSampleRate( const DeviceRef &device )
{
	DeviceInfo info;
	if( ! copyDeviceInfo( device, &info ) )
		return 0;

	return info.mSampleRate;
}

size_t DeviceManagerWasapi::getFramesPerBlock( const DeviceRef &device )
{
	DeviceInfo info;
	if( ! copyDeviceInfo( device, &info ) )
		return 0;

	return info.mFramesPerBlock;
}

// TODO: it is really only possible to change the devices samplerate in exclusive mode
// - but this is a kludge to allow context's other samplerates / block sizes until Context handles it.
void DeviceManagerWasapi::setSampleRate( const DeviceRef &device, size_t sampleRate )
{
	if( ! device )
		return;

	ensureDevicesPopulated();

	lock_guard<mutex> lock( mImpl->mMutex );
	auto it = mImpl->mDeviceTable.find( device->getKey() );
	if( it == mImpl->mDeviceTable.end() || it->second.mDevice != device ) {
		CI_LOG_W( "setSampleRate() called for unknown or foreign device key: " << device->getKey() );
		return;
	}

	it->second.mInfo.mSampleRate = sampleRate;
	it->second.mInfo.mHasUserSampleRate = true;
}

void DeviceManagerWasapi::setFramesPerBlock( const DeviceRef &device, size_t framesPerBlock )
{
	if( ! device )
		return;

	ensureDevicesPopulated();

	lock_guard<mutex> lock( mImpl->mMutex );
	auto it = mImpl->mDeviceTable.find( device->getKey() );
	if( it == mImpl->mDeviceTable.end() || it->second.mDevice != device ) {
		CI_LOG_W( "setFramesPerBlock() called for unknown or foreign device key: " << device->getKey() );
		return;
	}

	it->second.mInfo.mFramesPerBlock = framesPerBlock;
	it->second.mInfo.mHasUserFramesPerBlock = true;
}

shared_ptr<::IMMDevice> DeviceManagerWasapi::getIMMDevice( const DeviceRef &device )
{
	if( ! device )
		return nullptr;

	DeviceInfo info;
	if( ! copyDeviceInfo( device, &info ) || info.mEndpointId.empty() )
		return nullptr;

	::IMMDeviceEnumerator *enumerator = nullptr;
	HRESULT hr = ::CoCreateInstance( __uuidof( ::MMDeviceEnumerator ), NULL, CLSCTX_ALL, __uuidof( ::IMMDeviceEnumerator ), (void **)&enumerator );
	if( hr == CO_E_NOTINITIALIZED ) {
		// Caller thread never initialized COM; use thread-local RAII so COM remains valid for the returned IMMDevice and balances on thread exit.
		thread_local ScopedComInit tlComInit( COINIT_MULTITHREADED );
		(void)tlComInit;
		hr = ::CoCreateInstance( __uuidof( ::MMDeviceEnumerator ), NULL, CLSCTX_ALL, __uuidof( ::IMMDeviceEnumerator ), (void **)&enumerator );
	}
	if( FAILED( hr ) || ! enumerator )
		return nullptr;
	auto enumeratorPtr = ci::msw::makeComUnique( enumerator );

	::IMMDevice *deviceImm = nullptr;
	hr = enumerator->GetDevice( info.mEndpointId.c_str(), &deviceImm );
	if( FAILED( hr ) || ! deviceImm )
		return nullptr;
	auto devicePtr = ci::msw::makeComShared( deviceImm );

	DWORD state = 0;
	hr = deviceImm->GetState( &state );
	if( FAILED( hr ) || state != DEVICE_STATE_ACTIVE )
		return nullptr;

	return devicePtr;
}

bool DeviceManagerWasapi::isDeviceActive( const DeviceRef &device )
{
	commitPendingHeadlessScanIfReady();
	DeviceInfo info;
	if( ! copyDeviceInfo( device, &info ) )
		return false;

	return info.mActive;
}

// ----------------------------------------------------------------------------------------------------
// DeviceManagerWasapi Private
// ----------------------------------------------------------------------------------------------------

void DeviceManagerWasapi::tryAttachToApp()
{
	if( ! app::AppBase::isMainThread() )
		return;

	app::AppBase *app = app::AppBase::get();
	if( ! app )
		return;

	auto state = mImpl->mDispatcherState;
	bool shouldConnect = false;
	bool shouldScheduleExisting = false;
	{
		lock_guard<mutex> appLock( state->mAppMutex );
		if( state->mAppHadInstance )
			return;

		state->mAppHadInstance = true;
		if( ! app->getQuitRequested() ) {
			state->mAppIo = app->getWeakIoContext();
			shouldConnect = true;
		}
		else {
			state->mAppCleanedUp = true;
		}
	}

	if( shouldConnect ) {
		// Highest priority so WASAPI clears its io_context weak_ptr early even if a user cleanup slot throws.
		mImpl->mAppCleanupConn = app->getSignalCleanup().connect( numeric_limits<int>::max(), [state]() {
			lock_guard<mutex> appLock( state->mAppMutex );
			state->mAppIo.reset();
			state->mAppCleanedUp = true;
		} );

		{
			lock_guard<mutex> dispatchLock( state->mDispatchMutex );
			shouldScheduleExisting = state->mPendingDispatch.mHasPending;
		}
		if( shouldScheduleExisting )
			Impl::scheduleAppDispatchIfNeeded( state );
	}
}

void DeviceManagerWasapi::ensureDevicesPopulated()
{
	{
		lock_guard<mutex> lock( mImpl->mMutex );
		if( mImpl->mDevicesPopulated )
			return;
	}
	refreshDevices();
}

void DeviceManagerWasapi::commitPendingHeadlessScanIfReady()
{
	auto state = mImpl->mDispatcherState;
	if( ! state->mHasPendingHeadlessScan.load( memory_order_acquire ) )
		return;

	uint64_t scanEpoch = 0;
	ScanResult scanCopy;
	bool hasScan = false;
	{
		lock_guard<mutex> dispatchLock( state->mDispatchMutex );
		if( state->mHasPendingHeadlessScan.load( memory_order_acquire ) && state->mPendingDispatch.mHasPending && state->mPendingDispatch.mScan.mSucceeded ) {
			scanEpoch = state->mPendingDispatch.mScanEpoch;
			scanCopy = state->mPendingDispatch.mScan;
			hasScan = true;
			state->mHasPendingHeadlessScan.store( false, memory_order_release );
		}
	}

	if( hasScan ) {
		lock_guard<mutex> lock( mImpl->mMutex );
		// Topology-only commit: leave existing active device formats intact until pollNotifications() emits paramsWillChange -> commit -> paramsDidChange.
		mergeScanLocked( scanEpoch, scanCopy, /*updateExistingFormats=*/false );
	}
}

bool DeviceManagerWasapi::copyDeviceInfo( const DeviceRef &device, DeviceInfo *outInfo )
{
	if( ! device || ! outInfo )
		return false;

	{
		lock_guard<mutex> lock( mImpl->mMutex );
		auto it = mImpl->mDeviceTable.find( device->getKey() );
		if( it != mImpl->mDeviceTable.end() ) {
			if( it->second.mDevice != device )
				return false;
			*outInfo = it->second.mInfo;
			return true;
		}
		if( mImpl->mDevicesPopulated )
			return false;
	}

	refreshDevices();

	lock_guard<mutex> lock( mImpl->mMutex );
	auto it = mImpl->mDeviceTable.find( device->getKey() );
	if( it == mImpl->mDeviceTable.end() || it->second.mDevice != device )
		return false;

	*outInfo = it->second.mInfo;
	return true;
}

DeviceManagerWasapi::HardwareFormat DeviceManagerWasapi::makeHardwareFormat( const DeviceInfo &info )
{
	return HardwareFormat{
		info.mNumChannels,
		info.mHardwareSampleRate,
		info.mHardwareFramesPerBlock,
		info.mHardwareBitsPerSample,
		info.mHardwareValidBitsPerSample,
		info.mHardwareChannelMask
	};
}

DeviceManagerWasapi::ScanResult DeviceManagerWasapi::runScan() const
{
	if( mImpl->mScanOverride )
		return mImpl->mScanOverride();

	return scanSystemDevices();
}

DeviceManagerWasapi::ScanResult DeviceManagerWasapi::scanSystemDevices() const
{
	ScanResult result;
	ScopedComInit comInit( COINIT_MULTITHREADED );

	::IMMDeviceEnumerator *enumerator = nullptr;
	HRESULT hr = ::CoCreateInstance( __uuidof( ::MMDeviceEnumerator ), NULL, CLSCTX_ALL, __uuidof( ::IMMDeviceEnumerator ), (void **)&enumerator );
	if( FAILED( hr ) || ! enumerator ) {
		CI_LOG_E( "Failed to create IMMDeviceEnumerator in scanSystemDevices: " << hresultToString( hr ) );
		return result;
	}
	auto enumeratorPtr = ci::msw::makeComUnique( enumerator );

	auto scanFlow = [&]( DeviceInfo::Usage usage ) -> bool {
		::EDataFlow dataFlow = ( usage == DeviceInfo::Usage::INPUT ? eCapture : eRender );
		::IMMDeviceCollection *devices = nullptr;
		HRESULT flowHr = enumerator->EnumAudioEndpoints( dataFlow, DEVICE_STATE_ACTIVE, &devices );
		if( FAILED( flowHr ) || ! devices ) {
			CI_LOG_E( "EnumAudioEndpoints failed: " << hresultToString( flowHr ) );
			return false;
		}
		auto devicesPtr = ci::msw::makeComUnique( devices );

		UINT numDevices = 0;
		flowHr = devices->GetCount( &numDevices );
		if( FAILED( flowHr ) )
			return false;

		for( UINT i = 0; i < numDevices; i++ ) {
			DeviceInfo devInfo;
			devInfo.mUsage = usage;
			devInfo.mActive = true;

			::IMMDevice *deviceImm = nullptr;
			flowHr = devices->Item( i, &deviceImm );
			if( FAILED( flowHr ) || ! deviceImm )
				continue;
			auto devicePtr = ci::msw::makeComUnique( deviceImm );

			::IPropertyStore *properties = nullptr;
			flowHr = deviceImm->OpenPropertyStore( STGM_READ, &properties );
			if( FAILED( flowHr ) || ! properties )
				continue;
			auto propertiesPtr = ci::msw::makeComUnique( properties );

			ScopedPropVariant nameVar;
			flowHr = properties->GetValue( PKEY_Device_FriendlyName, &nameVar.value );
			if( FAILED( flowHr ) || nameVar.value.vt != VT_LPWSTR || ! nameVar.value.pwszVal )
				continue;
			devInfo.mName = ci::msw::toUtf8String( nameVar.value.pwszVal );

			::LPWSTR endpointIdRaw = nullptr;
			flowHr = deviceImm->GetId( &endpointIdRaw );
			if( FAILED( flowHr ) || ! endpointIdRaw )
				continue;
			unique_ptr<WCHAR, decltype( &::CoTaskMemFree )> endpointIdPtr( endpointIdRaw, &::CoTaskMemFree );
			devInfo.mEndpointId = wstring( endpointIdPtr.get() );
			devInfo.mKey = ci::msw::toUtf8String( devInfo.mEndpointId );

			DWORD endpointState = 0;
			flowHr = deviceImm->GetState( &endpointState );
			if( FAILED( flowHr ) )
				continue;
			devInfo.mState = endpointState;

			ScopedPropVariant formatVar;
			flowHr = properties->GetValue( PKEY_AudioEngine_DeviceFormat, &formatVar.value );
			if( SUCCEEDED( flowHr ) && formatVar.value.vt == VT_BLOB && formatVar.value.blob.pBlobData ) {
				const auto *format = reinterpret_cast<const ::WAVEFORMATEX *>( formatVar.value.blob.pBlobData );
				extractWaveFormatDetails( format, formatVar.value.blob.cbSize,
					&devInfo.mNumChannels, &devInfo.mSampleRate,
					&devInfo.mHardwareBitsPerSample, &devInfo.mHardwareValidBitsPerSample, &devInfo.mHardwareChannelMask );
			}

			// Activate IAudioClient to get the default device period (and fallback mix format if needed).
			::IAudioClient *audioClient = nullptr;
			flowHr = deviceImm->Activate( __uuidof( ::IAudioClient ), CLSCTX_ALL, NULL, (void **)&audioClient );
			if( FAILED( flowHr ) || ! audioClient ) {
				CI_LOG_W( "Failed to activate IAudioClient for device '" << devInfo.mName << "': " << hresultToString( flowHr ) );
				continue;
			}
			auto audioClientPtr = ci::msw::makeComUnique( audioClient );

			if( devInfo.mNumChannels == 0 || devInfo.mSampleRate == 0 ) {
				::WAVEFORMATEX *mixFormatRaw = nullptr;
				HRESULT mixHr = audioClient->GetMixFormat( &mixFormatRaw );
				if( SUCCEEDED( mixHr ) && mixFormatRaw ) {
					unique_ptr<::WAVEFORMATEX, decltype( &::CoTaskMemFree )> mixFormat( mixFormatRaw, &::CoTaskMemFree );
					const size_t totalBytes = sizeof( ::WAVEFORMATEX ) + mixFormat->cbSize;
					extractWaveFormatDetails( mixFormat.get(), totalBytes,
						&devInfo.mNumChannels, &devInfo.mSampleRate,
						&devInfo.mHardwareBitsPerSample, &devInfo.mHardwareValidBitsPerSample, &devInfo.mHardwareChannelMask );
				}
			}

			if( devInfo.mNumChannels == 0 || devInfo.mSampleRate == 0 ) {
				CI_LOG_W( "Skipping device '" << devInfo.mName << "' with missing or invalid audio format." );
				continue;
			}

			::REFERENCE_TIME defaultDevicePeriod = 0;
			::REFERENCE_TIME minDevicePeriod = 0;
			flowHr = audioClient->GetDevicePeriod( &defaultDevicePeriod, &minDevicePeriod );
			if( FAILED( flowHr ) || defaultDevicePeriod <= 0 ) {
				CI_LOG_W( "IAudioClient::GetDevicePeriod() failed (" << hresultToString( flowHr ) << ") for "
					<< ( usage == DeviceInfo::Usage::INPUT ? "input" : "output" ) << " Device named: '" << devInfo.mName << "'" );
				devInfo.mFramesPerBlock = 512;
			}
			else {
				size_t frames = hundredNanoSecondsToFrames( defaultDevicePeriod, devInfo.mSampleRate );
				devInfo.mFramesPerBlock = ( frames > 0 ) ? frames : 512;
			}

			devInfo.mHardwareSampleRate = devInfo.mSampleRate;
			devInfo.mHardwareFramesPerBlock = devInfo.mFramesPerBlock;
			result.mScannedDevices.push_back( move( devInfo ) );
		}

		return true;
	};

	const bool inputOk = scanFlow( DeviceInfo::Usage::INPUT );
	const bool outputOk = scanFlow( DeviceInfo::Usage::OUTPUT );
	if( ! inputOk || ! outputOk )
		return result;

	result.mDefaultOutputKey = queryDefaultEndpointKey( enumerator, eRender );
	result.mDefaultInputKey = queryDefaultEndpointKey( enumerator, eCapture );
	result.mSucceeded = true;
	return result;
}

void DeviceManagerWasapi::mergeScanLocked( uint64_t scanEpoch, const ScanResult &scan, bool updateExistingFormats )
{
	const bool applyTopology = ( scanEpoch >= mImpl->mLastCommittedTopologyEpoch );
	const bool applyFormats = ( updateExistingFormats && scanEpoch >= mImpl->mLastCommittedFormatEpoch );
	if( ! applyTopology && ! applyFormats )
		return;

	set<string> previouslyActiveKeys;
	if( applyTopology ) {
		for( auto &kv : mImpl->mDeviceTable ) {
			if( kv.second.mInfo.mActive )
				previouslyActiveKeys.insert( kv.first );
			kv.second.mInfo.mActive = false;
		}
	}

	vector<DeviceRef> newActiveDevices;
	set<string> seenKeys;
	newActiveDevices.reserve( scan.mScannedDevices.size() );

	for( const auto &scanned : scan.mScannedDevices ) {
		if( ! seenKeys.insert( scanned.mKey ).second )
			continue;

		auto it = mImpl->mDeviceTable.find( scanned.mKey );
		if( it == mImpl->mDeviceTable.end() ) {
			if( ! applyTopology )
				continue;
			DeviceRef dev = createDevice( scanned.mKey, scanned.mName );
			auto inserted = mImpl->mDeviceTable.emplace( scanned.mKey, Impl::DeviceEntry{ dev, scanned } );
			newActiveDevices.push_back( inserted.first->second.mDevice );
		}
		else {
			DeviceInfo &existing = it->second.mInfo;
			const bool wasAlreadyActive = applyTopology ? ( previouslyActiveKeys.count( scanned.mKey ) > 0 ) : existing.mActive;

			if( applyTopology ) {
				existing.mName = scanned.mName;
				existing.mUsage = scanned.mUsage;
				existing.mEndpointId = scanned.mEndpointId;
				existing.mState = scanned.mState;
				existing.mActive = true;
				newActiveDevices.push_back( it->second.mDevice );
			}

			// Update format fields immediately for newly reappearing endpoints, or for already-active endpoints when applyFormats is true.
			if( applyFormats || ( applyTopology && ! wasAlreadyActive ) ) {
				const bool hardwareSrChanged = ( existing.mHardwareSampleRate != scanned.mHardwareSampleRate );
				const bool hardwareFpbChanged = ( existing.mHardwareFramesPerBlock != scanned.mHardwareFramesPerBlock );
				const bool hardwareFormatChanged = ( makeHardwareFormat( existing ) != makeHardwareFormat( scanned ) );

				existing.mNumChannels = scanned.mNumChannels;
				existing.mHardwareSampleRate = scanned.mHardwareSampleRate;
				existing.mHardwareFramesPerBlock = scanned.mHardwareFramesPerBlock;
				existing.mHardwareBitsPerSample = scanned.mHardwareBitsPerSample;
				existing.mHardwareValidBitsPerSample = scanned.mHardwareValidBitsPerSample;
				existing.mHardwareChannelMask = scanned.mHardwareChannelMask;

				// Reset user overrides per-field only when that underlying hardware field actually changed.
				if( hardwareSrChanged ) {
					existing.mSampleRate = scanned.mHardwareSampleRate;
					existing.mHasUserSampleRate = false;
				}
				else if( ! existing.mHasUserSampleRate ) {
					existing.mSampleRate = scanned.mHardwareSampleRate;
				}

				if( hardwareFpbChanged ) {
					existing.mFramesPerBlock = scanned.mHardwareFramesPerBlock;
					existing.mHasUserFramesPerBlock = false;
				}
				else if( ! existing.mHasUserFramesPerBlock ) {
					existing.mFramesPerBlock = scanned.mHardwareFramesPerBlock;
				}

				if( hardwareFormatChanged )
					clearCachedValues( it->second.mDevice );
			}
		}
	}

	if( applyTopology ) {
		if( newActiveDevices != mImpl->mSnapshots.back() )
			mImpl->mSnapshots.push_back( move( newActiveDevices ) );

		mImpl->mDevicesPopulated = true;
		mImpl->mLastCommittedTopologyEpoch = scanEpoch;
		mImpl->mLastScannedDefaultOutputKey = scan.mDefaultOutputKey;
		mImpl->mLastScannedDefaultInputKey = scan.mDefaultInputKey;

		mImpl->mCurrentDefaultOutputKey.clear();
		if( ! scan.mDefaultOutputKey.empty() ) {
			auto it = mImpl->mDeviceTable.find( scan.mDefaultOutputKey );
			if( it != mImpl->mDeviceTable.end() && it->second.mInfo.mActive )
				mImpl->mCurrentDefaultOutputKey = scan.mDefaultOutputKey;
		}

		mImpl->mCurrentDefaultInputKey.clear();
		if( ! scan.mDefaultInputKey.empty() ) {
			auto it = mImpl->mDeviceTable.find( scan.mDefaultInputKey );
			if( it != mImpl->mDeviceTable.end() && it->second.mInfo.mActive )
				mImpl->mCurrentDefaultInputKey = scan.mDefaultInputKey;
		}
	}

	if( applyFormats )
		mImpl->mLastCommittedFormatEpoch = scanEpoch;
}

void DeviceManagerWasapi::refreshDevices()
{
	const uint64_t scanEpoch = mImpl->mNextScanEpoch.fetch_add( 1, memory_order_acq_rel ) + 1;
	ScanResult scan = runScan();
	if( ! scan.mSucceeded )
		return;

	lock_guard<mutex> lock( mImpl->mMutex );
	// Never overwrite formats of already-active devices during synchronous polling so running audio graphs
	// cannot observe format/cache changes ahead of paramsWillChange; newly discovered/reappearing devices still get full format.
	mergeScanLocked( scanEpoch, scan, /*updateExistingFormats=*/false );

	// Establish baseline notification snapshot only if no COM notification has already arrived prior to first query.
	if( ! mImpl->mNotificationsInitialized && ! mImpl->mDispatcherState->mHasSeenNotification.load( memory_order_acquire ) ) {
		mImpl->mLastNotifiedActiveKeySet.clear();
		mImpl->mLastNotifiedFormats.clear();
		for( const auto &dev : mImpl->mSnapshots.back() ) {
			const string &key = dev->getKey();
			mImpl->mLastNotifiedActiveKeySet.insert( key );
			auto it = mImpl->mDeviceTable.find( key );
			if( it != mImpl->mDeviceTable.end() )
				mImpl->mLastNotifiedFormats[key] = makeHardwareFormat( it->second.mInfo );
		}
		mImpl->mLastNotifiedDefaultOutputKey = mImpl->mCurrentDefaultOutputKey;
		mImpl->mLastNotifiedDefaultInputKey = mImpl->mCurrentDefaultInputKey;
		mImpl->mNotificationsInitialized = true;
	}
}

void DeviceManagerWasapi::flushPendingDispatch( shared_ptr<DispatcherState> state, bool fromAppDispatch )
{
	if( ! state )
		return;

	DeviceManagerWasapi *owner = nullptr;
	PendingDispatch dispatch;
	{
		lock_guard<mutex> dispatchLock( state->mDispatchMutex );
		{
			lock_guard<mutex> appLock( state->mAppMutex );
			if( fromAppDispatch )
				state->mAppDispatchInFlight = false;
			if( state->mAppHadInstance ) {
				auto io = state->mAppIo.lock();
				if( state->mAppCleanedUp || ! io || io->stopped() ) {
					state->mAppCleanedUp = true;
					state->mAppIo.reset();
					state->mPendingDispatch = PendingDispatch();
					state->mHasPendingHeadlessScan.store( false, memory_order_release );
					return;
				}
			}
		}
		if( ! state->mOwner || state->mShuttingDown.load( memory_order_acquire ) || state->mDispatching )
			return;
		if( ! state->mPendingDispatch.mHasPending )
			return;

		owner = state->mOwner;
		dispatch = move( state->mPendingDispatch );
		state->mPendingDispatch = PendingDispatch();
		state->mHasPendingHeadlessScan.store( false, memory_order_release );
		state->mDispatching = true;
		state->mDispatchThreadId = this_thread::get_id();
	}

	// Guard lives on local shared_ptr<DispatcherState> so it remains valid even if a slot destroys DeviceManagerWasapi.
	struct DispatchGuard {
		shared_ptr<DispatcherState> mState;
		~DispatchGuard()
		{
			bool reschedule = false;
			{
				lock_guard<mutex> lock( mState->mDispatchMutex );
				mState->mDispatching = false;
				mState->mDispatchThreadId = thread::id();
				reschedule = ( mState->mOwner != nullptr
					&& ! mState->mShuttingDown.load( memory_order_acquire )
					&& mState->mPendingDispatch.mHasPending );
			}
			mState->mDispatchCv.notify_all();
			if( reschedule )
				Impl::scheduleAppDispatchIfNeeded( mState );
		}
	} guard{ state };

	if( ! dispatch.mScan.mSucceeded )
		return;

	// Phase 1: Identify active devices whose hardware format is changing BEFORE committing the new format,
	// comparing against BOTH already-exposed active table entries and mLastNotifiedFormats so two scans before
	// one poll or pre-baseline notifications never silently commit a format change without paramsWillChange.
	vector<DeviceRef> formatChanges;
	{
		lock_guard<mutex> lock( owner->mImpl->mMutex );
		if( dispatch.mScanEpoch >= owner->mImpl->mLastCommittedFormatEpoch ) {
			set<string> addedFormatKeys;
			for( const auto &scanned : dispatch.mScan.mScannedDevices ) {
				auto tblIt = owner->mImpl->mDeviceTable.find( scanned.mKey );
				if( tblIt == owner->mImpl->mDeviceTable.end() )
					continue;

				const HardwareFormat scannedFmt = makeHardwareFormat( scanned );
				const bool exposedChanged = ( tblIt->second.mInfo.mActive && makeHardwareFormat( tblIt->second.mInfo ) != scannedFmt );
				auto prevFmtIt = owner->mImpl->mLastNotifiedFormats.find( scanned.mKey );
				const bool notifiedChanged = ( prevFmtIt != owner->mImpl->mLastNotifiedFormats.end() && prevFmtIt->second != scannedFmt );
				if( ( exposedChanged || notifiedChanged ) && addedFormatKeys.insert( scanned.mKey ).second )
					formatChanges.push_back( tblIt->second.mDevice );
			}
			if( ! owner->mImpl->mNotificationsInitialized && ! dispatch.mBatch.mFormatChangedIds.empty() ) {
				for( const auto &endpointId : dispatch.mBatch.mFormatChangedIds ) {
					string key = ci::msw::toUtf8String( endpointId );
					auto tblIt = owner->mImpl->mDeviceTable.find( key );
					if( tblIt != owner->mImpl->mDeviceTable.end() && tblIt->second.mInfo.mActive && addedFormatKeys.insert( key ).second )
						formatChanges.push_back( tblIt->second.mDevice );
				}
			}
		}
	}

	// Phase 2: Emit paramsWillChange with NO locks held while old format is still active.
	for( const auto &dev : formatChanges ) {
		if( state->mShuttingDown.load( memory_order_acquire ) )
			return;

		try {
			owner->emitParamsWillChange( dev );
		}
		catch( const exception &exc ) {
			CI_LOG_E( "Exception in Device paramsWillChange slot: " << exc.what() );
		}
		catch( ... ) {
			CI_LOG_E( "Unknown exception in Device paramsWillChange slot." );
		}

		if( state->mShuttingDown.load( memory_order_acquire ) )
			return;
	}

	// Phase 3: Commit the new scan (including existing active device formats), clear caches, and compute final diffs.
	bool emitDevicesChanged = false;
	bool emitDefaultOutputChanged = false;
	bool emitDefaultInputChanged = false;
	DeviceRef newDefaultOutput;
	DeviceRef newDefaultInput;

	{
		lock_guard<mutex> lock( owner->mImpl->mMutex );
		owner->mergeScanLocked( dispatch.mScanEpoch, dispatch.mScan, /*updateExistingFormats=*/true );

		for( const auto &dev : formatChanges )
			owner->clearCachedValues( dev );

		set<string> currentActiveKeySet;
		map<string, HardwareFormat> currentFormats;
		for( const auto &dev : owner->mImpl->mSnapshots.back() ) {
			const string &key = dev->getKey();
			currentActiveKeySet.insert( key );
			auto it = owner->mImpl->mDeviceTable.find( key );
			if( it != owner->mImpl->mDeviceTable.end() )
				currentFormats[key] = makeHardwareFormat( it->second.mInfo );
		}

		if( ! owner->mImpl->mNotificationsInitialized ) {
			emitDevicesChanged = dispatch.mBatch.mDevicesDirty || dispatch.mBatch.mForceDevicesChanged;
			emitDefaultOutputChanged = dispatch.mBatch.mDefaultOutputChanged;
			emitDefaultInputChanged = dispatch.mBatch.mDefaultInputChanged;
			owner->mImpl->mNotificationsInitialized = true;
		}
		else {
			emitDevicesChanged = ( currentActiveKeySet != owner->mImpl->mLastNotifiedActiveKeySet ) || dispatch.mBatch.mForceDevicesChanged;
			emitDefaultOutputChanged = ( owner->mImpl->mCurrentDefaultOutputKey != owner->mImpl->mLastNotifiedDefaultOutputKey );
			emitDefaultInputChanged = ( owner->mImpl->mCurrentDefaultInputKey != owner->mImpl->mLastNotifiedDefaultInputKey );
		}

		// Replace mLastNotifiedFormats with only currently active devices so removed endpoints do not retain stale baseline formats.
		owner->mImpl->mLastNotifiedActiveKeySet = move( currentActiveKeySet );
		owner->mImpl->mLastNotifiedFormats = move( currentFormats );
		owner->mImpl->mLastNotifiedDefaultOutputKey = owner->mImpl->mCurrentDefaultOutputKey;
		owner->mImpl->mLastNotifiedDefaultInputKey = owner->mImpl->mCurrentDefaultInputKey;

		if( ! owner->mImpl->mCurrentDefaultOutputKey.empty() ) {
			auto it = owner->mImpl->mDeviceTable.find( owner->mImpl->mCurrentDefaultOutputKey );
			if( it != owner->mImpl->mDeviceTable.end() && it->second.mInfo.mActive )
				newDefaultOutput = it->second.mDevice;
		}
		if( ! owner->mImpl->mCurrentDefaultInputKey.empty() ) {
			auto it = owner->mImpl->mDeviceTable.find( owner->mImpl->mCurrentDefaultInputKey );
			if( it != owner->mImpl->mDeviceTable.end() && it->second.mInfo.mActive )
				newDefaultInput = it->second.mDevice;
		}
	}

	// Phase 4: Emit remaining signals without holding locks, holding local shared_ptrs to each Signal
	// and checking mShuttingDown between emissions so a slot destroying this manager cannot UAF.
	if( emitDevicesChanged ) {
		if( state->mShuttingDown.load( memory_order_acquire ) )
			return;
		CI_LOG_V( "WASAPI active device list changed." );
		auto sig = owner->mSignalDevicesChanged;
		try {
			sig->emit();
		}
		catch( const exception &exc ) {
			CI_LOG_E( "Exception in DeviceManager::getSignalDevicesChanged() slot: " << exc.what() );
		}
		catch( ... ) {
			CI_LOG_E( "Unknown exception in DeviceManager::getSignalDevicesChanged() slot." );
		}
	}

	for( const auto &dev : formatChanges ) {
		if( state->mShuttingDown.load( memory_order_acquire ) )
			return;

		CI_LOG_I( "WASAPI device format changed for '" << owner->getName( dev ) << "' ("
			<< ( owner->getNumOutputChannels( dev ) ? owner->getNumOutputChannels( dev ) : owner->getNumInputChannels( dev ) )
			<< "ch, " << owner->getSampleRate( dev ) << " Hz, " << owner->getFramesPerBlock( dev ) << " fpb)." );
		try {
			owner->emitParamsDidChange( dev );
		}
		catch( const exception &exc ) {
			CI_LOG_E( "Exception in Device paramsDidChange slot: " << exc.what() );
		}
		catch( ... ) {
			CI_LOG_E( "Unknown exception in Device paramsDidChange slot." );
		}
	}

	if( emitDefaultOutputChanged ) {
		if( state->mShuttingDown.load( memory_order_acquire ) )
			return;
		CI_LOG_I( "WASAPI default output device changed to: " << ( newDefaultOutput ? newDefaultOutput->getName() : "(none)" ) );
		auto sig = owner->mSignalDefaultOutputChanged;
		try {
			sig->emit( newDefaultOutput );
		}
		catch( const exception &exc ) {
			CI_LOG_E( "Exception in DeviceManager::getSignalDefaultOutputChanged() slot: " << exc.what() );
		}
		catch( ... ) {
			CI_LOG_E( "Unknown exception in DeviceManager::getSignalDefaultOutputChanged() slot." );
		}
	}

	if( emitDefaultInputChanged ) {
		if( state->mShuttingDown.load( memory_order_acquire ) )
			return;
		CI_LOG_I( "WASAPI default input device changed to: " << ( newDefaultInput ? newDefaultInput->getName() : "(none)" ) );
		auto sig = owner->mSignalDefaultInputChanged;
		try {
			sig->emit( newDefaultInput );
		}
		catch( const exception &exc ) {
			CI_LOG_E( "Exception in DeviceManager::getSignalDefaultInputChanged() slot: " << exc.what() );
		}
		catch( ... ) {
			CI_LOG_E( "Unknown exception in DeviceManager::getSignalDefaultInputChanged() slot." );
		}
	}
}

} } } // namespace cinder::audio::msw

#endif // ( _WIN32_WINNT >= _WIN32_WINNT_VISTA )
