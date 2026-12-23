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

#include "cinder/audio/Context.h"
#include "cinder/audio/Device.h"
#include "cinder/Log.h"

#if defined( CINDER_COCOA )
	#if defined( CINDER_MAC )
		#include "cinder/audio/cocoa/DeviceManagerCoreAudio.h"
	#else
		#include "cinder/audio/cocoa/DeviceManagerAudioSession.h"
	#endif
#elif defined( CINDER_MSW )
	#include "cinder/audio/msw/DeviceManagerWasapi.h"
#endif

#include <sstream>

using namespace std;

namespace cinder { namespace audio {

// ----------------------------------------------------------------------------------------------------
// Device
// ----------------------------------------------------------------------------------------------------

DeviceRef Device::getDefaultOutput()
{
	return Context::deviceManager()->getDefaultOutput();
}

DeviceRef Device::getDefaultInput()
{
	return Context::deviceManager()->getDefaultInput();
}

DeviceRef Device::findOutputByName( const std::string &name )
{
	return Context::deviceManager()->findDeviceByName( name, true, false );
}

DeviceRef Device::findInputByName( const std::string &name )
{
	return Context::deviceManager()->findDeviceByName( name, false, true );
}

DeviceRef Device::findDeviceByName( const string &name )
{
	return Context::deviceManager()->findDeviceByName( name, false, false );
}

DeviceRef Device::findDeviceByKey( const string &key )
{
	return Context::deviceManager()->findDeviceByKey( key );
}

const vector<DeviceRef>& Device::getDevices()
{
	return Context::deviceManager()->getDevices();
}

vector<DeviceRef> Device::getOutputDevices()
{
	vector<DeviceRef> result;
	for( const auto &dev : getDevices() ) {
		if( dev->getNumOutputChannels() > 0 )
			result.push_back( dev );
	}

	return result;
}

vector<DeviceRef> Device::getInputDevices()
{
	vector<DeviceRef> result;
	for( const auto &dev : getDevices() ) {
		if( dev->getNumInputChannels() > 0 )
			result.push_back( dev );
	}

	return result;
}

const string& Device::getName()
{
	if( mName.empty() )
		mName = Context::deviceManager()->getName( shared_from_this() );

	return mName;
}

const string& Device::getKey()
{
	return mKey;
}

size_t Device::getNumInputChannels()
{
	return Context::deviceManager()->getNumInputChannels( shared_from_this() );
}

size_t Device::getNumOutputChannels()
{
	return Context::deviceManager()->getNumOutputChannels( shared_from_this() );
}

namespace {

inline void invalidatePackedCache( std::atomic<uint64_t> &packed )
{
	uint64_t cur = packed.load( std::memory_order_relaxed );
	for( ;; ) {
		uint64_t nextGen = ( ( cur >> 32 ) + 1ull ) & 0xFFFFFFFFull;
		uint64_t next = nextGen << 32;
		if( packed.compare_exchange_weak( cur, next, std::memory_order_acq_rel, std::memory_order_relaxed ) )
			break;
	}
}

} // anonymous namespace

size_t Device::getSampleRate()
{
	uint64_t cur = mSampleRatePacked.load( std::memory_order_acquire );
	uint32_t sr = static_cast<uint32_t>( cur & 0xFFFFFFFFull );
	if( ! sr ) {
		size_t queried = Context::deviceManager()->getSampleRate( shared_from_this() );
		if( queried > 0 && queried <= 0xFFFFFFFFull ) {
			uint64_t next = ( cur & 0xFFFFFFFF00000000ull ) | static_cast<uint64_t>( queried );
			mSampleRatePacked.compare_exchange_strong( cur, next, std::memory_order_release, std::memory_order_relaxed );
		}
		return queried;
	}

	return static_cast<size_t>( sr );
}

size_t Device::getFramesPerBlock()
{
	uint64_t cur = mFramesPerBlockPacked.load( std::memory_order_acquire );
	uint32_t fpb = static_cast<uint32_t>( cur & 0xFFFFFFFFull );
	if( ! fpb ) {
		size_t queried = Context::deviceManager()->getFramesPerBlock( shared_from_this() );
		if( queried > 0 && queried <= 0xFFFFFFFFull ) {
			uint64_t next = ( cur & 0xFFFFFFFF00000000ull ) | static_cast<uint64_t>( queried );
			mFramesPerBlockPacked.compare_exchange_strong( cur, next, std::memory_order_release, std::memory_order_relaxed );
		}
		return queried;
	}

	return static_cast<size_t>( fpb );
}

void Device::updateFormat( const Format &format )
{
	size_t sampleRate = format.getSampleRate();
	size_t framesPerBlock = format.getFramesPerBlock();
	size_t curSampleRate = static_cast<size_t>( mSampleRatePacked.load( std::memory_order_acquire ) & 0xFFFFFFFFull );
	size_t curFramesPerBlock = static_cast<size_t>( mFramesPerBlockPacked.load( std::memory_order_acquire ) & 0xFFFFFFFFull );
	const bool sampleRateUnchanged = ( ! sampleRate || curSampleRate == sampleRate );
	const bool framesPerBlockUnchanged = ( ! framesPerBlock || curFramesPerBlock == framesPerBlock );
	if( sampleRateUnchanged && framesPerBlockUnchanged )
		return;

	try {
		mSignalParamsWillChange.emit();
	}
	catch( ... ) {
		// Restore any high-priority listeners (e.g. OutputDeviceNode) that already uninitialized before a later slot threw.
		// Because no setter ran yet, async backends also will not emit a completion callback on their own.
		try {
			mSignalParamsDidChange.emit();
		}
		catch( ... ) {
		}
		throw;
	}

	// Re-fetch DeviceManager after paramsWillChange in case a slot replaced it via Context::setMaster().
	auto deviceMgr = Context::deviceManager();
	if( ! deviceMgr )
		return;

	DeviceManager *prevMgr = deviceMgr;
	try {
		if( sampleRate && sampleRate != curSampleRate ) {
			deviceMgr->setSampleRate( shared_from_this(), sampleRate );
			// invalidate after manager update so concurrent readers cannot re-cache the old value
			invalidatePackedCache( mSampleRatePacked );
		}
		// Re-fetch in case setSampleRate() synchronously emitted a signal whose slot replaced the manager.
		deviceMgr = Context::deviceManager();
		if( ! deviceMgr )
			return;
		const bool managerReplaced = ( deviceMgr != prevMgr );
		if( managerReplaced )
			invalidatePackedCache( mFramesPerBlockPacked );
		if( framesPerBlock && ( managerReplaced || framesPerBlock != curFramesPerBlock ) ) {
			deviceMgr->setFramesPerBlock( shared_from_this(), framesPerBlock );
			// invalidate after manager update so concurrent readers cannot re-cache the old value
			invalidatePackedCache( mFramesPerBlockPacked );
		}
	}
	catch( ... ) {
		// Ensure listeners disabled by mSignalParamsWillChange are restored when a setter throws (including async backends).
		try {
			mSignalParamsDidChange.emit();
		}
		catch( ... ) {
		}
		throw;
	}

	deviceMgr = Context::deviceManager();
	if( deviceMgr && ! deviceMgr->isFormatUpdatedAsync() )
		mSignalParamsDidChange.emit();
}

string Device::printDevicesToString()
{
	stringstream stream;

	for( auto &device : getDevices() ) {
		stream << "-- " << device->getName() << " --" << endl;
		stream << "\t key: " << device->getKey() << endl;
		stream << "\t inputs: " << device->getNumInputChannels() << ", outputs: " << device->getNumOutputChannels() << endl;
		stream << "\t samplerate: " << device->getSampleRate() << ", frames per block: " << device->getFramesPerBlock() << endl;
	}

	return stream.str();
}

// ----------------------------------------------------------------------------------------------------
// DeviceManager
// ----------------------------------------------------------------------------------------------------

DeviceRef DeviceManager::findDeviceByName( const string &name, bool supportsOutput, bool supportsInput )
{
	for( const auto &device : getDevices() ) {
		if( device->getName() == name ) {
			if( supportsOutput && ! device->getNumOutputChannels() )
				continue;
			if( supportsInput && ! device->getNumInputChannels() )
				continue;

			return device;
		}
	}

	return DeviceRef();
}

DeviceRef DeviceManager::findDeviceByKey( const string &key )
{
	for( const auto &device : getDevices() ) {
		if( device->getKey() == key )
			return device;
	}

	return DeviceRef();
}

DeviceRef DeviceManager::addDevice( const string &key )
{
	// warn about duplicate Device keys since it will be impossible to select one or the other.
	for( const auto &dev : mDevices ) {
		if( dev->getKey() == key ) {
			CI_LOG_W( "multiple Devices with same key: " << key );
			break;
		}
	}

	mDevices.push_back( DeviceRef( new Device( key ) ) );
	return mDevices.back();
}

DeviceRef DeviceManager::createDevice( const string &key, const string &name )
{
	return DeviceRef( new Device( key, name ) );
}

void DeviceManager::emitParamsWillChange( const DeviceRef &device )
{
	emitDeviceParamsWillChange( device );
}

void DeviceManager::emitParamsDidChange( const DeviceRef &device )
{
	emitDeviceParamsDidChange( device );
}

void DeviceManager::emitDeviceParamsWillChange( const DeviceRef &device )
{
	if( ! device )
		return;

	device->mSignalParamsWillChange.emit();
}

void DeviceManager::emitDeviceParamsDidChange( const DeviceRef &device )
{
	if( ! device )
		return;

	invalidatePackedCache( device->mSampleRatePacked );
	invalidatePackedCache( device->mFramesPerBlockPacked );

	device->mSignalParamsDidChange.emit();
}

void DeviceManager::clearCachedValues( const DeviceRef &device )
{
	if( ! device )
		return;

	invalidatePackedCache( device->mSampleRatePacked );
	invalidatePackedCache( device->mFramesPerBlockPacked );
}

bool DeviceManager::isDeviceActive( const DeviceRef &device )
{
	if( ! device )
		return false;

	const auto &devices = getDevices();
	for( const auto &dev : devices ) {
		if( dev == device || ( dev && dev->getKey() == device->getKey() ) )
			return true;
	}
	return false;
}

} } // namespace cinder::audio
