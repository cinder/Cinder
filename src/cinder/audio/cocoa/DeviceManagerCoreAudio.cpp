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

#include "asio/asio.hpp"

#include "cinder/audio/cocoa/DeviceManagerCoreAudio.h"
#include "cinder/cocoa/CinderCocoa.h"
#include "cinder/audio/Exception.h"
#include "cinder/app/AppBase.h"
#include "cinder/CinderAssert.h"
#include "cinder/Log.h"

#include <dispatch/dispatch.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <utility>

using namespace std;
using namespace ci;

namespace cinder { namespace audio { namespace cocoa {

// ----------------------------------------------------------------------------------------------------
// MARK: - Private AudioObject Helpers
// ----------------------------------------------------------------------------------------------------

namespace {

::AudioObjectPropertyAddress getAudioObjectPropertyAddress( ::AudioObjectPropertySelector propertySelector, ::AudioObjectPropertyScope scope = kAudioObjectPropertyScopeGlobal )
{
	::AudioObjectPropertyAddress result;
	result.mSelector = propertySelector;
	result.mScope = scope;
	result.mElement = kAudioObjectPropertyElementMaster;
	return result;
}

bool tryGetAudioObjectPropertyDataSize( ::AudioObjectID objectId, const ::AudioObjectPropertyAddress &propertyAddress, UInt32 *outSize, UInt32 qualifierDataSize = 0, const void *qualifierData = NULL )
{
	*outSize = 0;
	if( objectId == kAudioObjectUnknown )
		return false;

	OSStatus status = ::AudioObjectGetPropertyDataSize( objectId, &propertyAddress, qualifierDataSize, qualifierData, outSize );
	return status == noErr;
}

bool tryGetAudioObjectPropertyData( ::AudioObjectID objectId, const ::AudioObjectPropertyAddress &propertyAddress, UInt32 dataSize, void *data, UInt32 qualifierDataSize = 0, const void *qualifierData = NULL )
{
	if( objectId == kAudioObjectUnknown || ( dataSize > 0 && ! data ) )
		return false;

	UInt32 ioSize = dataSize;
	OSStatus status = ::AudioObjectGetPropertyData( objectId, &propertyAddress, qualifierDataSize, qualifierData, &ioSize, data );
	return status == noErr;
}

string getAudioObjectPropertyString( ::AudioObjectID objectId, ::AudioObjectPropertySelector propertySelector )
{
	if( objectId == kAudioObjectUnknown )
		return string();

	::AudioObjectPropertyAddress property = getAudioObjectPropertyAddress( propertySelector );
	if( ! ::AudioObjectHasProperty( objectId, &property ) )
		return string();

	CFStringRef resultCF = nullptr;
	UInt32 cfStringSize = sizeof( CFStringRef );

	OSStatus status = ::AudioObjectGetPropertyData( objectId, &property, 0, NULL, &cfStringSize, &resultCF );
	if( status != noErr || ! resultCF )
		return string();

	string result = ci::cocoa::convertCfString( resultCF );
	CFRelease( resultCF );
	return result;
}

bool tryGetAudioObjectNumChannels( ::AudioObjectID objectId, bool isInput, size_t *outNumChannels )
{
	*outNumChannels = 0;
	::AudioObjectPropertyAddress streamConfigProperty = getAudioObjectPropertyAddress( kAudioDevicePropertyStreamConfiguration, isInput ? kAudioDevicePropertyScopeInput : kAudioDevicePropertyScopeOutput );
	UInt32 streamConfigPropertySize = 0;
	if( ! tryGetAudioObjectPropertyDataSize( objectId, streamConfigProperty, &streamConfigPropertySize ) )
		return false;
	if( streamConfigPropertySize == 0 )
		return true;

	shared_ptr<::AudioBufferList> bufferList( (::AudioBufferList *)calloc( 1, streamConfigPropertySize ), free );
	if( ! bufferList )
		return false;

	if( ! tryGetAudioObjectPropertyData( objectId, streamConfigProperty, streamConfigPropertySize, bufferList.get() ) )
		return false;

	size_t numChannels = 0;
	for( UInt32 i = 0; i < bufferList->mNumberBuffers; i++ )
		numChannels += bufferList->mBuffers[i].mNumberChannels;

	*outNumChannels = numChannels;
	return true;
}

template<typename PropT>
bool trySetAudioObjectProperty( ::AudioObjectID objectId, const ::AudioObjectPropertyAddress &propertyAddress, const PropT &data, UInt32 qualifierDataSize = 0, const void *qualifierData = NULL )
{
	if( objectId == kAudioObjectUnknown )
		return false;

	UInt32 dataSize = sizeof( PropT );
	OSStatus status = ::AudioObjectSetPropertyData( objectId, &propertyAddress, qualifierDataSize, qualifierData, dataSize, &data );
	return status == noErr;
}

template<typename PropT>
bool tryGetAudioObjectProperty( ::AudioObjectID objectId, const ::AudioObjectPropertyAddress &propertyAddress, PropT *outValue, UInt32 qualifierDataSize = 0, const void *qualifierData = NULL )
{
	if( objectId == kAudioObjectUnknown )
		return false;

	PropT result{};
	UInt32 resultSize = sizeof( result );
	OSStatus status = ::AudioObjectGetPropertyData( objectId, &propertyAddress, qualifierDataSize, qualifierData, &resultSize, &result );
	if( status != noErr )
		return false;

	*outValue = result;
	return true;
}

constexpr uint32_t kFormatPropSampleRate = 1u << 0;
constexpr uint32_t kFormatPropFramesPerBlock = 1u << 1;

inline uint64_t makeIncarnation( uint64_t serviceGen, ::AudioDeviceID deviceId )
{
	return ( deviceId == kAudioObjectUnknown ) ? 0ull : ( ( serviceGen << 32 ) | static_cast<uint64_t>( deviceId ) );
}

template<typename PropT>
bool tryGetAudioObjectPropertyVector( ::AudioObjectID objectId, ::AudioObjectPropertySelector propertySelector, vector<PropT> *outResult, ::AudioObjectPropertyScope scope = kAudioObjectPropertyScopeGlobal )
{
	outResult->clear();
	::AudioObjectPropertyAddress propAddress = getAudioObjectPropertyAddress( propertySelector, scope );
	UInt32 propSize = 0;
	if( ! tryGetAudioObjectPropertyDataSize( objectId, propAddress, &propSize ) )
		return false;
	if( propSize == 0 )
		return true;

	outResult->resize( propSize / sizeof( PropT ) );
	if( ! tryGetAudioObjectPropertyData( objectId, propAddress, propSize, outResult->data() ) ) {
		outResult->clear();
		return false;
	}
	return true;
}

template<typename PropT>
vector<PropT> getAudioObjectPropertyVector( ::AudioObjectID objectId, ::AudioObjectPropertySelector propertySelector, ::AudioObjectPropertyScope scope = kAudioObjectPropertyScopeGlobal )
{
	vector<PropT> result;
	tryGetAudioObjectPropertyVector( objectId, propertySelector, &result, scope );
	return result;
}

void removePropertyListenerQuietly( ::AudioObjectID objectId, const ::AudioObjectPropertyAddress &address, dispatch_queue_t queue, ::AudioObjectPropertyListenerBlock block )
{
	if( objectId == kAudioObjectUnknown || ! block )
		return;

	OSStatus status = ::AudioObjectRemovePropertyListenerBlock( objectId, &address, queue, block );
	if( status != noErr && status != kAudioHardwareBadObjectError && status != kAudioHardwareBadDeviceError )
		CI_LOG_W( "AudioObjectRemovePropertyListenerBlock failed (selector=" << address.mSelector << ", status=" << status << ")" );
}

} // anonymous namespace

// ----------------------------------------------------------------------------------------------------
// MARK: - SharedState & Impl
// ----------------------------------------------------------------------------------------------------

struct DeviceManagerCoreAudio::SharedState {
	struct PendingFormatChange {
		weak_ptr<Device>	mDevice;
		bool				mEmitWillChange = false;
		bool				mHasUserCompletion = false;
	};

	struct PendingUserFormat {
		uint64_t			mIncarnation = 0;
		uint32_t			mMask = 0;
	};

	atomic<bool>					mShuttingDown{ false };

	// Lock ordering: mDispatchMutex -> mAppMutex (mAppMutex is strictly a leaf lock).
	//                mListenerMutex -> mMutex (never reversed).
	mutex							mAppMutex;
	weak_ptr<asio::io_context>		mAppIo;
	bool							mAppHadInstance = false;
	bool							mAppCleanedUp = false;
	bool							mAppDispatchInFlight = false;

	mutex							mDispatchMutex;
	condition_variable				mDispatchCv;
	bool							mDispatching = false;
	thread::id						mDispatchThreadId;
	DeviceManagerCoreAudio*			mOwner = nullptr;
	bool							mPendingRescan = false;
	bool							mPendingServiceRestart = false;
	bool							mPendingForcedRecovery = false;
	vector<PendingFormatChange>		mPendingFormatChanges;
	map<string, PendingUserFormat>	mPendingUserFormatMask;
};

struct DeviceManagerCoreAudio::Impl {
	struct DeviceEntry {
		DeviceRef			mDevice;
		::AudioDeviceID		mDeviceId = kAudioObjectUnknown;
		string				mLegacyKey;
		string				mName;
		size_t				mNumInputChannels = 0;
		size_t				mNumOutputChannels = 0;
		size_t				mSampleRate = 0;
		size_t				mFramesPerBlock = 0;
		bool				mActive = false;
	};

	ScanFunc							mScanOverride;
	bool								mRegisterHalListeners = true;
	shared_ptr<SharedState>				mState;
	atomic<uint64_t>					mNextScanEpoch{ 1 };
	atomic<uint64_t>					mServiceGeneration{ 1 };

	mutex								mMutex;
	bool								mInitialized = false;
	uint64_t							mLastCommittedScanEpoch = 0;
	map<string, DeviceEntry>			mDeviceTable;
	deque<vector<DeviceRef>>			mSnapshots;
	string								mCurrentDefaultOutputKey;
	string								mCurrentDefaultInputKey;
	map<string, ::AudioDeviceID>		mLastEmittedActiveIds;
	string								mLastEmittedDefaultOutputKey;
	string								mLastEmittedDefaultInputKey;

	mutex								mListenerMutex;
	dispatch_queue_t					mListenerQueue = nullptr;
	::AudioObjectPropertyListenerBlock	mSystemListenerBlock = nullptr;
	DeviceRef							mCurrentOutputDevice;
	DeviceRef							mCurrentInputDevice;
	::AudioDeviceID						mCurrentOutputDeviceId = kAudioObjectUnknown;
	::AudioDeviceID						mCurrentInputDeviceId = kAudioObjectUnknown;
	::AudioObjectPropertyListenerBlock	mOutputDeviceListenerBlock = nullptr;
	::AudioObjectPropertyListenerBlock	mInputDeviceListenerBlock = nullptr;
	uint32_t							mOutputListenerMask = 0;
	uint32_t							mInputListenerMask = 0;

	Impl( DeviceManagerCoreAudio *owner, ScanFunc scanOverride, bool registerHalListeners )
		: mScanOverride( std::move( scanOverride ) )
		, mRegisterHalListeners( registerHalListeners )
		, mState( make_shared<SharedState>() )
	{
		mSnapshots.emplace_back();
		mState->mOwner = owner;
		if( mRegisterHalListeners )
			mListenerQueue = dispatch_queue_create( "org.libcinder.audio.DeviceManagerCoreAudio", DISPATCH_QUEUE_SERIAL );
	}

	static bool syncAppStateLocked( const shared_ptr<SharedState> &state )
	{
		if( state->mShuttingDown.load( memory_order_acquire ) )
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
			state->mAppCleanedUp = false;
			return true;
		}
		return false;
	}

	static void scheduleAppDispatchLocked( const shared_ptr<SharedState> &state )
	{
		if( state->mShuttingDown.load( memory_order_acquire ) || state->mAppDispatchInFlight )
			return;

		if( ! syncAppStateLocked( state ) )
			return;

		auto io = state->mAppIo.lock();
		if( ! io || io->stopped() ) {
			state->mAppCleanedUp = true;
			state->mAppIo.reset();
			return;
		}

		state->mAppDispatchInFlight = true;
		weak_ptr<SharedState> weakState = state;
		try {
			asio::post( *io, [weakState]() {
				auto lockedState = weakState.lock();
				if( ! lockedState )
					return;
				DeviceManagerCoreAudio::flushPendingDispatch( lockedState, /*fromAppDispatch=*/true );
			} );
		}
		catch( ... ) {
			state->mAppDispatchInFlight = false;
		}
	}

	static void scheduleAppDispatchIfNeeded( const shared_ptr<SharedState> &state )
	{
		lock_guard<mutex> appLock( state->mAppMutex );
		scheduleAppDispatchLocked( state );
	}

	static void markSystemChange( const shared_ptr<SharedState> &state, bool serviceRestarted = false )
	{
		if( state->mShuttingDown.load( memory_order_acquire ) )
			return;

		{
			lock_guard<mutex> lock( state->mDispatchMutex );
			if( state->mShuttingDown.load( memory_order_acquire ) )
				return;
			state->mPendingRescan = true;
			if( serviceRestarted )
				state->mPendingServiceRestart = true;
		}
		scheduleAppDispatchIfNeeded( state );
	}

	static void markFormatChangeLocked( const shared_ptr<SharedState> &state, const weak_ptr<Device> &weakDevice, const DeviceRef &dev, bool emitWillChange, bool isUserCompletion )
	{
		bool merged = false;
		for( auto &pending : state->mPendingFormatChanges ) {
			if( pending.mDevice.lock() == dev ) {
				pending.mEmitWillChange = pending.mEmitWillChange || emitWillChange;
				pending.mHasUserCompletion = pending.mHasUserCompletion || isUserCompletion;
				merged = true;
				break;
			}
		}
		if( ! merged )
			state->mPendingFormatChanges.push_back( { weakDevice, emitWillChange, isUserCompletion } );
	}

	static void markFormatChange( const shared_ptr<SharedState> &state, const weak_ptr<Device> &weakDevice, bool emitWillChange, bool isUserCompletion = false )
	{
		if( state->mShuttingDown.load( memory_order_acquire ) )
			return;

		auto dev = weakDevice.lock();
		if( ! dev )
			return;

		{
			lock_guard<mutex> lock( state->mDispatchMutex );
			if( state->mShuttingDown.load( memory_order_acquire ) )
				return;
			markFormatChangeLocked( state, weakDevice, dev, emitWillChange, isUserCompletion );
		}
		scheduleAppDispatchIfNeeded( state );
	}

	static void classifyAndMarkFormatChange( const shared_ptr<SharedState> &state, const weak_ptr<Device> &weakDevice, uint32_t firedMask )
	{
		if( ! firedMask || state->mShuttingDown.load( memory_order_acquire ) )
			return;

		auto dev = weakDevice.lock();
		if( ! dev )
			return;

		{
			lock_guard<mutex> lock( state->mDispatchMutex );
			if( state->mShuttingDown.load( memory_order_acquire ) )
				return;

			bool emitWillChange = true;
			bool isUserCompletion = false;
			auto it = state->mPendingUserFormatMask.find( dev->getKey() );
			if( it != state->mPendingUserFormatMask.end() ) {
				const uint32_t userMask = it->second.mMask;
				const uint32_t matchedMask = firedMask & userMask;
				const uint32_t unexpectedMask = firedMask & ~userMask;
				isUserCompletion = ( matchedMask != 0 );
				it->second.mMask &= ~firedMask;
				if( it->second.mMask == 0 )
					state->mPendingUserFormatMask.erase( it );
				emitWillChange = ( unexpectedMask != 0 );
			}
			markFormatChangeLocked( state, weakDevice, dev, emitWillChange, isUserCompletion );
		}
		scheduleAppDispatchIfNeeded( state );
	}
};

// ----------------------------------------------------------------------------------------------------
// MARK: - DeviceManagerCoreAudio
// ----------------------------------------------------------------------------------------------------

DeviceManagerCoreAudio::DeviceManagerCoreAudio()
	: DeviceManagerCoreAudio( ScanFunc(), /*registerHalListeners=*/true )
{
}

DeviceManagerCoreAudio::DeviceManagerCoreAudio( ScanFunc scanOverride, bool registerHalListeners )
	: mImpl( make_unique<Impl>( this, std::move( scanOverride ), registerHalListeners ) )
{
	tryAttachToApp();
	if( mImpl->mRegisterHalListeners )
		registerSystemListeners();
}

DeviceManagerCoreAudio::~DeviceManagerCoreAudio()
{
	auto state = mImpl->mState;
	state->mShuttingDown.store( true, memory_order_release );

	unregisterSystemListeners();
	{
		lock_guard<mutex> lock( mImpl->mListenerMutex );
		unregisterPropertyListeners( mImpl->mCurrentOutputDeviceId, true );
		unregisterPropertyListeners( mImpl->mCurrentInputDeviceId, false );
		mImpl->mCurrentOutputDevice.reset();
		mImpl->mCurrentInputDevice.reset();
		mImpl->mCurrentOutputDeviceId = kAudioObjectUnknown;
		mImpl->mCurrentInputDeviceId = kAudioObjectUnknown;
	}

	{
		unique_lock<mutex> lock( state->mDispatchMutex );
		state->mOwner = nullptr;
		state->mPendingRescan = false;
		state->mPendingServiceRestart = false;
		state->mPendingForcedRecovery = false;
		state->mPendingFormatChanges.clear();
		state->mPendingUserFormatMask.clear();
		if( state->mDispatching && state->mDispatchThreadId != this_thread::get_id() )
			state->mDispatchCv.wait( lock, [&state]() { return ! state->mDispatching; } );
	}

	if( mImpl->mListenerQueue ) {
		dispatch_release( mImpl->mListenerQueue );
		mImpl->mListenerQueue = nullptr;
	}
}

void DeviceManagerCoreAudio::tryAttachToApp()
{
	auto state = mImpl->mState;
	bool hasPending = false;
	{
		lock_guard<mutex> dispatchLock( state->mDispatchMutex );
		hasPending = state->mPendingRescan || ! state->mPendingFormatChanges.empty();
	}

	lock_guard<mutex> appLock( state->mAppMutex );
	Impl::syncAppStateLocked( state );
	if( hasPending )
		Impl::scheduleAppDispatchLocked( state );
}

void DeviceManagerCoreAudio::onSignalAccessed()
{
	tryAttachToApp();
	ensureDevicesPopulated();
}

void DeviceManagerCoreAudio::pollNotifications()
{
	tryAttachToApp();
	auto state = mImpl->mState;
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

void DeviceManagerCoreAudio::flushPendingDispatch( shared_ptr<SharedState> state, bool fromAppDispatch )
{
	if( ! state )
		return;

	bool needRescan = false;
	bool serviceRestarted = false;
	bool pendingForcedRecovery = false;
	vector<SharedState::PendingFormatChange> formatChanges;
	DeviceManagerCoreAudio *owner = nullptr;
	{
		lock_guard<mutex> lock( state->mDispatchMutex );
		{
			lock_guard<mutex> appLock( state->mAppMutex );
			if( fromAppDispatch )
				state->mAppDispatchInFlight = false;
			if( state->mAppHadInstance ) {
				Impl::syncAppStateLocked( state );
				auto io = state->mAppIo.lock();
				if( state->mAppCleanedUp || ! io || io->stopped() ) {
					state->mAppCleanedUp = true;
					state->mAppIo.reset();
					state->mPendingRescan = false;
					state->mPendingServiceRestart = false;
					state->mPendingForcedRecovery = false;
					state->mPendingFormatChanges.clear();
					return;
				}
			}
		}

		if( state->mShuttingDown.load( memory_order_acquire ) || ! state->mOwner || state->mDispatching )
			return;
		if( ! state->mPendingRescan && state->mPendingFormatChanges.empty() )
			return;

		needRescan = state->mPendingRescan;
		serviceRestarted = state->mPendingServiceRestart;
		pendingForcedRecovery = state->mPendingForcedRecovery;
		state->mPendingRescan = false;
		state->mPendingServiceRestart = false;
		if( needRescan || serviceRestarted )
			state->mPendingForcedRecovery = false;
		formatChanges = std::move( state->mPendingFormatChanges );
		state->mPendingFormatChanges.clear();
		owner = state->mOwner;
		state->mDispatching = true;
		state->mDispatchThreadId = this_thread::get_id();
	}

	// Guard lives on local shared_ptr<SharedState> so it remains valid even if a slot destroys DeviceManagerCoreAudio.
	struct DispatchGuard {
		shared_ptr<SharedState> mState;
		~DispatchGuard()
		{
			bool reschedule = false;
			{
				lock_guard<mutex> lock( mState->mDispatchMutex );
				mState->mDispatching = false;
				mState->mDispatchThreadId = thread::id();
				reschedule = ( mState->mOwner != nullptr
					&& ! mState->mShuttingDown.load( memory_order_acquire )
					&& ( mState->mPendingRescan || ! mState->mPendingFormatChanges.empty() ) );
			}
			mState->mDispatchCv.notify_all();
			if( reschedule )
				Impl::scheduleAppDispatchIfNeeded( mState );
		}
	} dispatchGuard{ state };

	bool emitDevices = false;
	bool emitDefaultOut = false;
	bool emitDefaultIn = false;
	DeviceRef newDefaultOut;
	DeviceRef newDefaultIn;
	shared_ptr<signals::Signal<void()>> sigDevices = owner->mSignalDevicesChanged;
	shared_ptr<signals::Signal<void( const DeviceRef& )>> sigDefaultOut = owner->mSignalDefaultOutputChanged;
	shared_ptr<signals::Signal<void( const DeviceRef& )>> sigDefaultIn = owner->mSignalDefaultInputChanged;
	vector<pair<DeviceRef, bool>> resolvedFormatChanges;

	if( serviceRestarted ) {
		// CoreAudio SDK requires re-establishing cached state and listeners after kAudioHardwarePropertyServiceRestarted.
		owner->mImpl->mServiceGeneration.fetch_add( 1, memory_order_acq_rel );
		{
			lock_guard<mutex> listenerLock( owner->mImpl->mListenerMutex );
			owner->unregisterPropertyListeners( owner->mImpl->mCurrentOutputDeviceId, true );
			owner->unregisterPropertyListeners( owner->mImpl->mCurrentInputDeviceId, false );
			owner->mImpl->mCurrentOutputDevice.reset();
			owner->mImpl->mCurrentInputDevice.reset();
			owner->mImpl->mCurrentOutputDeviceId = kAudioObjectUnknown;
			owner->mImpl->mCurrentInputDeviceId = kAudioObjectUnknown;
		}
		if( owner->mImpl->mRegisterHalListeners ) {
			owner->unregisterSystemListeners();
			owner->registerSystemListeners();
		}
		needRescan = true;
	}

	const bool forceRecovery = serviceRestarted || pendingForcedRecovery;
	if( needRescan ) {
		const uint64_t scanEpoch = owner->mImpl->mNextScanEpoch.fetch_add( 1, memory_order_acq_rel );
		ScanResult scan = owner->runScan();
		if( scan.mSucceeded ) {
			map<string, ::AudioDeviceID> activeIds;
			{
				lock_guard<mutex> lock( owner->mImpl->mMutex );
				const bool wasInitialized = owner->mImpl->mInitialized;
				if( forceRecovery )
					owner->mImpl->mLastEmittedActiveIds.clear();
				owner->mergeScanLocked( scan, scanEpoch, /*updateExistingFormats=*/forceRecovery );

				for( const auto &kv : owner->mImpl->mDeviceTable ) {
					if( kv.second.mActive ) {
						activeIds.emplace( kv.first, kv.second.mDeviceId );
						if( forceRecovery )
							owner->clearCachedValues( kv.second.mDevice );
					}
				}

				if( wasInitialized ) {
					// Comparing key->AudioDeviceID (not just keys) catches fast unplug/replug with a new HAL ID in a single flush.
					emitDevices = forceRecovery || ( activeIds != owner->mImpl->mLastEmittedActiveIds );
					emitDefaultOut = ( owner->mImpl->mCurrentDefaultOutputKey != owner->mImpl->mLastEmittedDefaultOutputKey );
					emitDefaultIn = ( owner->mImpl->mCurrentDefaultInputKey != owner->mImpl->mLastEmittedDefaultInputKey );
				}

				owner->mImpl->mLastEmittedActiveIds = activeIds;
				owner->mImpl->mLastEmittedDefaultOutputKey = owner->mImpl->mCurrentDefaultOutputKey;
				owner->mImpl->mLastEmittedDefaultInputKey = owner->mImpl->mCurrentDefaultInputKey;

				if( emitDefaultOut && ! owner->mImpl->mCurrentDefaultOutputKey.empty() ) {
					auto it = owner->mImpl->mDeviceTable.find( owner->mImpl->mCurrentDefaultOutputKey );
					if( it != owner->mImpl->mDeviceTable.end() && it->second.mActive )
						newDefaultOut = it->second.mDevice;
				}
				if( emitDefaultIn && ! owner->mImpl->mCurrentDefaultInputKey.empty() ) {
					auto it = owner->mImpl->mDeviceTable.find( owner->mImpl->mCurrentDefaultInputKey );
					if( it != owner->mImpl->mDeviceTable.end() && it->second.mActive )
						newDefaultIn = it->second.mDevice;
				}
			}

			// Detach per-device listeners atomically under a single mListenerMutex lock (outside mMutex to preserve lock order).
			lock_guard<mutex> listenerLock( owner->mImpl->mListenerMutex );
			if( owner->mImpl->mCurrentOutputDevice ) {
				auto it = activeIds.find( owner->mImpl->mCurrentOutputDevice->getKey() );
				if( it == activeIds.end() || it->second != owner->mImpl->mCurrentOutputDeviceId ) {
					owner->unregisterPropertyListeners( owner->mImpl->mCurrentOutputDeviceId, true );
					owner->mImpl->mCurrentOutputDevice.reset();
					owner->mImpl->mCurrentOutputDeviceId = kAudioObjectUnknown;
				}
			}
			if( owner->mImpl->mCurrentInputDevice ) {
				auto it = activeIds.find( owner->mImpl->mCurrentInputDevice->getKey() );
				if( it == activeIds.end() || it->second != owner->mImpl->mCurrentInputDeviceId ) {
					owner->unregisterPropertyListeners( owner->mImpl->mCurrentInputDeviceId, false );
					owner->mImpl->mCurrentInputDevice.reset();
					owner->mImpl->mCurrentInputDeviceId = kAudioObjectUnknown;
				}
			}
		}
		else {
			CI_LOG_W( "CoreAudio device scan failed transiently; preserving previous device list." );
			if( forceRecovery ) {
				// Keep forced recovery latched without reposting mPendingRescan (avoids spinning asio::io_context::poll()
				// or repeatedly reinstalling listeners while CoreAudio finishes restarting); the next HAL event retries.
				lock_guard<mutex> lock( state->mDispatchMutex );
				state->mPendingForcedRecovery = true;
			}
		}
	}

	// Resolve and drop stale pending user-format masks for devices that disappeared or changed incarnation/service generation
	// (never nesting mDispatchMutex with mMutex).
	if( needRescan && ( emitDevices || serviceRestarted ) ) {
		const uint64_t curGen = owner->mImpl->mServiceGeneration.load( memory_order_acquire );
		map<string, pair<DeviceRef, uint64_t>> currentDevices;
		{
			lock_guard<mutex> tblLock( owner->mImpl->mMutex );
			for( const auto &kv : owner->mImpl->mDeviceTable ) {
				const uint64_t inc = kv.second.mActive ? makeIncarnation( curGen, kv.second.mDeviceId ) : 0ull;
				currentDevices.emplace( kv.first, make_pair( kv.second.mDevice, inc ) );
			}
		}
		vector<DeviceRef> strandedDevices;
		{
			lock_guard<mutex> dispatchLock( state->mDispatchMutex );
			for( auto it = state->mPendingUserFormatMask.begin(); it != state->mPendingUserFormatMask.end(); ) {
				auto devIt = currentDevices.find( it->first );
				const uint64_t curInc = ( devIt != currentDevices.end() ) ? devIt->second.second : 0ull;
				if( curInc == 0 || curInc != it->second.mIncarnation ) {
					if( devIt != currentDevices.end() && devIt->second.first )
						strandedDevices.push_back( devIt->second.first );
					it = state->mPendingUserFormatMask.erase( it );
				}
				else {
					++it;
				}
			}
		}
		for( const auto &dev : strandedDevices ) {
			bool merged = false;
			for( auto &pending : formatChanges ) {
				if( pending.mDevice.lock() == dev ) {
					pending.mHasUserCompletion = true;
					merged = true;
					break;
				}
			}
			if( ! merged )
				formatChanges.push_back( { dev, /*mEmitWillChange=*/false, /*mHasUserCompletion=*/true } );
		}
	}

	for( const auto &pending : formatChanges ) {
		auto dev = pending.mDevice.lock();
		if( ! dev )
			continue;

		::AudioDeviceID deviceId = kAudioObjectUnknown;
		bool active = false;
		bool hasScanOverride = false;
		{
			lock_guard<mutex> lock( owner->mImpl->mMutex );
			hasScanOverride = static_cast<bool>( owner->mImpl->mScanOverride );
			auto it = owner->mImpl->mDeviceTable.find( dev->getKey() );
			if( it != owner->mImpl->mDeviceTable.end() && it->second.mDevice == dev && it->second.mActive ) {
				active = true;
				deviceId = it->second.mDeviceId;
			}
		}

		// Always deliver a required user-initiated completion even if the device became inactive or was merged with a
		// system-initiated event, so listeners paused by Device::updateFormat() are never stranded.
		if( ! active ) {
			if( pending.mHasUserCompletion )
				resolvedFormatChanges.emplace_back( std::move( dev ), /*emitWillChange=*/false );
			continue;
		}

		if( active && ! hasScanOverride && deviceId != kAudioObjectUnknown ) {
			Float64 sr = 0;
			UInt32 fpb = 0;
			const bool gotSr = tryGetAudioObjectProperty<Float64>( deviceId, getAudioObjectPropertyAddress( kAudioDevicePropertyNominalSampleRate ), &sr );
			const bool gotFpb = tryGetAudioObjectProperty<UInt32>( deviceId, getAudioObjectPropertyAddress( kAudioDevicePropertyBufferFrameSize ), &fpb );
			if( gotSr || gotFpb ) {
				lock_guard<mutex> lock( owner->mImpl->mMutex );
				auto it = owner->mImpl->mDeviceTable.find( dev->getKey() );
				if( it != owner->mImpl->mDeviceTable.end() && it->second.mDevice == dev && it->second.mActive ) {
					if( gotSr )
						it->second.mSampleRate = static_cast<size_t>( sr );
					if( gotFpb )
						it->second.mFramesPerBlock = static_cast<size_t>( fpb );
				}
			}
		}

		resolvedFormatChanges.emplace_back( std::move( dev ), pending.mEmitWillChange );
	}

	// Emit signals without holding mMutex, mDispatchMutex, or dereferencing raw owner pointer.
	// Signal order on macOS: DevicesChanged -> DefaultOutputChanged -> DefaultInputChanged -> ParamsWillChange/DidChange.
	if( emitDevices && sigDevices && ! state->mShuttingDown.load( memory_order_acquire ) ) {
		try {
			sigDevices->emit();
		}
		catch( const exception &exc ) {
			CI_LOG_E( "Exception in DeviceManager::getSignalDevicesChanged() slot: " << exc.what() );
		}
		catch( ... ) {
			CI_LOG_E( "Unknown exception in DeviceManager::getSignalDevicesChanged() slot." );
		}
	}

	if( emitDefaultOut && sigDefaultOut && ! state->mShuttingDown.load( memory_order_acquire ) ) {
		try {
			sigDefaultOut->emit( newDefaultOut );
		}
		catch( const exception &exc ) {
			CI_LOG_E( "Exception in DeviceManager::getSignalDefaultOutputChanged() slot: " << exc.what() );
		}
		catch( ... ) {
			CI_LOG_E( "Unknown exception in DeviceManager::getSignalDefaultOutputChanged() slot." );
		}
	}

	if( emitDefaultIn && sigDefaultIn && ! state->mShuttingDown.load( memory_order_acquire ) ) {
		try {
			sigDefaultIn->emit( newDefaultIn );
		}
		catch( const exception &exc ) {
			CI_LOG_E( "Exception in DeviceManager::getSignalDefaultInputChanged() slot: " << exc.what() );
		}
		catch( ... ) {
			CI_LOG_E( "Unknown exception in DeviceManager::getSignalDefaultInputChanged() slot." );
		}
	}

	for( const auto &change : resolvedFormatChanges ) {
		if( state->mShuttingDown.load( memory_order_acquire ) )
			return;
		if( change.second ) {
			try {
				emitDeviceParamsWillChange( change.first );
			}
			catch( const exception &exc ) {
				CI_LOG_E( "Exception in Device::getSignalParamsWillChange() slot: " << exc.what() );
			}
			catch( ... ) {
				CI_LOG_E( "Unknown exception in Device::getSignalParamsWillChange() slot." );
			}
		}
		if( state->mShuttingDown.load( memory_order_acquire ) )
			return;
		try {
			emitDeviceParamsDidChange( change.first );
		}
		catch( const exception &exc ) {
			CI_LOG_E( "Exception in Device::getSignalParamsDidChange() slot: " << exc.what() );
		}
		catch( ... ) {
			CI_LOG_E( "Unknown exception in Device::getSignalParamsDidChange() slot." );
		}
	}
}

void DeviceManagerCoreAudio::ensureDevicesPopulated()
{
	{
		lock_guard<mutex> lock( mImpl->mMutex );
		if( mImpl->mInitialized )
			return;
	}

	const uint64_t scanEpoch = mImpl->mNextScanEpoch.fetch_add( 1, memory_order_acq_rel );
	ScanResult scan = runScan();
	if( ! scan.mSucceeded )
		return;

	lock_guard<mutex> lock( mImpl->mMutex );
	if( mImpl->mInitialized )
		return;

	mergeScanLocked( scan, scanEpoch, /*updateExistingFormats=*/true );
	for( const auto &kv : mImpl->mDeviceTable ) {
		if( kv.second.mActive )
			mImpl->mLastEmittedActiveIds.emplace( kv.first, kv.second.mDeviceId );
	}
	mImpl->mLastEmittedDefaultOutputKey = mImpl->mCurrentDefaultOutputKey;
	mImpl->mLastEmittedDefaultInputKey = mImpl->mCurrentDefaultInputKey;
}

DeviceManagerCoreAudio::ScanResult DeviceManagerCoreAudio::runScan() const
{
	if( mImpl->mScanOverride )
		return mImpl->mScanOverride();

	return scanSystemDevices();
}

DeviceManagerCoreAudio::ScanResult DeviceManagerCoreAudio::scanSystemDevices()
{
	ScanResult result;

	vector<::AudioObjectID> deviceIds;
	// Retry once if the device list changed size between AudioObjectGetPropertyDataSize and AudioObjectGetPropertyData.
	bool gotDevices = tryGetAudioObjectPropertyVector<::AudioObjectID>( kAudioObjectSystemObject, kAudioHardwarePropertyDevices, &deviceIds );
	if( ! gotDevices )
		gotDevices = tryGetAudioObjectPropertyVector<::AudioObjectID>( kAudioObjectSystemObject, kAudioHardwarePropertyDevices, &deviceIds );
	if( ! gotDevices ) {
		result.mSucceeded = false;
		return result;
	}

	::AudioDeviceID defaultOutputId = kAudioObjectUnknown;
	::AudioDeviceID defaultInputId = kAudioObjectUnknown;
	const bool gotDefaultOut = tryGetAudioObjectProperty<::AudioDeviceID>( kAudioObjectSystemObject, getAudioObjectPropertyAddress( kAudioHardwarePropertyDefaultOutputDevice ), &defaultOutputId );
	const bool gotDefaultIn = tryGetAudioObjectProperty<::AudioDeviceID>( kAudioObjectSystemObject, getAudioObjectPropertyAddress( kAudioHardwarePropertyDefaultInputDevice ), &defaultInputId );
	if( ! gotDefaultOut && ! deviceIds.empty() ) {
		result.mHasDefaultOutput = false;
		defaultOutputId = kAudioObjectUnknown;
	}
	if( ! gotDefaultIn && ! deviceIds.empty() ) {
		result.mHasDefaultInput = false;
		defaultInputId = kAudioObjectUnknown;
	}

	for( ::AudioDeviceID deviceId : deviceIds ) {
		if( deviceId == kAudioObjectUnknown )
			continue;

		UInt32 isAlive = 1;
		if( tryGetAudioObjectProperty<UInt32>( deviceId, getAudioObjectPropertyAddress( kAudioDevicePropertyDeviceIsAlive ), &isAlive ) && isAlive == 0 )
			continue;

		string name = getAudioObjectPropertyString( deviceId, kAudioObjectPropertyName );
		string key = keyForDeviceId( deviceId );
		if( key.empty() )
			continue;
		string legacyKey = legacyKeyForDeviceId( deviceId );

		size_t numIn = 0;
		size_t numOut = 0;
		const bool gotIn = tryGetAudioObjectNumChannels( deviceId, true, &numIn );
		const bool gotOut = tryGetAudioObjectNumChannels( deviceId, false, &numOut );
		if( ! gotIn && ! gotOut )
			continue;

		Float64 sr = 0;
		UInt32 fpb = 0;
		tryGetAudioObjectProperty<Float64>( deviceId, getAudioObjectPropertyAddress( kAudioDevicePropertyNominalSampleRate ), &sr );
		tryGetAudioObjectProperty<UInt32>( deviceId, getAudioObjectPropertyAddress( kAudioDevicePropertyBufferFrameSize ), &fpb );

		ScannedDevice scanned;
		scanned.mDeviceId = deviceId;
		scanned.mKey = key;
		scanned.mLegacyKey = std::move( legacyKey );
		scanned.mName = std::move( name );
		scanned.mNumInputChannels = numIn;
		scanned.mNumOutputChannels = numOut;
		scanned.mSampleRate = static_cast<size_t>( sr );
		scanned.mFramesPerBlock = static_cast<size_t>( fpb );
		result.mDevices.push_back( std::move( scanned ) );

		if( deviceId == defaultOutputId && result.mDefaultOutputKey.empty() )
			result.mDefaultOutputKey = key;
		if( deviceId == defaultInputId && result.mDefaultInputKey.empty() )
			result.mDefaultInputKey = key;
	}

	return result;
}

void DeviceManagerCoreAudio::mergeScanLocked( const ScanResult &scan, uint64_t scanEpoch, bool updateExistingFormats )
{
	if( ! scan.mSucceeded )
		return;
	if( mImpl->mInitialized && scanEpoch < mImpl->mLastCommittedScanEpoch )
		return;
	mImpl->mLastCommittedScanEpoch = scanEpoch;

	set<string> seenKeys;
	vector<DeviceRef> activeList;
	activeList.reserve( scan.mDevices.size() );

	for( const auto &scanned : scan.mDevices ) {
		if( scanned.mKey.empty() )
			continue;
		if( ! seenKeys.insert( scanned.mKey ).second ) {
			CI_LOG_W( "multiple Devices with same key: " << scanned.mKey );
			continue;
		}

		auto it = mImpl->mDeviceTable.find( scanned.mKey );
		if( it == mImpl->mDeviceTable.end() ) {
			Impl::DeviceEntry entry;
			entry.mDevice = createDevice( scanned.mKey, scanned.mName );
			entry.mDeviceId = scanned.mDeviceId;
			entry.mLegacyKey = scanned.mLegacyKey;
			entry.mName = scanned.mName;
			entry.mNumInputChannels = scanned.mNumInputChannels;
			entry.mNumOutputChannels = scanned.mNumOutputChannels;
			entry.mSampleRate = scanned.mSampleRate;
			entry.mFramesPerBlock = scanned.mFramesPerBlock;
			entry.mActive = true;
			activeList.push_back( entry.mDevice );
			mImpl->mDeviceTable.emplace( scanned.mKey, std::move( entry ) );
		}
		else {
			auto &entry = it->second;
			const bool returned = ! entry.mActive;
			const bool idChanged = ( ! returned && entry.mDeviceId != scanned.mDeviceId );
			const bool formatChanged = ( entry.mSampleRate != scanned.mSampleRate || entry.mFramesPerBlock != scanned.mFramesPerBlock );
			entry.mDeviceId = scanned.mDeviceId;
			if( ! scanned.mLegacyKey.empty() )
				entry.mLegacyKey = scanned.mLegacyKey;
			if( ! scanned.mName.empty() )
				entry.mName = scanned.mName;
			entry.mNumInputChannels = scanned.mNumInputChannels;
			entry.mNumOutputChannels = scanned.mNumOutputChannels;
			if( returned || idChanged || updateExistingFormats ) {
				entry.mSampleRate = scanned.mSampleRate;
				entry.mFramesPerBlock = scanned.mFramesPerBlock;
			}
			entry.mActive = true;
			if( returned || idChanged || ( updateExistingFormats && formatChanged ) )
				clearCachedValues( entry.mDevice );
			activeList.push_back( entry.mDevice );
		}
	}

	for( auto &kv : mImpl->mDeviceTable ) {
		if( seenKeys.find( kv.first ) == seenKeys.end() ) {
			kv.second.mActive = false;
			kv.second.mDeviceId = kAudioObjectUnknown;
		}
	}

	if( scan.mHasDefaultOutput )
		mImpl->mCurrentDefaultOutputKey = ( seenKeys.count( scan.mDefaultOutputKey ) ? scan.mDefaultOutputKey : string() );
	else if( ! seenKeys.count( mImpl->mCurrentDefaultOutputKey ) )
		mImpl->mCurrentDefaultOutputKey.clear();

	if( scan.mHasDefaultInput )
		mImpl->mCurrentDefaultInputKey = ( seenKeys.count( scan.mDefaultInputKey ) ? scan.mDefaultInputKey : string() );
	else if( ! seenKeys.count( mImpl->mCurrentDefaultInputKey ) )
		mImpl->mCurrentDefaultInputKey.clear();

	if( mImpl->mSnapshots.empty() || mImpl->mSnapshots.back() != activeList )
		mImpl->mSnapshots.push_back( std::move( activeList ) );

	mImpl->mInitialized = true;
}

DeviceRef DeviceManagerCoreAudio::findDeviceByKey( const string &key )
{
	if( key.empty() )
		return DeviceRef();

	ensureDevicesPopulated();
	lock_guard<mutex> lock( mImpl->mMutex );
	auto it = mImpl->mDeviceTable.find( key );
	if( it != mImpl->mDeviceTable.end() && it->second.mActive )
		return it->second.mDevice;

	// Fallback for persisted legacy "NAME - [MODEL_UID | MANUFACTURER]" keys when the match is unambiguous.
	DeviceRef legacyMatch;
	for( const auto &kv : mImpl->mDeviceTable ) {
		if( kv.second.mActive && kv.second.mLegacyKey == key ) {
			if( legacyMatch )
				return DeviceRef();
			legacyMatch = kv.second.mDevice;
		}
	}
	return legacyMatch;
}

const vector<DeviceRef>& DeviceManagerCoreAudio::getDevices()
{
	tryAttachToApp();
	ensureDevicesPopulated();
	lock_guard<mutex> lock( mImpl->mMutex );
	return mImpl->mSnapshots.back();
}

bool DeviceManagerCoreAudio::isDeviceActive( const DeviceRef &device )
{
	if( ! device )
		return false;

	ensureDevicesPopulated();
	lock_guard<mutex> lock( mImpl->mMutex );
	auto it = mImpl->mDeviceTable.find( device->getKey() );
	return it != mImpl->mDeviceTable.end() && it->second.mActive;
}

DeviceRef DeviceManagerCoreAudio::getDefaultOutput()
{
	tryAttachToApp();
	ensureDevicesPopulated();

	if( mImpl->mScanOverride ) {
		lock_guard<mutex> lock( mImpl->mMutex );
		auto it = mImpl->mDeviceTable.find( mImpl->mCurrentDefaultOutputKey );
		if( it != mImpl->mDeviceTable.end() && it->second.mActive )
			return it->second.mDevice;
		return DeviceRef();
	}

	::AudioDeviceID defaultOutputId = kAudioObjectUnknown;
	if( ! tryGetAudioObjectProperty<::AudioDeviceID>( kAudioObjectSystemObject, getAudioObjectPropertyAddress( kAudioHardwarePropertyDefaultOutputDevice ), &defaultOutputId ) ) {
		// Transient HAL read failure: fall back to the last known active default instead of suspending following nodes.
		lock_guard<mutex> lock( mImpl->mMutex );
		auto it = mImpl->mDeviceTable.find( mImpl->mCurrentDefaultOutputKey );
		return ( it != mImpl->mDeviceTable.end() && it->second.mActive ) ? it->second.mDevice : DeviceRef();
	}
	if( defaultOutputId == kAudioObjectUnknown )
		return DeviceRef();

	string key = keyForDeviceId( defaultOutputId );
	if( key.empty() )
		return DeviceRef();

	{
		lock_guard<mutex> lock( mImpl->mMutex );
		auto it = mImpl->mDeviceTable.find( key );
		if( it != mImpl->mDeviceTable.end() && it->second.mActive && it->second.mDeviceId == defaultOutputId )
			return it->second.mDevice;
	}

	const uint64_t scanEpoch = mImpl->mNextScanEpoch.fetch_add( 1, memory_order_acq_rel );
	ScanResult scan = runScan();
	lock_guard<mutex> lock( mImpl->mMutex );
	mergeScanLocked( scan, scanEpoch, /*updateExistingFormats=*/false );
	auto it = mImpl->mDeviceTable.find( key );
	if( it != mImpl->mDeviceTable.end() && it->second.mActive )
		return it->second.mDevice;

	return DeviceRef();
}

DeviceRef DeviceManagerCoreAudio::getDefaultInput()
{
	tryAttachToApp();
	ensureDevicesPopulated();

	if( mImpl->mScanOverride ) {
		lock_guard<mutex> lock( mImpl->mMutex );
		auto it = mImpl->mDeviceTable.find( mImpl->mCurrentDefaultInputKey );
		if( it != mImpl->mDeviceTable.end() && it->second.mActive )
			return it->second.mDevice;
		return DeviceRef();
	}

	::AudioDeviceID defaultInputId = kAudioObjectUnknown;
	if( ! tryGetAudioObjectProperty<::AudioDeviceID>( kAudioObjectSystemObject, getAudioObjectPropertyAddress( kAudioHardwarePropertyDefaultInputDevice ), &defaultInputId ) ) {
		// Transient HAL read failure: fall back to the last known active default instead of suspending following nodes.
		lock_guard<mutex> lock( mImpl->mMutex );
		auto it = mImpl->mDeviceTable.find( mImpl->mCurrentDefaultInputKey );
		return ( it != mImpl->mDeviceTable.end() && it->second.mActive ) ? it->second.mDevice : DeviceRef();
	}
	if( defaultInputId == kAudioObjectUnknown )
		return DeviceRef();

	string key = keyForDeviceId( defaultInputId );
	if( key.empty() )
		return DeviceRef();

	{
		lock_guard<mutex> lock( mImpl->mMutex );
		auto it = mImpl->mDeviceTable.find( key );
		if( it != mImpl->mDeviceTable.end() && it->second.mActive && it->second.mDeviceId == defaultInputId )
			return it->second.mDevice;
	}

	const uint64_t scanEpoch = mImpl->mNextScanEpoch.fetch_add( 1, memory_order_acq_rel );
	ScanResult scan = runScan();
	lock_guard<mutex> lock( mImpl->mMutex );
	mergeScanLocked( scan, scanEpoch, /*updateExistingFormats=*/false );
	auto it = mImpl->mDeviceTable.find( key );
	if( it != mImpl->mDeviceTable.end() && it->second.mActive )
		return it->second.mDevice;

	return DeviceRef();
}

uint64_t DeviceManagerCoreAudio::getDeviceIncarnation( const DeviceRef &device )
{
	if( ! device )
		return 0;

	lock_guard<mutex> lock( mImpl->mMutex );
	auto it = mImpl->mDeviceTable.find( device->getKey() );
	if( it == mImpl->mDeviceTable.end() || ! it->second.mActive )
		return 0;
	return makeIncarnation( mImpl->mServiceGeneration.load( memory_order_acquire ), it->second.mDeviceId );
}

bool DeviceManagerCoreAudio::isDeviceIncarnationCurrent( const DeviceRef &device, uint64_t incarnation )
{
	if( ! device || incarnation == 0 )
		return false;

	return getDeviceIncarnation( device ) == incarnation;
}

string DeviceManagerCoreAudio::getName( const DeviceRef &device )
{
	if( ! device )
		return string();

	::AudioDeviceID deviceId = kAudioObjectUnknown;
	string cached;
	{
		lock_guard<mutex> lock( mImpl->mMutex );
		auto it = mImpl->mDeviceTable.find( device->getKey() );
		if( it == mImpl->mDeviceTable.end() )
			return string();
		cached = it->second.mName;
		if( ! it->second.mActive || mImpl->mScanOverride )
			return cached;
		deviceId = it->second.mDeviceId;
	}

	string live = getAudioObjectPropertyString( deviceId, kAudioObjectPropertyName );
	return live.empty() ? cached : live;
}

size_t DeviceManagerCoreAudio::getNumInputChannels( const DeviceRef &device )
{
	if( ! device )
		return 0;

	::AudioDeviceID deviceId = kAudioObjectUnknown;
	size_t cached = 0;
	{
		lock_guard<mutex> lock( mImpl->mMutex );
		auto it = mImpl->mDeviceTable.find( device->getKey() );
		if( it == mImpl->mDeviceTable.end() )
			return 0;
		cached = it->second.mNumInputChannels;
		if( ! it->second.mActive || mImpl->mScanOverride )
			return cached;
		deviceId = it->second.mDeviceId;
	}

	size_t live = 0;
	return tryGetAudioObjectNumChannels( deviceId, true, &live ) ? live : cached;
}

size_t DeviceManagerCoreAudio::getNumOutputChannels( const DeviceRef &device )
{
	if( ! device )
		return 0;

	::AudioDeviceID deviceId = kAudioObjectUnknown;
	size_t cached = 0;
	{
		lock_guard<mutex> lock( mImpl->mMutex );
		auto it = mImpl->mDeviceTable.find( device->getKey() );
		if( it == mImpl->mDeviceTable.end() )
			return 0;
		cached = it->second.mNumOutputChannels;
		if( ! it->second.mActive || mImpl->mScanOverride )
			return cached;
		deviceId = it->second.mDeviceId;
	}

	size_t live = 0;
	return tryGetAudioObjectNumChannels( deviceId, false, &live ) ? live : cached;
}

size_t DeviceManagerCoreAudio::getSampleRate( const DeviceRef &device )
{
	if( ! device )
		return 0;

	::AudioDeviceID deviceId = kAudioObjectUnknown;
	size_t cached = 0;
	{
		lock_guard<mutex> lock( mImpl->mMutex );
		auto it = mImpl->mDeviceTable.find( device->getKey() );
		if( it == mImpl->mDeviceTable.end() )
			return 0;
		cached = it->second.mSampleRate;
		if( ! it->second.mActive || mImpl->mScanOverride )
			return cached;
		deviceId = it->second.mDeviceId;
	}

	Float64 result = 0;
	if( tryGetAudioObjectProperty<Float64>( deviceId, getAudioObjectPropertyAddress( kAudioDevicePropertyNominalSampleRate ), &result ) )
		return static_cast<size_t>( result );

	return cached;
}

void DeviceManagerCoreAudio::setSampleRate( const DeviceRef &device, size_t sampleRate )
{
	if( ! device )
		return;

	::AudioDeviceID deviceId = kAudioObjectUnknown;
	uint64_t incarnation = 0;
	bool hasScanOverride = false;
	{
		lock_guard<mutex> lock( mImpl->mMutex );
		hasScanOverride = static_cast<bool>( mImpl->mScanOverride );
		auto it = mImpl->mDeviceTable.find( device->getKey() );
		if( it != mImpl->mDeviceTable.end() && it->second.mActive ) {
			deviceId = it->second.mDeviceId;
			incarnation = makeIncarnation( mImpl->mServiceGeneration.load( memory_order_acquire ), deviceId );
		}
	}

	if( deviceId == kAudioObjectUnknown || hasScanOverride ) {
		enqueueFormatChange( device, /*emitWillChange=*/false, /*isUserCompletion=*/true );
		return;
	}

	Float64 currentSr = 0;
	if( tryGetAudioObjectProperty<Float64>( deviceId, getAudioObjectPropertyAddress( kAudioDevicePropertyNominalSampleRate ), &currentSr ) && static_cast<size_t>( currentSr ) == sampleRate ) {
		enqueueFormatChange( device, /*emitWillChange=*/false, /*isUserCompletion=*/true );
		return;
	}

	// If the device can't be set to this sampleRate, leave it alone and enqueue completion so Device::updateFormat() doesn't strand listeners.
	if( ! isSampleRateSupported( deviceId, sampleRate ) ) {
		enqueueFormatChange( device, /*emitWillChange=*/false, /*isUserCompletion=*/true );
		return;
	}

	bool hasListener = false;
	{
		lock_guard<mutex> listenerLock( mImpl->mListenerMutex );
		hasListener = hasListenerCoverageLocked( deviceId, kFormatPropSampleRate );
	}

	const string key = device->getKey();
	if( hasListener ) {
		lock_guard<mutex> lock( mImpl->mState->mDispatchMutex );
		auto &pending = mImpl->mState->mPendingUserFormatMask[key];
		if( pending.mIncarnation != incarnation ) {
			pending.mIncarnation = incarnation;
			pending.mMask = 0;
		}
		pending.mMask |= kFormatPropSampleRate;
	}

	::AudioObjectPropertyAddress property = getAudioObjectPropertyAddress( kAudioDevicePropertyNominalSampleRate );
	Float64 data = static_cast<Float64>( sampleRate );
	const bool wrote = trySetAudioObjectProperty( deviceId, property, data );
	if( ! hasListener || ! wrote ) {
		if( hasListener ) {
			lock_guard<mutex> lock( mImpl->mState->mDispatchMutex );
			auto it = mImpl->mState->mPendingUserFormatMask.find( key );
			if( it != mImpl->mState->mPendingUserFormatMask.end() ) {
				it->second.mMask &= ~kFormatPropSampleRate;
				if( it->second.mMask == 0 )
					mImpl->mState->mPendingUserFormatMask.erase( it );
			}
		}
		enqueueFormatChange( device, /*emitWillChange=*/false, /*isUserCompletion=*/true );
	}
}

size_t DeviceManagerCoreAudio::getFramesPerBlock( const DeviceRef &device )
{
	if( ! device )
		return 0;

	::AudioDeviceID deviceId = kAudioObjectUnknown;
	size_t cached = 0;
	{
		lock_guard<mutex> lock( mImpl->mMutex );
		auto it = mImpl->mDeviceTable.find( device->getKey() );
		if( it == mImpl->mDeviceTable.end() )
			return 0;
		cached = it->second.mFramesPerBlock;
		if( ! it->second.mActive || mImpl->mScanOverride )
			return cached;
		deviceId = it->second.mDeviceId;
	}

	UInt32 result = 0;
	if( tryGetAudioObjectProperty<UInt32>( deviceId, getAudioObjectPropertyAddress( kAudioDevicePropertyBufferFrameSize ), &result ) )
		return static_cast<size_t>( result );

	return cached;
}

void DeviceManagerCoreAudio::setFramesPerBlock( const DeviceRef &device, size_t framesPerBlock )
{
	if( ! device )
		return;

	::AudioDeviceID deviceId = kAudioObjectUnknown;
	uint64_t incarnation = 0;
	bool hasScanOverride = false;
	{
		lock_guard<mutex> lock( mImpl->mMutex );
		hasScanOverride = static_cast<bool>( mImpl->mScanOverride );
		auto it = mImpl->mDeviceTable.find( device->getKey() );
		if( it != mImpl->mDeviceTable.end() && it->second.mActive ) {
			deviceId = it->second.mDeviceId;
			incarnation = makeIncarnation( mImpl->mServiceGeneration.load( memory_order_acquire ), deviceId );
		}
	}

	if( deviceId == kAudioObjectUnknown || hasScanOverride ) {
		enqueueFormatChange( device, /*emitWillChange=*/false, /*isUserCompletion=*/true );
		return;
	}

	auto range = getAcceptableFramesPerBlockRange( deviceId );
	if( range.second > 0 && ( framesPerBlock < range.first || framesPerBlock > range.second ) )
		throw AudioDeviceExc( "Invalid frames per block." );

	UInt32 currentFpb = 0;
	if( tryGetAudioObjectProperty<UInt32>( deviceId, getAudioObjectPropertyAddress( kAudioDevicePropertyBufferFrameSize ), &currentFpb ) && static_cast<size_t>( currentFpb ) == framesPerBlock ) {
		enqueueFormatChange( device, /*emitWillChange=*/false, /*isUserCompletion=*/true );
		return;
	}

	bool hasListener = false;
	{
		lock_guard<mutex> listenerLock( mImpl->mListenerMutex );
		hasListener = hasListenerCoverageLocked( deviceId, kFormatPropFramesPerBlock );
	}

	const string key = device->getKey();
	if( hasListener ) {
		lock_guard<mutex> lock( mImpl->mState->mDispatchMutex );
		auto &pending = mImpl->mState->mPendingUserFormatMask[key];
		if( pending.mIncarnation != incarnation ) {
			pending.mIncarnation = incarnation;
			pending.mMask = 0;
		}
		pending.mMask |= kFormatPropFramesPerBlock;
	}

	::AudioObjectPropertyAddress property = getAudioObjectPropertyAddress( kAudioDevicePropertyBufferFrameSize );
	UInt32 data = static_cast<UInt32>( framesPerBlock );
	const bool wrote = trySetAudioObjectProperty( deviceId, property, data );
	if( ! hasListener || ! wrote ) {
		if( hasListener ) {
			lock_guard<mutex> lock( mImpl->mState->mDispatchMutex );
			auto it = mImpl->mState->mPendingUserFormatMask.find( key );
			if( it != mImpl->mState->mPendingUserFormatMask.end() ) {
				it->second.mMask &= ~kFormatPropFramesPerBlock;
				if( it->second.mMask == 0 )
					mImpl->mState->mPendingUserFormatMask.erase( it );
			}
		}
		enqueueFormatChange( device, /*emitWillChange=*/false, /*isUserCompletion=*/true );
	}
}

void DeviceManagerCoreAudio::setCurrentOutputDevice( const DeviceRef &device, ::AudioComponentInstance componentInstance, uint64_t *outIncarnation )
{
	DeviceRef prevDevice;
	::AudioDeviceID prevId = kAudioObjectUnknown;
	{
		lock_guard<mutex> lock( mImpl->mListenerMutex );
		prevDevice = mImpl->mCurrentOutputDevice;
		prevId = mImpl->mCurrentOutputDeviceId;
		setCurrentDeviceImpl( device, mImpl->mCurrentOutputDevice, mImpl->mCurrentOutputDeviceId, componentInstance, true, outIncarnation );
	}
	resolveUncoveredPendingUserFormat( prevDevice, prevId );
}

void DeviceManagerCoreAudio::setCurrentInputDevice( const DeviceRef &device, ::AudioComponentInstance componentInstance, uint64_t *outIncarnation )
{
	DeviceRef prevDevice;
	::AudioDeviceID prevId = kAudioObjectUnknown;
	{
		lock_guard<mutex> lock( mImpl->mListenerMutex );
		prevDevice = mImpl->mCurrentInputDevice;
		prevId = mImpl->mCurrentInputDeviceId;
		setCurrentDeviceImpl( device, mImpl->mCurrentInputDevice, mImpl->mCurrentInputDeviceId, componentInstance, false, outIncarnation );
	}
	resolveUncoveredPendingUserFormat( prevDevice, prevId );
}

void DeviceManagerCoreAudio::clearCurrentInputDevice()
{
	DeviceRef prevDevice;
	::AudioDeviceID prevId = kAudioObjectUnknown;
	{
		lock_guard<mutex> lock( mImpl->mListenerMutex );
		prevDevice = std::move( mImpl->mCurrentInputDevice );
		prevId = mImpl->mCurrentInputDeviceId;
		if( prevId != kAudioObjectUnknown ) {
			unregisterPropertyListeners( prevId, false );
			if( prevId == mImpl->mCurrentOutputDeviceId && mImpl->mCurrentOutputDevice && ! mImpl->mOutputDeviceListenerBlock )
				registerPropertyListeners( mImpl->mCurrentOutputDevice, prevId, true );
		}
		mImpl->mCurrentInputDeviceId = kAudioObjectUnknown;
	}
	resolveUncoveredPendingUserFormat( prevDevice, prevId );
}

// ----------------------------------------------------------------------------------------------------
// MARK: - Private
// ----------------------------------------------------------------------------------------------------

void DeviceManagerCoreAudio::registerSystemListeners()
{
	lock_guard<mutex> lock( mImpl->mListenerMutex );
	if( ! mImpl->mListenerQueue || mImpl->mSystemListenerBlock )
		return;

	weak_ptr<SharedState> weakState = mImpl->mState;
	::AudioObjectPropertyListenerBlock listenerBlock = ^( UInt32 inNumberAddresses, const ::AudioObjectPropertyAddress *inAddresses ) {
		auto state = weakState.lock();
		if( ! state )
			return;
		bool serviceRestarted = false;
		if( inAddresses ) {
			for( UInt32 i = 0; i < inNumberAddresses; i++ ) {
				if( inAddresses[i].mSelector == kAudioHardwarePropertyServiceRestarted )
					serviceRestarted = true;
			}
		}
		Impl::markSystemChange( state, serviceRestarted );
	};

	::AudioObjectPropertyListenerBlock copiedBlock = Block_copy( listenerBlock );
	const ::AudioObjectPropertySelector selectors[] = {
		kAudioHardwarePropertyDevices,
		kAudioHardwarePropertyDefaultOutputDevice,
		kAudioHardwarePropertyDefaultInputDevice,
		kAudioHardwarePropertyServiceRestarted
	};

	bool anyAdded = false;
	for( ::AudioObjectPropertySelector selector : selectors ) {
		::AudioObjectPropertyAddress addr = getAudioObjectPropertyAddress( selector );
		OSStatus status = ::AudioObjectAddPropertyListenerBlock( kAudioObjectSystemObject, &addr, mImpl->mListenerQueue, copiedBlock );
		if( status == noErr )
			anyAdded = true;
		else
			CI_LOG_W( "AudioObjectAddPropertyListenerBlock failed on system object (selector=" << selector << ", status=" << status << ")" );
	}

	if( anyAdded )
		mImpl->mSystemListenerBlock = copiedBlock;
	else
		Block_release( copiedBlock );
}

void DeviceManagerCoreAudio::unregisterSystemListeners()
{
	lock_guard<mutex> lock( mImpl->mListenerMutex );
	if( ! mImpl->mSystemListenerBlock )
		return;

	const ::AudioObjectPropertySelector selectors[] = {
		kAudioHardwarePropertyDevices,
		kAudioHardwarePropertyDefaultOutputDevice,
		kAudioHardwarePropertyDefaultInputDevice,
		kAudioHardwarePropertyServiceRestarted
	};

	for( ::AudioObjectPropertySelector selector : selectors ) {
		::AudioObjectPropertyAddress addr = getAudioObjectPropertyAddress( selector );
		removePropertyListenerQuietly( kAudioObjectSystemObject, addr, mImpl->mListenerQueue, mImpl->mSystemListenerBlock );
	}

	Block_release( mImpl->mSystemListenerBlock );
	mImpl->mSystemListenerBlock = nullptr;
}

bool DeviceManagerCoreAudio::hasListenerCoverageLocked( ::AudioDeviceID deviceId, uint32_t propBit ) const
{
	if( deviceId == kAudioObjectUnknown )
		return false;
	if( mImpl->mCurrentOutputDeviceId == deviceId && mImpl->mOutputDeviceListenerBlock && ( mImpl->mOutputListenerMask & propBit ) )
		return true;
	if( mImpl->mCurrentInputDeviceId == deviceId && mImpl->mInputDeviceListenerBlock && ( mImpl->mInputListenerMask & propBit ) )
		return true;
	return false;
}

void DeviceManagerCoreAudio::resolveUncoveredPendingUserFormat( const DeviceRef &device, ::AudioDeviceID deviceId )
{
	if( ! device || deviceId == kAudioObjectUnknown )
		return;

	uint32_t coveredMask = 0;
	{
		lock_guard<mutex> listenerLock( mImpl->mListenerMutex );
		if( hasListenerCoverageLocked( deviceId, kFormatPropSampleRate ) )
			coveredMask |= kFormatPropSampleRate;
		if( hasListenerCoverageLocked( deviceId, kFormatPropFramesPerBlock ) )
			coveredMask |= kFormatPropFramesPerBlock;
	}

	bool needsCompletion = false;
	{
		lock_guard<mutex> dispatchLock( mImpl->mState->mDispatchMutex );
		auto it = mImpl->mState->mPendingUserFormatMask.find( device->getKey() );
		if( it != mImpl->mState->mPendingUserFormatMask.end() ) {
			const uint32_t uncovered = it->second.mMask & ~coveredMask;
			if( uncovered != 0 ) {
				it->second.mMask &= coveredMask;
				if( it->second.mMask == 0 )
					mImpl->mState->mPendingUserFormatMask.erase( it );
				needsCompletion = true;
			}
		}
	}

	if( needsCompletion )
		enqueueFormatChange( device, /*emitWillChange=*/false, /*isUserCompletion=*/true );
}

void DeviceManagerCoreAudio::setCurrentDeviceImpl( const DeviceRef &device, DeviceRef &current, ::AudioDeviceID &currentDeviceId, ::AudioComponentInstance componentInstance, bool isOutput, uint64_t *outIncarnation )
{
	if( outIncarnation )
		*outIncarnation = 0;
	if( ! device )
		throw AudioDeviceExc( "Empty DeviceRef." );

	::AudioDeviceID deviceId = kAudioObjectUnknown;
	uint64_t serviceGen = 0;
	{
		lock_guard<mutex> lock( mImpl->mMutex );
		auto it = mImpl->mDeviceTable.find( device->getKey() );
		if( it != mImpl->mDeviceTable.end() && it->second.mActive ) {
			deviceId = it->second.mDeviceId;
			serviceGen = mImpl->mServiceGeneration.load( memory_order_acquire );
		}
	}

	if( deviceId == kAudioObjectUnknown )
		throw AudioDeviceExc( string( "Audio device is not active: " ) + device->getKey() );

	OSStatus status = ::AudioUnitSetProperty( componentInstance, kAudioOutputUnitProperty_CurrentDevice, kAudioUnitScope_Global, 0, &deviceId, sizeof( deviceId ) );
	if( status != noErr )
		throw AudioDeviceExc( string( "Failed to set current CoreAudio device (status=" ) + to_string( status ) + ")." );

	if( outIncarnation )
		*outIncarnation = makeIncarnation( serviceGen, deviceId );

	if( device != current || deviceId != currentDeviceId ) {
		const ::AudioDeviceID prevDeviceId = currentDeviceId;
		const ::AudioDeviceID otherDeviceId = ( isOutput ? mImpl->mCurrentInputDeviceId : mImpl->mCurrentOutputDeviceId );
		const DeviceRef otherDevice = ( isOutput ? mImpl->mCurrentInputDevice : mImpl->mCurrentOutputDevice );
		if( prevDeviceId != kAudioObjectUnknown ) {
			unregisterPropertyListeners( prevDeviceId, isOutput );
			// If the other direction shares prevDeviceId and now lacks a listener block, install one for it.
			if( prevDeviceId == otherDeviceId && otherDevice && ! ( isOutput ? mImpl->mInputDeviceListenerBlock : mImpl->mOutputDeviceListenerBlock ) )
				registerPropertyListeners( otherDevice, otherDeviceId, ! isOutput );
		}

		// Avoid installing a duplicate listener block when input and output share the same duplex AudioDeviceID.
		if( deviceId != otherDeviceId || ! ( isOutput ? mImpl->mInputDeviceListenerBlock : mImpl->mOutputDeviceListenerBlock ) )
			registerPropertyListeners( device, deviceId, isOutput );

		current = device;
		currentDeviceId = deviceId;
	}
}

void DeviceManagerCoreAudio::registerPropertyListeners( const DeviceRef &device, ::AudioDeviceID deviceId, bool isOutput )
{
	if( ! mImpl->mListenerQueue || deviceId == kAudioObjectUnknown )
		return;

	weak_ptr<SharedState> weakState = mImpl->mState;
	weak_ptr<Device> weakDevice = device;

	::AudioObjectPropertyListenerBlock listenerBlock = ^( UInt32 inNumberAddresses, const ::AudioObjectPropertyAddress inAddresses[] ) {
		auto state = weakState.lock();
		if( ! state || state->mShuttingDown.load( memory_order_acquire ) )
			return;

		uint32_t firedMask = 0;
		bool aliveChanged = false;
		for( UInt32 i = 0; i < inNumberAddresses; i++ ) {
			const ::AudioObjectPropertySelector selector = inAddresses[i].mSelector;
			if( selector == kAudioDevicePropertyNominalSampleRate )
				firedMask |= kFormatPropSampleRate;
			else if( selector == kAudioDevicePropertyBufferFrameSize )
				firedMask |= kFormatPropFramesPerBlock;
			else if( selector == kAudioDevicePropertyDeviceIsAlive )
				aliveChanged = true;
		}

		if( aliveChanged )
			Impl::markSystemChange( state );
		if( firedMask )
			Impl::classifyAndMarkFormatChange( state, weakDevice, firedMask );
	};

	::AudioObjectPropertyListenerBlock copiedBlock = Block_copy( listenerBlock );

	::AudioObjectPropertyAddress samplerateAddress = getAudioObjectPropertyAddress( kAudioDevicePropertyNominalSampleRate );
	OSStatus srStatus = ::AudioObjectAddPropertyListenerBlock( deviceId, &samplerateAddress, mImpl->mListenerQueue, copiedBlock );
	if( srStatus != noErr )
		CI_LOG_W( "Failed to register sample rate listener for device " << deviceId << " (status=" << srStatus << ")" );

	::AudioObjectPropertyAddress frameSizeAddress = getAudioObjectPropertyAddress( kAudioDevicePropertyBufferFrameSize );
	OSStatus fpbStatus = ::AudioObjectAddPropertyListenerBlock( deviceId, &frameSizeAddress, mImpl->mListenerQueue, copiedBlock );
	if( fpbStatus != noErr )
		CI_LOG_W( "Failed to register buffer frame size listener for device " << deviceId << " (status=" << fpbStatus << ")" );

	::AudioObjectPropertyAddress aliveAddress = getAudioObjectPropertyAddress( kAudioDevicePropertyDeviceIsAlive );
	OSStatus aliveStatus = ::AudioObjectAddPropertyListenerBlock( deviceId, &aliveAddress, mImpl->mListenerQueue, copiedBlock );
	if( aliveStatus != noErr )
		CI_LOG_W( "Failed to register device-alive listener for device " << deviceId << " (status=" << aliveStatus << ")" );

	if( srStatus == noErr || fpbStatus == noErr || aliveStatus == noErr ) {
		const uint32_t mask = ( srStatus == noErr ? kFormatPropSampleRate : 0u ) | ( fpbStatus == noErr ? kFormatPropFramesPerBlock : 0u );
		if( isOutput ) {
			mImpl->mOutputDeviceListenerBlock = copiedBlock;
			mImpl->mOutputListenerMask = mask;
		}
		else {
			mImpl->mInputDeviceListenerBlock = copiedBlock;
			mImpl->mInputListenerMask = mask;
		}
	}
	else {
		Block_release( copiedBlock );
	}
}

void DeviceManagerCoreAudio::unregisterPropertyListeners( ::AudioDeviceID deviceId, bool isOutput )
{
	::AudioObjectPropertyListenerBlock &listenerBlock = ( isOutput ? mImpl->mOutputDeviceListenerBlock : mImpl->mInputDeviceListenerBlock );
	uint32_t &listenerMask = ( isOutput ? mImpl->mOutputListenerMask : mImpl->mInputListenerMask );
	listenerMask = 0;
	if( ! listenerBlock )
		return;

	::AudioObjectPropertyAddress samplerateAddress = getAudioObjectPropertyAddress( kAudioDevicePropertyNominalSampleRate );
	removePropertyListenerQuietly( deviceId, samplerateAddress, mImpl->mListenerQueue, listenerBlock );

	::AudioObjectPropertyAddress frameSizeAddress = getAudioObjectPropertyAddress( kAudioDevicePropertyBufferFrameSize );
	removePropertyListenerQuietly( deviceId, frameSizeAddress, mImpl->mListenerQueue, listenerBlock );

	::AudioObjectPropertyAddress aliveAddress = getAudioObjectPropertyAddress( kAudioDevicePropertyDeviceIsAlive );
	removePropertyListenerQuietly( deviceId, aliveAddress, mImpl->mListenerQueue, listenerBlock );

	Block_release( listenerBlock );
	listenerBlock = nullptr;
}

bool DeviceManagerCoreAudio::hasPendingDispatch() const
{
	auto state = mImpl->mState;
	lock_guard<mutex> lock( state->mDispatchMutex );
	return state->mPendingRescan || ! state->mPendingFormatChanges.empty();
}

void DeviceManagerCoreAudio::enqueueSystemChange( bool serviceRestarted )
{
	Impl::markSystemChange( mImpl->mState, serviceRestarted );
}

void DeviceManagerCoreAudio::enqueueFormatChange( const DeviceRef &device, bool emitWillChange, bool isUserCompletion )
{
	Impl::markFormatChange( mImpl->mState, device, emitWillChange, isUserCompletion );
}

void DeviceManagerCoreAudio::handlePropertyFormatCallback( const DeviceRef &device, uint32_t firedMask )
{
	Impl::classifyAndMarkFormatChange( mImpl->mState, device, firedMask );
}

void DeviceManagerCoreAudio::markPendingUserFormat( const DeviceRef &device, uint32_t propMask )
{
	if( ! device || ! propMask )
		return;
	const uint64_t inc = getDeviceIncarnation( device );
	lock_guard<mutex> lock( mImpl->mState->mDispatchMutex );
	auto &pending = mImpl->mState->mPendingUserFormatMask[device->getKey()];
	pending.mIncarnation = inc;
	pending.mMask |= propMask;
}

bool DeviceManagerCoreAudio::isSampleRateSupported( ::AudioDeviceID deviceId, size_t sampleRate )
{
	const auto ranges = getAudioObjectPropertyVector<::AudioValueRange>( deviceId, kAudioDevicePropertyAvailableNominalSampleRates );
	const double target = static_cast<double>( sampleRate );
	for( const auto &r : ranges ) {
		if( target >= r.mMinimum - 0.5 && target <= r.mMaximum + 0.5 )
			return true;
	}
	return false;
}

pair<size_t, size_t> DeviceManagerCoreAudio::getAcceptableFramesPerBlockRange( ::AudioDeviceID deviceId )
{
	::AudioObjectPropertyAddress property = getAudioObjectPropertyAddress( kAudioDevicePropertyBufferFrameSizeRange );
	::AudioValueRange fpbRange{};
	if( ! tryGetAudioObjectProperty<::AudioValueRange>( deviceId, property, &fpbRange ) )
		return make_pair( size_t( 0 ), size_t( 0 ) );

	return make_pair( static_cast<size_t>( fpbRange.mMinimum ), static_cast<size_t>( fpbRange.mMaximum ) );
}

string DeviceManagerCoreAudio::legacyKeyForDeviceId( ::AudioDeviceID deviceId )
{
	string name = getAudioObjectPropertyString( deviceId, kAudioObjectPropertyName );
	if( name.empty() )
		return string();

	string key = getAudioObjectPropertyString( deviceId, kAudioDevicePropertyModelUID );
	if( key.empty() )
		key = getAudioObjectPropertyString( deviceId, kAudioObjectPropertyManufacturer );

	return name + " - " + key;
}

string DeviceManagerCoreAudio::keyForDeviceId( ::AudioDeviceID deviceId )
{
	// Prefer persistent per-device UID so two identical USB interfaces never collide; fall back to legacy key if unavailable.
	string uid = getAudioObjectPropertyString( deviceId, kAudioDevicePropertyDeviceUID );
	if( ! uid.empty() )
		return uid;

	return legacyKeyForDeviceId( deviceId );
}

} } } // namespace cinder::audio::cocoa
