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
#include "cinder/audio/InputNode.h"
#include "cinder/audio/Param.h"
#include "cinder/audio/Utilities.h"
#include "cinder/audio/dsp/Converter.h"

#include "cinder/Cinder.h"
#include "cinder/Log.h"
#include "cinder/app/AppBase.h"

#include <algorithm>
#include <cmath>
#include <sstream>

#if defined( CINDER_COCOA )
	#include "cinder/audio/cocoa/ContextAudioUnit.h"
	#if defined( CINDER_MAC )
		#include "cinder/audio/cocoa/DeviceManagerCoreAudio.h"
	#else // CINDER_COCOA_TOUCH
		#include "cinder/audio/cocoa/DeviceManagerAudioSession.h"
	#endif
#elif defined( CINDER_MSW ) && ( _WIN32_WINNT >= 0x0600 ) // Windows Vista+
	#define CINDER_AUDIO_WASAPI
	#include "cinder/audio/msw/ContextWasapi.h"
	#include "cinder/audio/msw/DeviceManagerWasapi.h"
#elif defined( CINDER_ANDROID )
	#include "cinder/audio/android/ContextOpenSl.h"
	#include "cinder/audio/android/DeviceManagerOpenSl.h"
#elif defined( CINDER_LINUX )
	#include "cinder/audio/linux/ContextPulseAudio.h"
 	#include "cinder/audio/linux/DeviceManagerPulseAudio.h"
#else
	#define CINDER_AUDIO_DISABLED
#endif

#if ! defined( CINDER_AUDIO_DISABLED )

using namespace std;

namespace cinder { namespace audio {

std::shared_ptr<Context>		Context::sMasterContext;
std::shared_ptr<DeviceManager>	Context::sDeviceManager;
std::recursive_mutex			Context::sDeviceManagerMutex;

bool sIsRegisteredForCleanup = false;

// static
void Context::registerClearStatics()
{
	sIsRegisteredForCleanup = true;

	// A signal is registered for app cleanup in order to ensure that all Node's and their
	// dependencies are destroyed before static memory goes down - this avoids a crash at cleanup
	// in r8brain's static processing containers.
	auto app = app::AppBase::get();
	if( app ) {
		app->getSignalCleanup().connect( [] {
			if( sMasterContext )
				sMasterContext->disable();
			sMasterContext.reset();
			std::shared_ptr<DeviceManager> oldMgr;
			{
				lock_guard<recursive_mutex> lock( sDeviceManagerMutex );
				oldMgr = std::move( sDeviceManager );
			}
		} );
	}
}

// static
Context* Context::master()
{
	if( ! sMasterContext ) {
#if defined( CINDER_COCOA )
		sMasterContext.reset( new cocoa::ContextAudioUnit() );
#elif defined( CINDER_MSW )
		sMasterContext.reset( new msw::ContextWasapi() );
#elif defined( CINDER_ANDROID )
		sMasterContext.reset( new android::ContextOpenSl() );
#elif defined( CINDER_LINUX )
		sMasterContext.reset( new linux::ContextPulseAudio() );
#endif
	}

	return sMasterContext.get();
}

// static
std::shared_ptr<DeviceManager> Context::getDeviceManagerShared()
{
	lock_guard<recursive_mutex> lock( sDeviceManagerMutex );
	if( ! sDeviceManager ) {
#if defined( CINDER_MAC )
		sDeviceManager.reset( new cocoa::DeviceManagerCoreAudio() );
#elif defined( CINDER_COCOA_TOUCH )
		sDeviceManager.reset( new cocoa::DeviceManagerAudioSession() );
#elif defined( CINDER_MSW )
		sDeviceManager.reset( new msw::DeviceManagerWasapi() );
#elif defined( CINDER_ANDROID )
		sDeviceManager.reset( new android::DeviceManagerOpenSl() );
#elif defined( CINDER_LINUX )
		sDeviceManager.reset( new linux::DeviceManagerPulseAudio() );
#endif
	}

	return sDeviceManager;
}

// static
DeviceManager* Context::deviceManager()
{
	return getDeviceManagerShared().get();
}

// static
void Context::setMaster( Context *masterContext, DeviceManager *deviceManager )
{
	sMasterContext.reset( masterContext );
	std::shared_ptr<DeviceManager> oldMgr;
	{
		lock_guard<recursive_mutex> lock( sDeviceManagerMutex );
		oldMgr = std::move( sDeviceManager );
		sDeviceManager.reset( deviceManager );
	}
}

Context::ScopedGraphLock::ScopedGraphLock( const Context *ctx )
	: mContext( ctx )
{
	if( ! mContext || mContext->isAudioThread() )
		return;
	const auto self = std::this_thread::get_id();
	if( mContext->mGraphLockThread.load( std::memory_order_acquire ) == self ) {
		++mContext->mGraphLockDepth;
		return;
	}
	mContext->mMutex.lock();
	mContext->mGraphLockThread.store( self, std::memory_order_release );
	mContext->mGraphLockDepth = 1;
	mLocked = true;
}

Context::ScopedGraphLock::~ScopedGraphLock()
{
	if( ! mContext || mContext->isAudioThread() )
		return;
	if( mLocked ) {
		mContext->mGraphLockDepth = 0;
		mContext->mGraphLockThread.store( std::thread::id(), std::memory_order_release );
		mContext->mMutex.unlock();
	}
	else if( mContext->mGraphLockThread.load( std::memory_order_acquire ) == std::this_thread::get_id() && mContext->mGraphLockDepth > 0 ) {
		--mContext->mGraphLockDepth;
	}
}

bool Context::isGraphLockedByCurrentThread() const
{
	return mGraphLockThread.load( std::memory_order_acquire ) == std::this_thread::get_id();
}

OutputDeviceNodeRef Context::createOutputDeviceNode( const Node::Format &format )
{
	auto node = createOutputDeviceNode( Device::getDefaultOutput(), format );
	if( node )
		node->setFollowsDefaultDevice( true );
	return node;
}

InputDeviceNodeRef Context::createInputDeviceNode( const Node::Format &format )
{
	auto node = createInputDeviceNode( Device::getDefaultInput(), format );
	if( node )
		node->setFollowsDefaultDevice( true );
	return node;
}

Context::Context()
	: mEnabled( false ), mAutoPullRequired( false ), mAutoPullCacheDirty( false ), mAutoPullTraversing( false ), mNumProcessedFrames( 0 ), mTimeDuringLastProcessLoop( -1.0 )
{
	if( ! sIsRegisteredForCleanup )
		registerClearStatics();
}

Context::~Context()
{
	disable();
	ScopedGraphLock lock( this );
	uninitializeAllNodes();
}

void Context::drainPendingDisable()
{
	while( true ) {
		uint64_t pending = mPendingDisableEpoch.load();
		if( pending == 0 || pending != mEnableEpoch.load() )
			return;

		{
			lock_guard<recursive_mutex> lock( mEnableMutex );
			uint64_t currentEpoch = mEnableEpoch.load();
			uint64_t curPending = mPendingDisableEpoch.load();
			if( curPending == currentEpoch ) {
				if( mEnabled )
					disable();
				else
					mPendingDisableEpoch.compare_exchange_strong( curPending, 0 );
			}
			else if( curPending != 0 ) {
				// Stale pending epoch from an older run; clear it only if no newer epoch replaced it.
				mPendingDisableEpoch.compare_exchange_strong( curPending, 0 );
			}
		}
		// Re-check after unlocking mEnableMutex so any audio-thread disable published right before
		// unlock is observed on the next iteration.
	}
}

void Context::enable()
{
	unique_lock<recursive_mutex> lock( mEnableMutex, std::defer_lock );
	if( isAudioThread() ) {
		if( mEnabled )
			return;
		if( ! lock.try_lock() )
			return;
	}
	else {
		lock.lock();
	}

	if( mEnabled ) {
		lock.unlock();
		if( ! isAudioThread() )
			drainPendingDisable();
		return;
	}

	const uint64_t myEpoch = mEnableEpoch.fetch_add( 1 ) + 1;

	OutputNodeRef output;
	{
		mEnabling = true;
		struct EnablingGuard {
			std::atomic<bool> &enabling;
			~EnablingGuard() { enabling = false; }
		} enablingGuard{ mEnabling };

		output = getOutput();
		if( ! output )
			return;

		if( mAutoPullNeedsReinit.load() )
			initializeAllNodes();

		// output may not yet be initialized if no Node's are connected to it.
		if( ! output->isInitialized() )
			output->initializeImpl();

		output->enable();

		uint64_t expected = myEpoch;
		if( mPendingDisableEpoch.compare_exchange_strong( expected, 0 ) ) {
			output->disable();
			return;
		}
		if( output->isEnabled() ) {
			mEnabledOutput = output;
			mEnabled = true;
		}
	}

	lock.unlock();

	if( ! isAudioThread() )
		drainPendingDisable();
}

void Context::disable()
{
	unique_lock<recursive_mutex> lock( mEnableMutex, std::defer_lock );
	if( isAudioThread() ) {
		// If a control thread already holds mEnableMutex (e.g. inside disable() waiting on mMutex in cancelScheduledEvents(),
		// or inside enable()), publish the active epoch to mPendingDisableEpoch (preserving any newer epoch) and re-try locking
		// so we cannot lose the signal if the holder unlocked first. Read mEnabling before mEnabled to match the write order.
		if( ! lock.try_lock() ) {
			if( ! mEnabling && ! mEnabled )
				return;
			uint64_t reqEpoch = mEnableEpoch.load();
			if( reqEpoch == 0 )
				return;
			uint64_t cur = mPendingDisableEpoch.load();
			while( cur < reqEpoch && ! mPendingDisableEpoch.compare_exchange_weak( cur, reqEpoch ) ) {}
			if( ! lock.try_lock() )
				return;
			// Only act on this retry if our epoch is still current and still pending (not already drained/restarted).
			if( mEnableEpoch.load() != reqEpoch || mPendingDisableEpoch.load() != reqEpoch )
				return;
		}
	}
	else {
		lock.lock();
	}

	if( mEnabling ) {
		// Reentrant disable() invoked from inside OutputNode::enableProcessing() or initializeImpl(): signal outer enable() to roll back.
		uint64_t reqEpoch = mEnableEpoch.load();
		uint64_t cur = mPendingDisableEpoch.load();
		while( cur < reqEpoch && ! mPendingDisableEpoch.compare_exchange_weak( cur, reqEpoch ) ) {}
		return;
	}

	if( ! mEnabled ) {
		// Safe to clear to 0 under mEnableMutex (mEnableEpoch cannot advance while held; stale epochs are harmless anyway).
		mPendingDisableEpoch.store( 0 );
		// Even when suspended (mEnabled == false), notify the output node so explicit disable() cancels pending auto-resume.
		if( auto out = getOutputSnapshot() )
			out->disable();
		return;
	}

	mEnabled = false;
	mPendingDisableEpoch.store( 0 );
	OutputNodeRef output = mEnabledOutput.lock();
	mEnabledOutput.reset();
	if( output )
		output->disable();
	if( mOutput && mOutput != output )
		mOutput->disable();
}

bool Context::tryDisableOutput( const OutputNode *output, bool *outDidDisable, bool markPendingResumeOnDisable )
{
	if( outDidDisable )
		*outDidDisable = false;

	unique_lock<recursive_mutex> lock( mEnableMutex, std::try_to_lock );
	if( ! lock.owns_lock() )
		return false;

	if( mEnabled ) {
		OutputNodeRef enabledOut = mEnabledOutput.lock();
		if( enabledOut.get() == output || mOutput.get() == output ) {
			mEnabled = false;
			mEnabledOutput.reset();
			if( enabledOut )
				enabledOut->disable();
			if( mOutput && mOutput != enabledOut )
				mOutput->disable();
			if( markPendingResumeOnDisable ) {
				OutputNodeRef targetOut = enabledOut ? enabledOut : getOutputSnapshot();
				if( auto outDev = dynamic_pointer_cast<OutputDeviceNode>( targetOut ) )
					outDev->markPendingResume();
			}
			if( outDidDisable )
				*outDidDisable = true;
		}
	}
	return true;
}

void Context::registerAudioThreadId( const OutputNode *output, std::thread::id id )
{
	if( ! mOutput || mOutput.get() == output )
		mAudioThreadId.store( id );
}

void Context::setEnabled( bool b )
{
	if( b )
		enable();
	else
		disable();
}

void Context::connectionsDidChange( const NodeRef & /*node*/ )
{
}

void Context::initializeAllNodes()
{
	// Note: callers must invoke this while the Context is disabled / graph-synchronized.
	OutputNodeRef output = getOutputCopy();
	refreshCachedFormat( output );
	if( ! mAutoPulledNodes.empty() && output ) {
		size_t framesPerBlock = output->getOutputFramesPerBlock();
		if( framesPerBlock > 0 && mAutoPullBuffer.getNumFrames() != framesPerBlock )
			mAutoPullBuffer.setSize( framesPerBlock, std::max<size_t>( mAutoPullBuffer.getNumChannels(), 2 ) );
	}

	OutputNodeRef out = getOutputSnapshot();
	set<NodeRef> traversedNodes;
	initRecursisve( out, traversedNodes );

	for( const auto& node : mAutoPulledNodes )
		initRecursisve( node, traversedNodes );

	mAutoPullNeedsReinit.store( false );
}

void Context::uninitializeAllNodes()
{
	OutputNodeRef out = getOutputSnapshot();
	// Always uninitialize the output node first so any backend render thread is stopped and joined
	// before upstream DSP nodes tear down their internal buffers.
	if( out )
		out->uninitializeImpl();

	set<NodeRef> traversedNodes;
	uninitRecursive( out, traversedNodes );

	for( const auto& node : mAutoPulledNodes )
		uninitRecursive( node, traversedNodes );
}

void Context::disconnectAllNodes()
{
	ScopedGraphLock lock( this );

	OutputNodeRef out = getOutputSnapshot();
	set<NodeRef> traversedNodes;
	disconnectRecursive( out, traversedNodes );

	// Snapshot mAutoPulledNodes because disconnecting nodes can mutate mAutoPulledNodes.
	vector<NodeRef> autoPulled( mAutoPulledNodes.begin(), mAutoPulledNodes.end() );
	for( const auto &node : autoPulled )
		disconnectRecursive( node, traversedNodes );

	// Clear remaining auto-pulled nodes, reset their mIsPulledByContext state, and uninitialize them
	// so any retained node that is later reconnected after a format change initializes with fresh buffers.
	set<NodeRef> detachedAutoPulled = std::move( mAutoPulledNodes );
	mAutoPulledNodes.clear();
	mAutoPullCache.clear();
	mAutoPullCacheDirty = false;
	mAutoPullRequired = false;
	mAutoPullNeedsReinit.store( false );

	for( const auto &node : detachedAutoPulled ) {
		if( auto autoPullable = dynamic_pointer_cast<NodeAutoPullable>( node ) )
			autoPullable->mIsPulledByContext = false;
		if( node )
			node->uninitializeImpl();
	}
}

void Context::setOutput( const OutputNodeRef &output )
{
	unique_lock<recursive_mutex> enableLock( mEnableMutex, std::defer_lock );
	if( ! isAudioThread() ) {
		enableLock.lock();
	}
	else if( ! enableLock.try_lock() ) {
		// A control thread is currently inside enable()/disable(); defer disable and avoid racing teardown.
		CI_LOG_W( "Context::setOutput() called on the audio thread while an enable/disable transition is in progress; skipping." );
		if( ! output )
			disable();
		return;
	}

	const bool wasEnabled = isEnabled();
	OutputNodeRef prevEnabled = mEnabledOutput.lock();
	if( wasEnabled || mEnabling )
		disable();
	if( mOutput && mOutput->isEnabled() )
		mOutput->disable();

	if( auto outDev = dynamic_pointer_cast<OutputDeviceNode>( output ) ) {
		if( outDev->isFollowingDefaultDevice() )
			outDev->refreshDefaultDeviceBinding();
	}

	if( mOutput ) {
		if( ! output || mOutput->getOutputFramesPerBlock() != output->getOutputFramesPerBlock() || mOutput->getOutputSampleRate() != output->getOutputSampleRate() ) {
			// Uninitialize the output first so any backend render thread is stopped/joined before upstream teardown.
			uninitializeNode( mOutput );
			// params changed used in sizing buffers, uninit all connected nodes so they can reconfigure
			uninitializeAllNodes();
		}
		else {
			// params are the same, so just uninitialize the old output.
			uninitializeNode( mOutput );
		}
	}
	else if( ! output ) {
		if( prevEnabled ) {
			uninitializeNode( prevEnabled );
			set<NodeRef> traversedNodes;
			uninitRecursive( prevEnabled, traversedNodes );
		}
		if( ! mAutoPulledNodes.empty() )
			uninitializeAllNodes();
	}

	{
		ScopedGraphLock graphLock( this );
		lock_guard<mutex> outLock( mOutputMutex );
		mOutput = output;
	}
	refreshCachedFormat( output );
	mOutputGeneration.fetch_add( 1 );

	if( mOutput ) {
		initializeAllNodes();
		if( wasEnabled )
			enable();
	}
	else {
		if( ! isAudioThread() )
			mAudioThreadId.store( std::thread::id() );
		if( ! mAutoPulledNodes.empty() )
			mAutoPullNeedsReinit.store( true );
	}
}

bool Context::isActiveOutput( const OutputNode *output ) const
{
	lock_guard<recursive_mutex> lock( mEnableMutex );
	OutputNodeRef curOut;
	{
		lock_guard<mutex> outLock( mOutputMutex );
		curOut = mOutput;
	}
	if( curOut )
		return curOut.get() == output;
	return mEnabledOutput.lock().get() == output;
}

const OutputNodeRef& Context::getOutput()
{
	bool needsCreate = false;
	{
		lock_guard<mutex> outLock( mOutputMutex );
		needsCreate = ! mOutput;
	}
	if( needsCreate ) {
		auto created = createOutputDeviceNode();
		lock_guard<mutex> outLock( mOutputMutex );
		if( ! mOutput )
			mOutput = std::move( created );
	}
	return mOutput;
}

OutputNodeRef Context::getOutputCopy()
{
	if( auto out = getOutputSnapshot() )
		return out;
	return getOutput();
}

OutputNodeRef Context::getOutputSnapshot() const
{
	lock_guard<mutex> outLock( mOutputMutex );
	return mOutput;
}

void Context::refreshCachedFormat( const OutputNodeRef &out )
{
	OutputNodeRef target = out ? out : getOutputSnapshot();
	if( target ) {
		mCachedSampleRate.store( target->getOutputSampleRate(), std::memory_order_release );
		mCachedFramesPerBlock.store( target->getOutputFramesPerBlock(), std::memory_order_release );
	}
	else {
		mCachedSampleRate.store( 0, std::memory_order_release );
		mCachedFramesPerBlock.store( 0, std::memory_order_release );
	}
}

size_t Context::getSampleRate()
{
	if( isAudioThread() ) {
		size_t sr = mCachedSampleRate.load( std::memory_order_acquire );
		if( sr > 0 )
			return sr;
	}
	if( auto out = getOutputCopy() ) {
		size_t sr = out->getOutputSampleRate();
		mCachedSampleRate.store( sr, std::memory_order_release );
		return sr;
	}
	return 0;
}

size_t Context::getFramesPerBlock()
{
	if( isAudioThread() ) {
		size_t fpb = mCachedFramesPerBlock.load( std::memory_order_acquire );
		if( fpb > 0 )
			return fpb;
	}
	if( auto out = getOutputCopy() ) {
		size_t fpb = out->getOutputFramesPerBlock();
		mCachedFramesPerBlock.store( fpb, std::memory_order_release );
		return fpb;
	}
	return 0;
}

void Context::initializeNode( const NodeRef &node )
{
	node->initializeImpl();
}

void Context::uninitializeNode( const NodeRef &node )
{
	node->uninitializeImpl();
}

void Context::disconnectRecursive( const NodeRef &node, set<NodeRef> &traversedNodes )
{
	if( ! node || traversedNodes.count( node ) )
		return;

	traversedNodes.insert( node );

	for( auto &input : node->getInputs() )
		disconnectRecursive( input, traversedNodes );

	node->disconnectAllInputs();
}

void Context::initRecursisve( const NodeRef &node, set<NodeRef> &traversedNodes )
{
	if( ! node || traversedNodes.count( node ) )
		return;

	traversedNodes.insert( node );

	for( auto &input : node->getInputs() )
		initRecursisve( input, traversedNodes );

	for( Param *param : node->mParams ) {
		if( auto proc = param->getProcessor() )
			initRecursisve( proc, traversedNodes );
	}

	node->configureConnections();
}

void Context::uninitRecursive( const NodeRef &node, set<NodeRef> &traversedNodes )
{
	if( ! node || traversedNodes.count( node ) )
		return;

	traversedNodes.insert( node );

	for( auto &input : node->getInputs() )
		uninitRecursive( input, traversedNodes );

	for( Param *param : node->mParams ) {
		if( auto proc = param->getProcessor() )
			uninitRecursive( proc, traversedNodes );
	}

	node->uninitializeImpl();
}

bool Context::isAudioThread() const
{
	return mAudioThreadId.load() == std::this_thread::get_id();
}

void Context::preProcess()
{
	mProcessTimer.start();
	mAudioThreadId.store( std::this_thread::get_id() );

	preProcessScheduledEvents();
}

void Context::postProcess()
{
	const size_t framesPerBlock = getFramesPerBlock();
	const size_t sampleRate = getSampleRate();
	processAutoPulledNodes();
	postProcessScheduledEvents( framesPerBlock );
	mNumProcessedFrames += framesPerBlock;
	if( sampleRate > 0 && framesPerBlock > 0 ) {
		const double delta = static_cast<double>( framesPerBlock ) / static_cast<double>( sampleRate );
		double cur = mNumProcessedSeconds.load( std::memory_order_relaxed );
		while( ! mNumProcessedSeconds.compare_exchange_weak( cur, cur + delta, std::memory_order_release, std::memory_order_relaxed ) ) {}
	}

	mProcessTimer.stop();
	mTimeDuringLastProcessLoop = mProcessTimer.getSeconds();
}

void Context::abortProcess()
{
	for( auto eventIt = mScheduledEvents.begin(); eventIt != mScheduledEvents.end(); /* */ ) {
		if( eventIt->mProcessingEvent ) {
			auto &range = eventIt->mNode->mProcessFramesRange;
			range.first = 0;
			if( mOutput )
				range.second = mOutput->getOutputFramesPerBlock();

			if( eventIt->mCallFuncBeforeProcess ) {
				NodeRef eventNode = eventIt->mNode;
				eventIt = mScheduledEvents.erase( eventIt );
				bool hasMoreEvents = false;
				for( const auto &other : mScheduledEvents ) {
					if( other.mNode == eventNode ) {
						hasMoreEvents = true;
						break;
					}
				}
				if( ! hasMoreEvents )
					eventNode->mEventScheduled = false;
				continue;
			}
			eventIt->mProcessingEvent = false;
		}
		++eventIt;
	}

	mProcessTimer.stop();
}

// ----------------------------------------------------------------------------------------------------
// NodeAutoPullable Handling
// ----------------------------------------------------------------------------------------------------

void Context::addAutoPulledNode( const NodeRef &node )
{
	mAutoPulledNodes.insert( node );
	mAutoPullRequired = true;
	mAutoPullCacheDirty = true;
	if( ! mAutoPullTraversing )
		mAutoPullTraversal.reserve( mAutoPulledNodes.size() );

	// if not done already, or if framesPerBlock changed while empty, size auto-pull buffer to match current block size
	size_t framesPerBlock = getFramesPerBlock();
	if( framesPerBlock > 0 && mAutoPullBuffer.getNumFrames() != framesPerBlock )
		mAutoPullBuffer.setSize( framesPerBlock, std::max<size_t>( mAutoPullBuffer.getNumChannels(), 2 ) );
}

void Context::removeAutoPulledNode( const NodeRef &node )
{
	size_t result = mAutoPulledNodes.erase( node );
	CI_VERIFY( result );

	mAutoPullCacheDirty = true;
	if( mAutoPulledNodes.empty() ) {
		mAutoPullRequired = false;
		mAutoPullNeedsReinit.store( false );
	}
}

void Context::processAutoPulledNodes()
{
	if( ! mAutoPullRequired )
		return;

	mAutoPullTraversal.clear();
	mAutoPullTraversal.assign( mAutoPulledNodes.begin(), mAutoPulledNodes.end() );
	mAutoPullTraversing = true;
	struct TraversalGuard {
		std::vector<NodeRef> &vec;
		bool &traversing;
		~TraversalGuard()
		{
			vec.clear();
			traversing = false;
		}
	} traversalGuard{ mAutoPullTraversal, mAutoPullTraversing };

	const size_t count = mAutoPullTraversal.size();
	for( size_t i = 0; i < count; ++i ) {
		NodeRef node = mAutoPullTraversal[i];
		if( mAutoPulledNodes.find( node ) == mAutoPulledNodes.end() )
			continue;

		mAutoPullBuffer.setNumChannels( node->getNumChannels() );
		node->pullInputs( &mAutoPullBuffer );
		if( ! node->getProcessesInPlace() )
			dsp::mixBuffers( node->getInternalBuffer(), &mAutoPullBuffer );
	}
}

const std::vector<Node *>& Context::getAutoPulledNodes()
{
	if( mAutoPullCacheDirty ) {
		mAutoPullCache.clear();
		mAutoPullCache.reserve( mAutoPulledNodes.size() );
		for( const NodeRef &node : mAutoPulledNodes )
			mAutoPullCache.push_back( node.get() );
		mAutoPullCacheDirty = false;
	}
	return mAutoPullCache;
}

// ----------------------------------------------------------------------------------------------------
// Event Scheduling
// ----------------------------------------------------------------------------------------------------

void Context::scheduleEvent( double when, const NodeRef &node, bool callFuncBeforeProcess, const std::function<void ()> &func )
{
	// TODO: support multiple events, at the moment only supporting one per node.
	if( node->mEventScheduled ) {
		cancelScheduledEvents( node );
	}

	ScopedGraphLock lock( this );
	node->mEventScheduled = true;
	mScheduledEvents.push_back( ScheduledEvent( when, node, callFuncBeforeProcess, func ) );
}

void Context::cancelScheduledEvents( const NodeRef &node )
{
	ScopedGraphLock lock( this );

	for( auto eventIt = mScheduledEvents.begin(); eventIt != mScheduledEvents.end(); ++eventIt ) {
		if( eventIt->mNode == node ) {
			// reset process frame range to an entire block
			auto &range = eventIt->mNode->mProcessFramesRange;
			range.first = 0;
			range.second = getFramesPerBlock();

			eventIt->mNode->mEventScheduled = false;
			mScheduledEvents.erase( eventIt );
			break;
		}
	}
}

// note: we should be synchronized with mMutex by the OutputDeviceNode impl, so mScheduledEvents is safe to modify
void Context::preProcessScheduledEvents()
{
	const size_t framesPerBlock = getFramesPerBlock();
	const size_t sampleRate = getSampleRate();
	if( framesPerBlock == 0 || sampleRate == 0 )
		return;

	const double blockStart = mNumProcessedSeconds.load( std::memory_order_acquire );
	const double blockEnd = blockStart + static_cast<double>( framesPerBlock ) / static_cast<double>( sampleRate );

	for( auto &event : mScheduledEvents ) {
		if( event.mEventTimeSeconds < blockEnd ) {
			event.mProcessingEvent = true;
			size_t frameOffset = 0;
			if( event.mEventTimeSeconds > blockStart ) {
				const double relFrames = ( event.mEventTimeSeconds - blockStart ) * static_cast<double>( sampleRate );
				frameOffset = std::min<size_t>( framesPerBlock, static_cast<size_t>( std::llround( relFrames ) ) );
			}
			if( event.mCallFuncBeforeProcess ) {
				event.mNode->mProcessFramesRange.first = frameOffset;
				event.mFunc();
			}
			else {
				// set the process range but don't call its function until postProcess()
				event.mNode->mProcessFramesRange.second = frameOffset;
			}
		}
	}
}

void Context::postProcessScheduledEvents( size_t framesPerBlock )
{
	for( auto eventIt = mScheduledEvents.begin(); eventIt != mScheduledEvents.end(); /* */ ) {
		if( eventIt->mProcessingEvent ) {
			// reset process frame range to an entire block
			auto &range = eventIt->mNode->mProcessFramesRange;
			range.first = 0;
			range.second = framesPerBlock;

			bool callAfter = ! eventIt->mCallFuncBeforeProcess;
			auto fn = std::move( eventIt->mFunc );
			NodeRef eventNode = eventIt->mNode;
			eventIt = mScheduledEvents.erase( eventIt );

			bool hasMoreEvents = false;
			for( const auto &other : mScheduledEvents ) {
				if( other.mNode == eventNode ) {
					hasMoreEvents = true;
					break;
				}
			}
			if( ! hasMoreEvents )
				eventNode->mEventScheduled = false;

			if( callAfter )
				fn();
		}
		else
			++eventIt;
	}
}

// ----------------------------------------------------------------------------------------------------
// Debugging Helpers
// ----------------------------------------------------------------------------------------------------

namespace {

void printRecursive( ostream &stream, const NodeRef &node, size_t depth, set<NodeRef> &traversedNodes )
{
	if( ! node )
		return;
	for( size_t i = 0; i < depth; i++ )
		stream << "-- ";

	if( traversedNodes.count( node ) ) {
		stream << node->getName() << "\t[ ** already printed ** ]" << endl;
		return;
	}

	traversedNodes.insert( node );

	string channelMode;
	switch( node->getChannelMode() ) {
		case Node::ChannelMode::SPECIFIED: channelMode = "specified"; break;
		case Node::ChannelMode::MATCHES_INPUT: channelMode = "matches input"; break;
		case Node::ChannelMode::MATCHES_OUTPUT: channelMode = "matches output"; break;
	}

	stream << node->getName() << "\t[ " << ( node->isEnabled() ? "enabled" : "disabled" );
	stream << ", ch: " << node->getNumChannels();
	stream << ", ch mode: " << channelMode;
	stream << ", " << ( node->getProcessesInPlace() ? "in-place" : "sum" );
	stream << " ]" << endl;

	for( const auto &input : node->getInputs() )
		printRecursive( stream, input, depth + 1, traversedNodes );
};

} // anonymous namespace

string Context::printGraphToString()
{
	ScopedGraphLock lock( this );
	stringstream stream;
	set<NodeRef> traversedNodes;

	if( OutputNodeRef out = getOutputSnapshot() )
		printRecursive( stream, out, 0, traversedNodes );
	else
		stream << "(no output)" << endl;

	if( ! mAutoPulledNodes.empty() ) {
		stream << "(auto-pulled:)" << endl;
		for( const auto& node : mAutoPulledNodes )
			printRecursive( stream, node, 0, traversedNodes );
	}

	return stream.str();
}

// ----------------------------------------------------------------------------------------------------
// ScopedEnableContext
// ----------------------------------------------------------------------------------------------------

ScopedEnableContext::ScopedEnableContext( Context *context )
	: mContext( context )
{
	mWasEnabled = ( mContext ? mContext->isEnabled() : false );
}

ScopedEnableContext::ScopedEnableContext( Context *context, bool enable )
	: mContext( context )
{
	if( mContext ) {
		mWasEnabled = mContext->isEnabled();
		mContext->setEnabled( enable );
	}
	else
		mWasEnabled = false;
}

ScopedEnableContext::~ScopedEnableContext()
{
	if( mContext )
		mContext->setEnabled( mWasEnabled );
}

} } // namespace cinder::audio

#endif // ! defined( CINDER_AUDIO_DISABLED )
