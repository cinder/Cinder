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
	lock_guard<mutex> lock( getContext()->getMutex() );

	mClipDetectionEnabled = enable;
	mClipThreshold = threshold;
}

bool OutputNode::checkNotClipping()
{
	if( mClipDetectionEnabled ) {
		size_t recordedFrame;
		if( thresholdBuffer( *getInternalBuffer(), mClipThreshold, &recordedFrame ) ) {
			mLastClip = getContext()->getNumProcessedFrames() + recordedFrame;
			return true;
		}
	}
	
	return false;
}

// ----------------------------------------------------------------------------------------------------
// OutputDeviceNode
// ----------------------------------------------------------------------------------------------------

OutputDeviceNode::OutputDeviceNode( const DeviceRef &device, const Format &format )
	: OutputNode( format ), mDevice( device )
{
	if( ! mDevice ) {
		string errorMsg = "Empty DeviceRef.";
		if( ! audio::Device::getDefaultOutput() )
			errorMsg += " Also, no default output Device so perhaps there is no available hardware output.";

		throw AudioDeviceExc( errorMsg );
	}

	// listen to the notifications sent by device property changes in order to update the audio graph.
	// Use highest priority so OutputDeviceNode always disables/uninitializes (and later re-initializes) before user slots run.
	mWillChangeConn = mDevice->getSignalParamsWillChange().connect( std::numeric_limits<int>::max(), bind( &OutputDeviceNode::deviceParamsWillChange, this ) );
	mDidChangeConn = mDevice->getSignalParamsDidChange().connect( std::numeric_limits<int>::max(), bind( &OutputDeviceNode::deviceParamsDidChange, this ) );

	mInterruptionBeganConn = Context::deviceManager()->getSignalInterruptionBegan().connect( [this] {
		NodeRef self = weak_from_this().lock();
		if( ! self )
			return;
		if( auto ctx = getContext() ) {
			lock_guard<recursive_mutex> lock( ctx->mEnableMutex );
			if( ctx->isActiveOutput( this ) )
				disable();
		}
	} );
	mInterruptionEndedConn = Context::deviceManager()->getSignalInterruptionEnded().connect( [this] {
		NodeRef self = weak_from_this().lock();
		if( ! self )
			return;
		if( auto ctx = getContext() ) {
			lock_guard<recursive_mutex> lock( ctx->mEnableMutex );
			if( ctx->isActiveOutput( this ) )
				enable();
		}
	} );

	size_t deviceNumChannels = mDevice->getNumOutputChannels();

	// If number of channels hasn't been specified, default to 2 (or 1 if that is all that is available).
	if( getChannelMode() != ChannelMode::SPECIFIED ) {
		setChannelMode( ChannelMode::SPECIFIED );
		setNumChannels( std::min( deviceNumChannels, (size_t)2 ) );
	}

	// Double check the device has enough channels to support what was requested, which may not be the case if the user asked for more than what is available.
	if( deviceNumChannels < getNumChannels() )
		throw AudioFormatExc( string( "Device can not accommodate " ) + to_string( deviceNumChannels ) + " output channels." );
}

void OutputDeviceNode::deviceParamsWillChange()
{
	NodeRef self = weak_from_this().lock();
	if( ! self )
		return;

	auto ctx = getContext();
	if( ! ctx ) {
		mWasEnabledBeforeParamsChange = false;
		mHandledParamsWillChange = false;
		return;
	}

	lock_guard<recursive_mutex> lock( ctx->mEnableMutex );
	if( ! ctx->isActiveOutput( this ) ) {
		mWasEnabledBeforeParamsChange = false;
		mHandledParamsWillChange = false;
		return;
	}

	mHandledParamsWillChange = true;
	mParamsChangeOutputGen = ctx->mOutputGeneration.load();
	mWasEnabledBeforeParamsChange = isEnabled();

	ctx->disable();
	if( isEnabled() )
		disable();
	ctx->uninitializeNode( self );
	ctx->uninitializeAllNodes();
}

void OutputDeviceNode::deviceParamsDidChange()
{
	NodeRef self = weak_from_this().lock();
	if( ! self )
		return;

	auto ctx = getContext();
	if( ! ctx ) {
		mHandledParamsWillChange = false;
		mWasEnabledBeforeParamsChange = false;
		return;
	}

	lock_guard<recursive_mutex> lock( ctx->mEnableMutex );
	const bool handled = mHandledParamsWillChange;
	const uint64_t expectedGen = mParamsChangeOutputGen;
	const bool wasEnabled = mWasEnabledBeforeParamsChange;
	mHandledParamsWillChange = false;
	mWasEnabledBeforeParamsChange = false;

	if( handled ) {
		if( ctx->mOutputGeneration.load() != expectedGen )
			return;
		ctx->initializeAllNodes();
		ctx->setEnabled( wasEnabled );
		if( ! wasEnabled && isEnabled() )
			disable();
	}
	else if( ctx->isActiveOutput( this ) ) {
		// Some backends (e.g. PulseAudio) may emit a second didChange after a combined sample-rate + block-size update.
		const bool currentlyEnabled = isEnabled();
		ctx->disable();
		if( isEnabled() )
			disable();
		ctx->uninitializeNode( self );
		ctx->uninitializeAllNodes();
		ctx->initializeAllNodes();
		ctx->setEnabled( currentlyEnabled );
		if( ! currentlyEnabled && isEnabled() )
			disable();
	}
}

size_t OutputDeviceNode::getOutputSampleRate()
{ 
	return getDevice()->getSampleRate();
}

size_t OutputDeviceNode::getOutputFramesPerBlock()
{
	return getDevice()->getFramesPerBlock();
}

string OutputDeviceNode::getName() const
{
	return Node::getName() + " (" + getDevice()->getName() + ")";
}

} } // namespace cinder::audio
