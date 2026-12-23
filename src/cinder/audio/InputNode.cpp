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

#include "cinder/audio/InputNode.h"
#include "cinder/audio/Context.h"
#include "cinder/audio/Exception.h"
#include "cinder/Log.h"

#include <algorithm>
#include <limits>

using namespace std;

namespace cinder { namespace audio {

// ----------------------------------------------------------------------------------------------------
// InputNode
// ----------------------------------------------------------------------------------------------------

InputNode::InputNode( const Format &format )
	: Node( format )
{
	if( getChannelMode() != ChannelMode::SPECIFIED )
		setChannelMode( ChannelMode::MATCHES_OUTPUT );

	if( ! format.isAutoEnableSet() )
		setAutoEnabled( false );
}

InputNode::~InputNode()
{
}

void InputNode::connectInput( const NodeRef & /*input*/ )
{
	CI_ASSERT_MSG( 0, "InputNode does not support inputs" );
}

// ----------------------------------------------------------------------------------------------------
// InputDeviceNode
// ----------------------------------------------------------------------------------------------------

InputDeviceNode::InputDeviceNode( const DeviceRef &device, const Format &format )
	: InputNode( format )
	, mDevice( device )
	, mUserSpecifiedChannels( format.getChannels() != 0 )
	, mRequestedChannels( format.getChannels() )
	, mLastOverrun( 0 )
	, mLastUnderrun( 0 )
{
	auto mgr = Context::getDeviceManagerShared();
	mSupportsDeviceChangeNotifications = ( mgr && mgr->supportsDeviceChangeNotifications() );

	if( ! mDevice ) {
		if( ! mSupportsDeviceChangeNotifications ) {
			string errorMsg = "Empty DeviceRef.";
			if( ! audio::Device::getDefaultInput() )
				errorMsg += " Also, no default input Device so perhaps there is no available hardware input.";
			throw AudioDeviceExc( errorMsg );
		}

		if( getChannelMode() != ChannelMode::SPECIFIED ) {
			setChannelMode( ChannelMode::SPECIFIED );
			setNumChannels( mUserSpecifiedChannels ? mRequestedChannels : 2 );
		}
		return;
	}

	size_t deviceNumChannels = mDevice->getNumInputChannels();

	if( getChannelMode() != ChannelMode::SPECIFIED ) {
		setChannelMode( ChannelMode::SPECIFIED );
		setNumChannels( deviceNumChannels > 0 ? std::min( deviceNumChannels, (size_t)2 ) : 2 );
	}
}

InputDeviceNode::~InputDeviceNode()
{
}

DeviceRef InputDeviceNode::getDevice() const
{
	lock_guard<mutex> lock( mDeviceMutex );
	return mDevice;
}

void InputDeviceNode::onContextSet()
{
	weak_ptr<Node> weakSelf = weak_from_this();

	if( auto dev = getDevice() ) {
		mWillChangeConn = dev->getSignalParamsWillChange().connect( numeric_limits<int>::max(), [weakSelf] {
			if( auto self = dynamic_pointer_cast<InputDeviceNode>( weakSelf.lock() ) )
				self->deviceParamsWillChange();
		} );
		mDidChangeConn = dev->getSignalParamsDidChange().connect( numeric_limits<int>::max(), [weakSelf] {
			if( auto self = dynamic_pointer_cast<InputDeviceNode>( weakSelf.lock() ) )
				self->deviceParamsDidChange();
		} );
	}

	if( auto mgr = Context::getDeviceManagerShared() ) {
		mSupportsDeviceChangeNotifications = mgr->supportsDeviceChangeNotifications();

		mDevicesChangedConn = mgr->getSignalDevicesChanged().connect( numeric_limits<int>::max(), [weakSelf] {
			if( auto self = dynamic_pointer_cast<InputDeviceNode>( weakSelf.lock() ) )
				self->handleDevicesChanged();
		} );
		mDefaultInputChangedConn = mgr->getSignalDefaultInputChanged().connect( numeric_limits<int>::max(), [weakSelf]( const DeviceRef &newDefault ) {
			if( auto self = dynamic_pointer_cast<InputDeviceNode>( weakSelf.lock() ) )
				self->handleDefaultInputChanged( newDefault );
		} );
	}
}

void InputDeviceNode::onDisableRequested()
{
	mResumeWhenDeviceAvailable.store( false );
	mWasInputEnabledBeforeParamsChange = false;
}

bool InputDeviceNode::isDeviceClientHealthy() const
{
	return getDevice() != nullptr && isInitialized();
}

void InputDeviceNode::setFollowsDefaultDevice( bool follow )
{
	if( follow && ! mSupportsDeviceChangeNotifications )
		return;

	mFollowsDefaultDevice.store( follow );
	if( ! follow )
		return;

	auto mgr = Context::getDeviceManagerShared();
	if( ! mgr )
		return;

	DeviceRef defaultIn = mgr->getDefaultInput();
	DeviceRef target = ( defaultIn && mgr->isDeviceActive( defaultIn ) ) ? defaultIn : DeviceRef();

	// Keep idle inputs closed: rebind without opening hardware or pausing output.
	if( ! isInitialized() && ! isEnabled() && ! isPendingResume() && ! mHandledParamsWillChange ) {
		if( target != getDevice() )
			bindToDevice( target );
		return;
	}

	if( target != getDevice() || ( target && ( ! isDeviceClientHealthy() || isPendingResume() ) ) )
		rebuildForDevice( target );
}

void InputDeviceNode::bindToDevice( const DeviceRef &newDevice )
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
				if( auto self = dynamic_pointer_cast<InputDeviceNode>( weakSelf.lock() ) )
					self->deviceParamsWillChange();
			} );
			mDidChangeConn = newDevice->getSignalParamsDidChange().connect( numeric_limits<int>::max(), [weakSelf] {
				if( auto self = dynamic_pointer_cast<InputDeviceNode>( weakSelf.lock() ) )
					self->deviceParamsDidChange();
			} );
		}
	}

	if( ! newDevice )
		return;

	const size_t deviceNumChannels = newDevice->getNumInputChannels();
	if( deviceNumChannels == 0 )
		return;

	const size_t targetChannels = mUserSpecifiedChannels
		? std::min( mRequestedChannels, deviceNumChannels )
		: std::min( deviceNumChannels, (size_t)2 );
	if( targetChannels > 0 && targetChannels != getNumChannels() )
		setNumChannels( targetChannels );
}

void InputDeviceNode::handleDefaultInputChanged( const DeviceRef &newDefault )
{
	if( ! mFollowsDefaultDevice.load() )
		return;

	auto mgr = Context::getDeviceManagerShared();
	DeviceRef target = ( newDefault && ( ! mgr || mgr->isDeviceActive( newDefault ) ) ) ? newDefault : DeviceRef();

	if( ! isInitialized() && ! isEnabled() && ! isPendingResume() && ! mHandledParamsWillChange ) {
		if( target != getDevice() )
			bindToDevice( target );
		return;
	}

	if( target == getDevice() && ( ! target || ( isDeviceClientHealthy() && ! isPendingResume() ) ) )
		return;

	rebuildForDevice( target );
}

void InputDeviceNode::handleDevicesChanged()
{
	auto mgr = Context::getDeviceManagerShared();
	if( ! mgr )
		return;

	DeviceRef curDev = getDevice();
	const bool isIdle = ( ! isInitialized() && ! isEnabled() && ! isPendingResume() && ! mHandledParamsWillChange );

	if( mFollowsDefaultDevice.load() ) {
		DeviceRef defaultIn = mgr->getDefaultInput();
		DeviceRef target = ( defaultIn && mgr->isDeviceActive( defaultIn ) ) ? defaultIn : DeviceRef();

		if( isIdle ) {
			if( target != curDev )
				bindToDevice( target );
			return;
		}

		if( target == curDev ) {
			if( ! target && ! isEnabled() )
				return;
			if( target && isDeviceClientHealthy() && ! isPendingResume() )
				return;
		}
		rebuildForDevice( target );
	}
	else if( ! isIdle && curDev ) {
		const bool active = mgr->isDeviceActive( curDev );
		if( ! active && ( isEnabled() || isInitialized() ) )
			rebuildForDevice( curDev );
		else if( active && ( ! isDeviceClientHealthy() || isPendingResume() ) )
			rebuildForDevice( curDev );
	}
}

void InputDeviceNode::rebuildForDevice( const DeviceRef &targetDevice )
{
	NodeRef self = weak_from_this().lock();
	auto ctx = getContext();
	if( ! self || ! ctx ) {
		bindToDevice( targetDevice );
		return;
	}

	// Stop the audio graph completely so the input and any downstream channel configs rebuild cleanly with no audio thread running.
	lock_guard<recursive_mutex> lock( ctx->mEnableMutex );
	auto outDev = dynamic_pointer_cast<OutputDeviceNode>( ctx->getOutputSnapshot() );
	const bool outWasHandlingParams = ( outDev && outDev->mHandledParamsWillChange );
	const bool outWasEnabledBeforeParams = ( outDev && outDev->mWasEnabledBeforeParamsChange );
	const bool outWasPendingResume = ( outDev && outDev->isPendingResume() );
	const bool ctxWasEnabled = ctx->isEnabled() || ( mHandledParamsWillChange && mWasCtxEnabledBeforeParamsChange );
	const bool inputWasEnabled = isEnabled() || mResumeWhenDeviceAvailable.load() || mWasInputEnabledBeforeParamsChange;
	mHandledParamsWillChange = false;
	mWasCtxEnabledBeforeParamsChange = false;
	mWasInputEnabledBeforeParamsChange = false;

	ctx->disable();
	if( outWasHandlingParams && outDev ) {
		outDev->mHandledParamsWillChange = true;
		outDev->mWasEnabledBeforeParamsChange = outDev->mWasEnabledBeforeParamsChange || outWasEnabledBeforeParams;
	}
	if( outWasPendingResume && ! ctxWasEnabled )
		outDev->markPendingResume();
	if( isEnabled() )
		disable();
	ctx->uninitializeAllNodes();
	uninitializeImpl();

	bindToDevice( targetDevice );

	auto mgr = Context::getDeviceManagerShared();
	const bool targetActive = ( targetDevice && ( ! mgr || mgr->isDeviceActive( targetDevice ) ) );

	auto restoreContextEnabled = [&]() {
		if( ! ctxWasEnabled )
			return;
		if( auto curOut = dynamic_pointer_cast<OutputDeviceNode>( ctx->getOutputSnapshot() ) ) {
			if( curOut->mHandledParamsWillChange && curOut->mParamsChangeOutputGen == ctx->mOutputGeneration.load() ) {
				curOut->mWasEnabledBeforeParamsChange = curOut->mWasEnabledBeforeParamsChange || ctxWasEnabled;
				return;
			}
		}
		if( ! ctx->isEnabled() )
			ctx->enable();
	};

	try {
		ctx->initializeAllNodes();
		if( targetActive ) {
			if( ! isInitialized() )
				initializeImpl();
			if( inputWasEnabled ) {
				enable();
				if( ! isEnabled() )
					mResumeWhenDeviceAvailable.store( true );
			}
		}
		else {
			mResumeWhenDeviceAvailable.store( inputWasEnabled );
		}

		restoreContextEnabled();
	}
	catch( const exception &exc ) {
		CI_LOG_E( "Failed to rebuild input device '" << ( targetDevice ? targetDevice->getName() : string( "none" ) ) << "': " << exc.what() );
		if( isEnabled() )
			disable();
		uninitializeImpl();
		mResumeWhenDeviceAvailable.store( inputWasEnabled );
		restoreContextEnabled();
	}
}

void InputDeviceNode::deviceParamsWillChange()
{
	NodeRef self = weak_from_this().lock();
	auto ctx = getContext();
	if( ! self || ! ctx )
		return;
	if( ! isInitialized() && ! isEnabled() && ! isPendingResume() )
		return;

	lock_guard<recursive_mutex> lock( ctx->mEnableMutex );
	auto outDev = dynamic_pointer_cast<OutputDeviceNode>( ctx->getOutputSnapshot() );
	const bool outWasHandlingParams = ( outDev && outDev->mHandledParamsWillChange );
	const bool outWasEnabledBeforeParams = ( outDev && outDev->mWasEnabledBeforeParamsChange );
	const bool outWasPendingResume = ( outDev && outDev->isPendingResume() );
	mWasCtxEnabledBeforeParamsChange = ctx->isEnabled() || ( mHandledParamsWillChange && mWasCtxEnabledBeforeParamsChange );
	const bool inputWasEnabled = isEnabled() || mResumeWhenDeviceAvailable.load()
		|| ( mHandledParamsWillChange && mWasInputEnabledBeforeParamsChange );
	mHandledParamsWillChange = true;

	ctx->disable();
	// On a duplex device where OutputDeviceNode already handled ParamsWillChange first, ctx->disable() calls
	// outDev->onDisableRequested() which would clear outDev's saved enabled flag; restore it.
	if( outWasHandlingParams && outDev ) {
		outDev->mHandledParamsWillChange = true;
		outDev->mWasEnabledBeforeParamsChange = outDev->mWasEnabledBeforeParamsChange || outWasEnabledBeforeParams;
	}
	if( outWasPendingResume && ! mWasCtxEnabledBeforeParamsChange )
		outDev->markPendingResume();
	if( isEnabled() )
		disable();
	ctx->uninitializeAllNodes();
	uninitializeImpl();
	mWasInputEnabledBeforeParamsChange = inputWasEnabled;
}

void InputDeviceNode::deviceParamsDidChange()
{
	NodeRef self = weak_from_this().lock();
	auto ctx = getContext();
	if( ! self || ! ctx )
		return;

	lock_guard<recursive_mutex> lock( ctx->mEnableMutex );
	if( ! mHandledParamsWillChange && ! isInitialized() && ! isEnabled() && ! isPendingResume() )
		return;

	const bool ctxWasEnabled = mHandledParamsWillChange ? mWasCtxEnabledBeforeParamsChange : ctx->isEnabled();
	const bool inputWasEnabled = mHandledParamsWillChange ? mWasInputEnabledBeforeParamsChange : ( isEnabled() || mResumeWhenDeviceAvailable.load() );
	mHandledParamsWillChange = false;
	mWasCtxEnabledBeforeParamsChange = false;
	mWasInputEnabledBeforeParamsChange = false;

	if( ctxWasEnabled && ! ctx->isEnabled() ) {
		// Restore context enabled state inside rebuildForDevice().
		ctx->disable();
	}
	mResumeWhenDeviceAvailable.store( inputWasEnabled );
	rebuildForDevice( getDevice() );
	if( ctxWasEnabled ) {
		bool deferredToOutput = false;
		if( auto outDev = dynamic_pointer_cast<OutputDeviceNode>( ctx->getOutputSnapshot() ) ) {
			// If OutputDeviceNode has not processed ParamsDidChange yet on a duplex device, defer ctx->enable() to it
			// so OutputDeviceNode::deviceParamsDidChange() does not run initializeAllNodes() on a running audio graph.
			if( outDev->mHandledParamsWillChange && outDev->mParamsChangeOutputGen == ctx->mOutputGeneration.load() ) {
				outDev->mWasEnabledBeforeParamsChange = outDev->mWasEnabledBeforeParamsChange || ctxWasEnabled;
				deferredToOutput = true;
			}
		}
		if( ! deferredToOutput && ! ctx->isEnabled() )
			ctx->enable();
	}
}

uint64_t InputDeviceNode::getLastUnderrun() const
{
	uint64_t result = mLastUnderrun;
	mLastUnderrun = 0;
	return result;
}

uint64_t InputDeviceNode::getLastOverrun() const
{
	uint64_t result = mLastOverrun;
	mLastOverrun = 0;
	return result;
}

void InputDeviceNode::markUnderrun()
{
	if( auto ctx = getContext() )
		mLastUnderrun = ctx->getNumProcessedFrames();
}

void InputDeviceNode::markOverrun()
{
	if( auto ctx = getContext() )
		mLastOverrun = ctx->getNumProcessedFrames();
}

void InputDeviceNode::setRingBufferPaddingFactor( float factor )
{
	mRingBufferPaddingFactor = max<float>( 1, factor );
}

string InputDeviceNode::getName() const
{
	DeviceRef dev = getDevice();
	return Node::getName() + " (" + ( dev ? dev->getName() : string( "none" ) ) + ")";
}

// ----------------------------------------------------------------------------------------------------
// CallbackProcessorNode
// ----------------------------------------------------------------------------------------------------

CallbackProcessorNode::CallbackProcessorNode( const CallbackProcessorFn &callbackFn, const Format &format )
	: InputNode( format ), mCallbackFn( callbackFn )
{
}

void CallbackProcessorNode::process( Buffer *buffer )
{
	if( mCallbackFn )
		mCallbackFn( buffer, getSampleRate() );
}

} } // namespace cinder::audio
