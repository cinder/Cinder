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

#include "cinder/audio/OutputNode.h"
#include "cinder/audio/Context.h"
#include "cinder/audio/Utilities.h"
#include "cinder/audio/Exception.h"
#include "cinder/Log.h"

#include <algorithm>
#include <limits>
#include <string>

using namespace std;

namespace cinder { namespace audio {

// ----------------------------------------------------------------------------------------------------
// OutputNode
// ----------------------------------------------------------------------------------------------------

OutputNode::OutputNode( const Format &format )
	: Node( format ), mClipDetectionEnabled( true ), mClipThreshold( 2 ), mLastClip( 0 )
{
	if( ! format.isAutoEnableSet() )
		setAutoEnabled( false );
}

void OutputNode::connect( const NodeRef & /*output*/ )
{
	CI_ASSERT_MSG( 0, "OutputNode does not support connecting to other outputs" );
}

uint64_t OutputNode::getLastClip()
{
	uint64_t result = mLastClip;
	mLastClip = 0;
	return result;
}

void OutputNode::enableClipDetection( bool enable, float threshold )
{
	if( auto ctx = getContext() ) {
		Context::ScopedGraphLock lock( ctx.get() );
		mClipDetectionEnabled = enable;
		mClipThreshold = threshold;
	}
	else {
		mClipDetectionEnabled = enable;
		mClipThreshold = threshold;
	}
}

bool OutputNode::checkNotClipping()
{
	if( mClipDetectionEnabled ) {
		size_t recordedFrame;
		if( thresholdBuffer( *getInternalBuffer(), mClipThreshold, &recordedFrame ) ) {
			if( auto ctx = getContext() )
				mLastClip = ctx->getNumProcessedFrames() + recordedFrame;
			return true;
		}
	}

	return false;
}

// ----------------------------------------------------------------------------------------------------
// OutputDeviceNode
// ----------------------------------------------------------------------------------------------------

OutputDeviceNode::OutputDeviceNode( const DeviceRef &device, const Format &format )
	: OutputNode( format )
	, mDevice( device )
	, mUserSpecifiedChannels( format.getChannels() != 0 )
	, mRequestedChannels( format.getChannels() )
{
	auto mgr = Context::getDeviceManagerShared();
	mSupportsDeviceChangeNotifications = ( mgr && mgr->supportsDeviceChangeNotifications() );

	if( ! mDevice ) {
		if( ! mSupportsDeviceChangeNotifications ) {
			string errorMsg = "Empty DeviceRef.";
			if( ! audio::Device::getDefaultOutput() )
				errorMsg += " Also, no default output Device so perhaps there is no available hardware output.";
			throw AudioDeviceExc( errorMsg );
		}

		// Zero-device startup: stay suspended with default stereo (or requested channels) until a device arrives.
		if( getChannelMode() != ChannelMode::SPECIFIED ) {
			setChannelMode( ChannelMode::SPECIFIED );
			setNumChannels( mUserSpecifiedChannels ? mRequestedChannels : 2 );
		}
		return;
	}

	size_t deviceNumChannels = mDevice->getNumOutputChannels();

	// If number of channels hasn't been specified, default to 2 (or 1 if that is all that is available).
	if( getChannelMode() != ChannelMode::SPECIFIED ) {
		setChannelMode( ChannelMode::SPECIFIED );
		setNumChannels( deviceNumChannels > 0 ? std::min( deviceNumChannels, (size_t)2 ) : 2 );
	}

	if( deviceNumChannels > 0 && deviceNumChannels < getNumChannels() )
		throw AudioFormatExc( string( "Device can not accommodate " ) + to_string( getNumChannels() ) + " output channels (has " + to_string( deviceNumChannels ) + ")." );
}

OutputDeviceNode::~OutputDeviceNode()
{
}

DeviceRef OutputDeviceNode::getDevice() const
{
	lock_guard<mutex> lock( mDeviceMutex );
	return mDevice;
}

void OutputDeviceNode::onContextSet()
{
	weak_ptr<Node> weakSelf = weak_from_this();

	if( auto dev = getDevice() ) {
		mWillChangeConn = dev->getSignalParamsWillChange().connect( numeric_limits<int>::max(), [weakSelf] {
			if( auto self = dynamic_pointer_cast<OutputDeviceNode>( weakSelf.lock() ) )
				self->deviceParamsWillChange();
		} );
		mDidChangeConn = dev->getSignalParamsDidChange().connect( numeric_limits<int>::max(), [weakSelf] {
			if( auto self = dynamic_pointer_cast<OutputDeviceNode>( weakSelf.lock() ) )
				self->deviceParamsDidChange();
		} );
	}

	if( auto mgr = Context::getDeviceManagerShared() ) {
		mSupportsDeviceChangeNotifications = mgr->supportsDeviceChangeNotifications();

		mInterruptionBeganConn = mgr->getSignalInterruptionBegan().connect( [weakSelf] {
			if( auto self = dynamic_pointer_cast<OutputDeviceNode>( weakSelf.lock() ) )
				self->disable();
		} );
		mInterruptionEndedConn = mgr->getSignalInterruptionEnded().connect( [weakSelf] {
			if( auto self = dynamic_pointer_cast<OutputDeviceNode>( weakSelf.lock() ) )
				self->enable();
		} );
		mDevicesChangedConn = mgr->getSignalDevicesChanged().connect( numeric_limits<int>::max(), [weakSelf] {
			if( auto self = dynamic_pointer_cast<OutputDeviceNode>( weakSelf.lock() ) )
				self->handleDevicesChanged();
		} );
		mDefaultOutputChangedConn = mgr->getSignalDefaultOutputChanged().connect( numeric_limits<int>::max(), [weakSelf]( const DeviceRef &newDefault ) {
			if( auto self = dynamic_pointer_cast<OutputDeviceNode>( weakSelf.lock() ) )
				self->handleDefaultOutputChanged( newDefault );
		} );
	}
}

void OutputDeviceNode::onDisableRequested()
{
	mResumeWhenDeviceAvailable.store( false );
	mWasEnabledBeforeParamsChange = false;
}

bool OutputDeviceNode::isDeviceClientHealthy() const
{
	return getDevice() != nullptr && isInitialized();
}

void OutputDeviceNode::setFollowsDefaultDevice( bool follow )
{
	if( follow && ! mSupportsDeviceChangeNotifications )
		return;

	mFollowsDefaultDevice.store( follow );
	if( ! follow )
		return;

	auto ctx = getContext();
	if( ! ctx || ! ctx->isActiveOutput( this ) )
		return;

	auto mgr = Context::getDeviceManagerShared();
	if( ! mgr )
		return;

	DeviceRef defaultOut = mgr->getDefaultOutput();
	DeviceRef target = ( defaultOut && mgr->isDeviceActive( defaultOut ) ) ? defaultOut : DeviceRef();
	if( target != getDevice() || ( target && ( ! isDeviceClientHealthy() || isPendingResume() ) ) )
		rebuildForDevice( target );
}

void OutputDeviceNode::bindToDevice( const DeviceRef &newDevice )
{
	DeviceRef prevDevice;
	{
		lock_guard<mutex> lock( mDeviceMutex );
		prevDevice = mDevice;
		mDevice = newDevice;
	}

	if( prevDevice != newDevice ) {
		mWillChangeConn.disconnect();
		mDidChangeConn.disconnect();
		if( newDevice ) {
			weak_ptr<Node> weakSelf = weak_from_this();
			mWillChangeConn = newDevice->getSignalParamsWillChange().connect( numeric_limits<int>::max(), [weakSelf] {
				if( auto self = dynamic_pointer_cast<OutputDeviceNode>( weakSelf.lock() ) )
					self->deviceParamsWillChange();
			} );
			mDidChangeConn = newDevice->getSignalParamsDidChange().connect( numeric_limits<int>::max(), [weakSelf] {
				if( auto self = dynamic_pointer_cast<OutputDeviceNode>( weakSelf.lock() ) )
					self->deviceParamsDidChange();
			} );
		}
	}

	if( ! newDevice )
		return;

	const size_t deviceNumChannels = newDevice->getNumOutputChannels();
	if( deviceNumChannels == 0 )
		return;

	const size_t targetChannels = mUserSpecifiedChannels
		? std::min( mRequestedChannels, deviceNumChannels )
		: std::min( deviceNumChannels, (size_t)2 );
	if( targetChannels > 0 && targetChannels != getNumChannels() )
		setNumChannels( targetChannels );
}

void OutputDeviceNode::refreshDefaultDeviceBinding()
{
	if( ! mFollowsDefaultDevice.load() )
		return;

	auto mgr = Context::getDeviceManagerShared();
	if( ! mgr )
		return;

	DeviceRef defaultOut = mgr->getDefaultOutput();
	DeviceRef target = ( defaultOut && mgr->isDeviceActive( defaultOut ) ) ? defaultOut : DeviceRef();
	if( target != getDevice() )
		bindToDevice( target );
}

void OutputDeviceNode::handleDefaultOutputChanged( const DeviceRef &newDefault )
{
	if( ! mFollowsDefaultDevice.load() )
		return;

	auto ctx = getContext();
	if( ! ctx || ! ctx->isActiveOutput( this ) )
		return;

	auto mgr = Context::getDeviceManagerShared();
	DeviceRef target = ( newDefault && ( ! mgr || mgr->isDeviceActive( newDefault ) ) ) ? newDefault : DeviceRef();
	if( target == getDevice() && ( ! target || ( isDeviceClientHealthy() && ! isPendingResume() ) ) )
		return;

	rebuildForDevice( target );
}

void OutputDeviceNode::handleDevicesChanged()
{
	auto ctx = getContext();
	if( ! ctx || ! ctx->isActiveOutput( this ) )
		return;

	auto mgr = Context::getDeviceManagerShared();
	if( ! mgr )
		return;

	DeviceRef curDev = getDevice();
	if( mFollowsDefaultDevice.load() ) {
		DeviceRef defaultOut = mgr->getDefaultOutput();
		DeviceRef target = ( defaultOut && mgr->isDeviceActive( defaultOut ) ) ? defaultOut : DeviceRef();
		if( target == curDev ) {
			if( ! target && ! ctx->isEnabled() && ! isEnabled() )
				return;
			if( target && isDeviceClientHealthy() && ! isPendingResume() )
				return;
		}
		rebuildForDevice( target );
	}
	else if( curDev ) {
		const bool active = mgr->isDeviceActive( curDev );
		if( ! active && ( ctx->isEnabled() || isEnabled() || isInitialized() ) )
			rebuildForDevice( curDev );
		else if( active && ( ! isDeviceClientHealthy() || isPendingResume() ) )
			rebuildForDevice( curDev );
	}
}

void OutputDeviceNode::rebuildForDevice( const DeviceRef &targetDevice )
{
	NodeRef self = weak_from_this().lock();
	auto ctx = getContext();
	if( ! self || ! ctx )
		return;

	lock_guard<recursive_mutex> lock( ctx->mEnableMutex );
	if( ! ctx->isActiveOutput( this ) )
		return;

	const bool shouldResume = ctx->isEnabled() || isEnabled() || mResumeWhenDeviceAvailable.load() || mWasEnabledBeforeParamsChange;
	mHandledParamsWillChange = false;
	mWasEnabledBeforeParamsChange = false;

	// Stop the audio thread and tear down the graph before rebinding and rebuilding.
	ctx->disable();
	ctx->uninitializeNode( self );
	ctx->uninitializeAllNodes();

	bindToDevice( targetDevice );
	ctx->refreshCachedFormat();

	auto mgr = Context::getDeviceManagerShared();
	const bool targetActive = ( targetDevice && ( ! mgr || mgr->isDeviceActive( targetDevice ) ) );
	if( ! targetActive ) {
		mResumeWhenDeviceAvailable.store( shouldResume );
		return;
	}

	try {
		ctx->initializeAllNodes();
		if( shouldResume ) {
			ctx->enable();
			if( ! ctx->isEnabled() )
				mResumeWhenDeviceAvailable.store( true );
		}
	}
	catch( const exception &exc ) {
		CI_LOG_E( "Failed to rebuild output device '" << targetDevice->getName() << "': " << exc.what() );
		ctx->disable();
		ctx->uninitializeNode( self );
		ctx->uninitializeAllNodes();
		mResumeWhenDeviceAvailable.store( shouldResume );
	}
}

void OutputDeviceNode::deviceParamsWillChange()
{
	NodeRef self = weak_from_this().lock();
	auto ctx = getContext();
	if( ! self || ! ctx )
		return;

	lock_guard<recursive_mutex> lock( ctx->mEnableMutex );
	if( ! ctx->isActiveOutput( this ) )
		return;

	const bool wasEnabled = ctx->isEnabled() || isEnabled() || mResumeWhenDeviceAvailable.load()
		|| ( mHandledParamsWillChange && mWasEnabledBeforeParamsChange );
	mHandledParamsWillChange = true;
	mParamsChangeOutputGen = ctx->mOutputGeneration.load();

	ctx->disable();
	ctx->uninitializeNode( self );
	ctx->uninitializeAllNodes();
	mWasEnabledBeforeParamsChange = wasEnabled;
}

void OutputDeviceNode::deviceParamsDidChange()
{
	NodeRef self = weak_from_this().lock();
	auto ctx = getContext();
	if( ! self || ! ctx )
		return;

	lock_guard<recursive_mutex> lock( ctx->mEnableMutex );
	const bool handled = mHandledParamsWillChange;
	const uint64_t expectedGen = mParamsChangeOutputGen;
	const bool wasEnabled = mWasEnabledBeforeParamsChange;
	mHandledParamsWillChange = false;
	mWasEnabledBeforeParamsChange = false;

	if( handled && ctx->mOutputGeneration.load() != expectedGen )
		return;
	if( ! handled && ! ctx->isActiveOutput( this ) )
		return;

	bool shouldResume = wasEnabled;
	if( ! handled ) {
		shouldResume = ctx->isEnabled() || isEnabled() || mResumeWhenDeviceAvailable.load();
		ctx->disable();
		ctx->uninitializeNode( self );
		ctx->uninitializeAllNodes();
	}

	DeviceRef dev = getDevice();
	auto mgr = Context::getDeviceManagerShared();
	if( ! dev || ( mgr && ! mgr->isDeviceActive( dev ) ) ) {
		mResumeWhenDeviceAvailable.store( shouldResume );
		return;
	}

	bindToDevice( dev );
	ctx->refreshCachedFormat();

	try {
		ctx->initializeAllNodes();
		if( shouldResume ) {
			ctx->enable();
			if( ! ctx->isEnabled() )
				mResumeWhenDeviceAvailable.store( true );
		}
		else if( isEnabled() ) {
			disable();
		}
	}
	catch( const exception &exc ) {
		CI_LOG_E( "Failed to reinitialize output device after format change: " << exc.what() );
		ctx->disable();
		ctx->uninitializeNode( self );
		ctx->uninitializeAllNodes();
		mResumeWhenDeviceAvailable.store( shouldResume );
	}
}

size_t OutputDeviceNode::getOutputSampleRate()
{
	DeviceRef dev = getDevice();
	return dev ? dev->getSampleRate() : 0;
}

size_t OutputDeviceNode::getOutputFramesPerBlock()
{
	DeviceRef dev = getDevice();
	return dev ? dev->getFramesPerBlock() : 0;
}

string OutputDeviceNode::getName() const
{
	DeviceRef dev = getDevice();
	return Node::getName() + " (" + ( dev ? dev->getName() : string( "none" ) ) + ")";
}

} } // namespace cinder::audio
