#include "catch.hpp"

#include "cinder/audio/Context.h"
#include "cinder/audio/Device.h"
#include "cinder/audio/Node.h"
#include "cinder/audio/NodeMath.h"
#include "cinder/audio/OutputNode.h"

#if defined( CINDER_MSW )
	#include "cinder/audio/msw/DeviceManagerWasapi.h"
	#include <mmdeviceapi.h>
	#include <Functiondiscoverykeys_devpkey.h>
#endif

#include <atomic>
#include <chrono>
#include <functional>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

using namespace std;
using namespace cinder;
using namespace cinder::audio;

namespace {

class CountingAutoPullNode : public NodeAutoPullable {
  public:
	explicit CountingAutoPullNode( const Format &format = Format() )
		: NodeAutoPullable( format )
	{
	}

	std::atomic<int> mProcessCount{ 0 };
	std::atomic<size_t> mLastNumFrames{ 0 };
	std::atomic<float> mLastFirstSample{ 0.0f };
	std::atomic<float> mLastFinalSample{ 0.0f };

  protected:
	void process( Buffer *buffer ) override
	{
		mProcessCount.fetch_add( 1 );
		if( buffer ) {
			const size_t n = buffer->getNumFrames();
			mLastNumFrames.store( n );
			if( n > 0 ) {
				mLastFirstSample.store( buffer->getChannel( 0 )[0] );
				mLastFinalSample.store( buffer->getChannel( 0 )[n - 1] );
			}
		}
	}
};

class ThrowingNode : public Node {
  public:
	explicit ThrowingNode( const Format &format = Format() )
		: Node( format )
	{
	}

	std::atomic<bool> mShouldThrow{ true };
	std::atomic<int> mProcessCount{ 0 };

  protected:
	void process( Buffer * /*buffer*/ ) override
	{
		mProcessCount.fetch_add( 1 );
		if( mShouldThrow.load() )
			throw std::runtime_error( "simulated node process failure" );
	}
};

class MockOutputNode : public OutputNode {
  public:
	explicit MockOutputNode( const Format &format = Format() )
		: OutputNode( format )
	{
		if( getChannelMode() != ChannelMode::SPECIFIED ) {
			setChannelMode( ChannelMode::SPECIFIED );
			setNumChannels( 2 );
		}
	}

	size_t getOutputSampleRate() override		{ return mSampleRate; }
	size_t getOutputFramesPerBlock() override	{ return mFramesPerBlock; }

	bool renderOneBlock( bool abortAfterPreProcess = false, bool abortAfterPull = false )
	{
		auto ctx = getContext();
		if( ! ctx )
			return false;

		lock_guard<mutex> lock( ctx->getMutex() );

		bool completedBlock = false;
		struct AbortGuard {
			Context *ctx;
			bool &completed;
			~AbortGuard()
			{
				if( ! completed )
					ctx->abortProcess();
			}
		} abortGuard{ ctx.get(), completedBlock };

		ctx->preProcess();

		if( abortAfterPreProcess || ! isInitialized() )
			return false;

		auto internalBuffer = getInternalBuffer();
		internalBuffer->zero();
		pullInputs( internalBuffer );

		if( abortAfterPull || ! isInitialized() )
			return false;

		ctx->postProcess();
		completedBlock = true;
		return true;
	}

	size_t					mSampleRate = 48000;
	size_t					mFramesPerBlock = 512;
	std::atomic<bool>		mFailStart{ false };
	std::atomic<int>		mEnableCount{ 0 };
	std::atomic<int>		mDisableCount{ 0 };
	std::atomic<int>		mInitCount{ 0 };
	std::atomic<int>		mUninitCount{ 0 };
	std::function<void()>	mOnEnableProcessing;
	std::function<void()>	mOnDisableProcessing;

  protected:
	void initialize() override		{ mInitCount.fetch_add( 1 ); }
	void uninitialize() override	{ mUninitCount.fetch_add( 1 ); }

	void enableProcessing() override
	{
		mEnableCount.fetch_add( 1 );
		if( mOnEnableProcessing )
			mOnEnableProcessing();
		if( mFailStart.load() )
			clearEnabledState();
	}

	void disableProcessing() override
	{
		mDisableCount.fetch_add( 1 );
		if( mOnDisableProcessing )
			mOnDisableProcessing();
	}
};

class MockContext : public Context {
  public:
	OutputDeviceNodeRef createOutputDeviceNode( const DeviceRef & /*device*/, const Node::Format & /*format*/ ) override
	{
		return nullptr;
	}

	InputDeviceNodeRef createInputDeviceNode( const DeviceRef & /*device*/, const Node::Format & /*format*/ ) override
	{
		return nullptr;
	}

	const OutputNodeRef& getOutput() override
	{
		if( mUseVirtualOutput )
			return mVirtualOutput;
		return Context::getOutput();
	}

	bool callTryDisableOutput( const OutputNode *output, bool *outDidDisable = nullptr )
	{
		return tryDisableOutput( output, outDidDisable );
	}

	void callRegisterAudioThreadId( const OutputNode *output, std::thread::id id )
	{
		registerAudioThreadId( output, id );
	}

	bool			mUseVirtualOutput = false;
	OutputNodeRef	mVirtualOutput;
};

} // anonymous namespace

TEST_CASE( "audio/Context" )
{
	SECTION( "enable rolls back when OutputNode::enableProcessing fails" )
	{
		auto ctx = make_shared<MockContext>();
		auto out = ctx->makeNode( new MockOutputNode() );
		out->mFailStart = true;
		ctx->setOutput( out );

		ctx->enable();
		CHECK_FALSE( ctx->isEnabled() );
		CHECK_FALSE( out->isEnabled() );
		CHECK( out->mEnableCount.load() == 1 );

		// Subsequent enable succeeds once hardware start stops failing
		out->mFailStart = false;
		ctx->enable();
		CHECK( ctx->isEnabled() );
		CHECK( out->isEnabled() );
		CHECK( out->mEnableCount.load() == 2 );

		ctx->disable();
		CHECK_FALSE( ctx->isEnabled() );
		CHECK_FALSE( out->isEnabled() );
	}

	SECTION( "disable stops virtual getOutput override without touching base mOutput" )
	{
		auto ctx = make_shared<MockContext>();
		auto customOut = ctx->makeNode( new MockOutputNode() );
		ctx->mUseVirtualOutput = true;
		ctx->mVirtualOutput = customOut;

		ctx->enable();
		CHECK( ctx->isEnabled() );
		CHECK( customOut->isEnabled() );
		CHECK( customOut->mEnableCount.load() == 1 );

		ctx->disable();
		CHECK_FALSE( ctx->isEnabled() );
		CHECK_FALSE( customOut->isEnabled() );
		CHECK( customOut->mDisableCount.load() == 1 );
	}

	SECTION( "reentrant disable from enableProcessing rolls back without deadlock" )
	{
		auto ctx = make_shared<MockContext>();
		auto out = ctx->makeNode( new MockOutputNode() );
		weak_ptr<MockContext> weakCtx = ctx;
		out->mOnEnableProcessing = [weakCtx]() {
			if( auto locked = weakCtx.lock() )
				locked->disable();
		};
		ctx->setOutput( out );

		ctx->enable();
		CHECK_FALSE( ctx->isEnabled() );
		CHECK_FALSE( out->isEnabled() );
		CHECK( out->mEnableCount.load() == 1 );
		CHECK( out->mDisableCount.load() == 1 );
	}

	SECTION( "reentrant disable during autoEnable initializeImpl rolls back cleanly" )
	{
		auto ctx = make_shared<MockContext>();
		auto out = ctx->makeNode( new MockOutputNode( Node::Format().autoEnable( true ) ) );
		weak_ptr<MockContext> weakCtx = ctx;
		out->mOnEnableProcessing = [weakCtx]() {
			if( auto locked = weakCtx.lock() )
				locked->disable();
		};
		ctx->mUseVirtualOutput = true;
		ctx->mVirtualOutput = out;
		REQUIRE_FALSE( out->isInitialized() );

		ctx->enable();
		CHECK( out->isInitialized() );
		CHECK_FALSE( ctx->isEnabled() );
		CHECK_FALSE( out->isEnabled() );
	}

	SECTION( "setOutput replacement with autoEnable output is disabled by disable and tryDisableOutput" )
	{
		auto ctx = make_shared<MockContext>();
		auto outA = ctx->makeNode( new MockOutputNode() );
		ctx->setOutput( outA );
		ctx->enable();
		REQUIRE( ctx->isEnabled() );
		REQUIRE( outA->isEnabled() );

		auto outB = ctx->makeNode( new MockOutputNode( Node::Format().autoEnable( true ) ) );
		ctx->setOutput( outB );
		REQUIRE( outB->isEnabled() );

		bool didDisable = false;
		CHECK( ctx->callTryDisableOutput( outB.get(), &didDisable ) );
		CHECK( didDisable );
		CHECK_FALSE( ctx->isEnabled() );
		CHECK_FALSE( outB->isEnabled() );
		CHECK_FALSE( outA->isEnabled() );
	}

	SECTION( "abortProcess retires fired before-process events without running auto-pulled nodes" )
	{
		auto ctx = make_shared<MockContext>();
		auto out = ctx->makeNode( new MockOutputNode() );
		ctx->setOutput( out );
		ctx->initializeAllNodes();

		auto autoPull = ctx->makeNode( new CountingAutoPullNode( Node::Format().autoEnable( true ) ) );
		ctx->addAutoPulledNode( autoPull );
		autoPull->enable();
		ctx->initializeNode( autoPull );

		int callbackCount = 0;
		ctx->scheduleEvent( 0.0, out, /* callFuncBeforeProcess = */ true, [&]() {
			callbackCount++;
		} );

		// Abort block right after preProcess (simulating teardown triggered in scheduled callback)
		CHECK_FALSE( out->renderOneBlock( /* abortAfterPreProcess = */ true ) );
		CHECK( callbackCount == 1 );
		CHECK( autoPull->mProcessCount.load() == 0 );

		// Next normal block must not replay the retired event and must pull auto-pulled nodes
		CHECK( out->renderOneBlock() );
		CHECK( callbackCount == 1 );
		CHECK( autoPull->mProcessCount.load() == 1 );
	}

	SECTION( "throwing node in pullInputs retires already-fired before-process event via AbortGuard" )
	{
		auto ctx = make_shared<MockContext>();
		auto out = ctx->makeNode( new MockOutputNode() );
		auto badNode = ctx->makeNode( new ThrowingNode( Node::Format().autoEnable( true ) ) );
		ctx->setOutput( out );
		badNode >> out;
		ctx->initializeAllNodes();

		int preEventCount = 0;
		ctx->scheduleEvent( 0.0, out, /* callFuncBeforeProcess = */ true, [&]() {
			preEventCount++;
		} );

		CHECK_THROWS_AS( out->renderOneBlock(), std::runtime_error );
		CHECK( preEventCount == 1 );

		// Recover and render next block: fired before-process event must not replay
		badNode->mShouldThrow = false;
		CHECK( out->renderOneBlock() );
		CHECK( preEventCount == 1 );
	}

	SECTION( "postProcessScheduledEvents erases before invoking so throwing callback does not replay" )
	{
		auto ctx = make_shared<MockContext>();
		auto out = ctx->makeNode( new MockOutputNode() );
		ctx->setOutput( out );
		ctx->initializeAllNodes();

		int throwingPostCount = 0;
		ctx->scheduleEvent( 0.0, out, /* callFuncBeforeProcess = */ false, [&]() {
			throwingPostCount++;
			throw std::runtime_error( "post-process callback failure" );
		} );

		CHECK_THROWS_AS( out->renderOneBlock(), std::runtime_error );
		CHECK( throwingPostCount == 1 );

		// Next block must not replay the throwing post-process event
		CHECK( out->renderOneBlock() );
		CHECK( throwingPostCount == 1 );

		// A fresh event scheduled afterwards runs cleanly
		int followUpCount = 0;
		ctx->scheduleEvent( 0.0, out, /* callFuncBeforeProcess = */ false, [&]() {
			followUpCount++;
		} );

		CHECK( out->renderOneBlock() );
		CHECK( followUpCount == 1 );
	}

	SECTION( "concurrent control-thread enable/disable and audio-thread disable/tryDisableOutput do not deadlock" )
	{
		auto ctx = make_shared<MockContext>();
		auto out = ctx->makeNode( new MockOutputNode() );
		ctx->setOutput( out );
		ctx->initializeAllNodes();

		std::atomic<bool> audioReady{ false };
		std::atomic<bool> stopWorker{ false };
		std::atomic<int> blocksRendered{ 0 };

		std::thread audioThread( [&]() {
			ctx->callRegisterAudioThreadId( out.get(), std::this_thread::get_id() );
			audioReady = true;
			int iter = 0;
			while( ! stopWorker.load() ) {
				out->renderOneBlock();
				blocksRendered.fetch_add( 1 );
				if( ( iter % 5 ) == 0 )
					ctx->disable();
				else if( ( iter % 7 ) == 0 )
					ctx->callTryDisableOutput( out.get() );
				iter++;
				std::this_thread::yield();
			}
		} );

		while( ! audioReady.load() )
			std::this_thread::yield();

		for( int i = 0; i < 400; i++ ) {
			ctx->enable();
			if( ( i % 3 ) == 0 )
				ctx->scheduleEvent( 0.0, out, true, []() {} );
			if( ( i % 2 ) == 0 )
				ctx->disable();
			std::this_thread::yield();
		}

		while( blocksRendered.load() < 20 )
			std::this_thread::yield();

		stopWorker = true;
		audioThread.join();

		// Final disable leaves both context and output cleanly disabled
		ctx->disable();
		CHECK_FALSE( ctx->isEnabled() );
		CHECK_FALSE( out->isEnabled() );
		CHECK( blocksRendered.load() >= 20 );
	}

	SECTION( "initializeAllNodes resizes mAutoPullBuffer and Param internal buffers on grow and shrink" )
	{
		class ResizableOutputNode : public MockOutputNode {
		  public:
			explicit ResizableOutputNode( const Format &format = Format() )
				: MockOutputNode( format )
			{
			}

			size_t mFramesPerBlock = 256;
			size_t getOutputFramesPerBlock() override { return mFramesPerBlock; }
		};

		auto ctx = make_shared<MockContext>();
		auto out = ctx->makeNode( new ResizableOutputNode() );
		ctx->setOutput( out );

		auto addNode = ctx->makeNode( new AddNode( 1.0f, Node::Format().autoEnable( true ) ) );
		auto autoPull = ctx->makeNode( new CountingAutoPullNode( Node::Format().autoEnable( true ) ) );
		addNode >> autoPull;
		{
			lock_guard<mutex> lock( ctx->getMutex() );
			ctx->addAutoPulledNode( autoPull );
		}
		ctx->initializeAllNodes();

		// Switch AddNode from summing (2 inputs at 256 frames, leaving a non-empty 256-frame internal buffer)
		// back to in-place (1 input) before growing to 1024 frames, verifying Param does not size from the stale buffer.
		auto srcA = ctx->makeNode( new AddNode( 0.25f, Node::Format().autoEnable( true ) ) );
		auto srcB = ctx->makeNode( new AddNode( 0.25f, Node::Format().autoEnable( true ) ) );
		srcA >> addNode;
		srcB >> addNode;
		ctx->initializeAllNodes();

		// Allocate Param internal buffer at 256 frames via a ramp (0 -> 1 over 1 second at 48 kHz)
		addNode->getParam()->applyRamp( 0.0f, 1.0f, 1.0f );
		CHECK( out->renderOneBlock() );
		CHECK( autoPull->mLastNumFrames.load() == 256 );
		CHECK( autoPull->mLastFinalSample.load() > autoPull->mLastFirstSample.load() );

		// Disconnect second input so addNode reverts to in-place with a stale 256-frame mInternalBuffer, then grow to 1024.
		srcB->disconnect( addNode );
		ctx->uninitializeAllNodes();
		out->mFramesPerBlock = 1024;
		ctx->initializeAllNodes();

		CHECK( out->renderOneBlock() );
		CHECK( autoPull->mLastNumFrames.load() == 1024 );
		CHECK( autoPull->mLastFinalSample.load() > autoPull->mLastFirstSample.load() );

		// Remove last auto-pulled node at 1024 frames, shrink to 128, then re-add auto-pulled node
		// to verify addAutoPulledNode() also shrinks the retained mAutoPullBuffer.
		{
			lock_guard<mutex> lock( ctx->getMutex() );
			ctx->removeAutoPulledNode( autoPull );
		}
		ctx->uninitializeAllNodes();
		out->mFramesPerBlock = 128;
		ctx->initializeAllNodes();
		{
			lock_guard<mutex> lock( ctx->getMutex() );
			ctx->addAutoPulledNode( autoPull );
		}

		CHECK( out->renderOneBlock() );
		CHECK( autoPull->mLastNumFrames.load() == 128 );
		CHECK( autoPull->mLastFinalSample.load() > autoPull->mLastFirstSample.load() );
		// Verify Param actually evaluated a 128-frame ramp slice (not 1024): Param::getValue() records the last
		// sample Param::eval() wrote (frame 256 + 1024 + 128 - 1 = 1407 at 48 kHz), distinguishing 128 from 1024.
		CHECK( addNode->getParam()->getValue() == Approx( 1407.0f / 48000.0f ).margin( 1e-5f ) );

		// Verify getAutoPulledNodes() cache stays consistent under getMutex()
		{
			lock_guard<mutex> lock( ctx->getMutex() );
			CHECK( ctx->getAutoPulledNodes().size() == 1 );
			CHECK( ctx->getAutoPulledNodes()[0] == autoPull.get() );
			ctx->removeAutoPulledNode( autoPull );
			CHECK( ctx->getAutoPulledNodes().empty() );
		}
	}

	SECTION( "setOutput(nullptr) disables an active context so a replacement output can be enabled" )
	{
		auto ctx = make_shared<MockContext>();
		auto outA = ctx->makeNode( new MockOutputNode() );
		ctx->setOutput( outA );
		ctx->enable();
		REQUIRE( ctx->isEnabled() );
		REQUIRE( outA->isEnabled() );

		CHECK_NOTHROW( ctx->setOutput( nullptr ) );
		CHECK_FALSE( ctx->isEnabled() );
		CHECK_FALSE( outA->isEnabled() );
		CHECK( ctx->getOutput() == nullptr );

		auto outB = ctx->makeNode( new MockOutputNode() );
		ctx->setOutput( outB );
		ctx->enable();
		CHECK( ctx->isEnabled() );
		CHECK( outB->isEnabled() );

		ctx->disable();
		CHECK_FALSE( ctx->isEnabled() );
		CHECK_FALSE( outB->isEnabled() );
	}

	SECTION( "initializeAllNodes resizes mAutoPullBuffer for contexts overriding virtual getOutput" )
	{
		class VirtualOutputContext : public MockContext {
		  public:
			OutputNodeRef mVirtualOutput;
			const OutputNodeRef& getOutput() override { return mVirtualOutput; }
		};

		auto ctx = make_shared<VirtualOutputContext>();
		auto out = ctx->makeNode( new MockOutputNode() );
		out->mFramesPerBlock = 256;
		ctx->mVirtualOutput = out;

		auto autoPull = ctx->makeNode( new CountingAutoPullNode( Node::Format().autoEnable( true ) ) );
		{
			lock_guard<mutex> lock( ctx->getMutex() );
			ctx->addAutoPulledNode( autoPull );
		}
		ctx->initializeAllNodes();
		ctx->initializeNode( out );
		CHECK( out->renderOneBlock() );
		CHECK( autoPull->mLastNumFrames.load() == 256 );

		ctx->uninitializeAllNodes();
		out->mFramesPerBlock = 1024;
		ctx->initializeAllNodes();
		ctx->initializeNode( out );
		CHECK( out->renderOneBlock() );
		CHECK( autoPull->mLastNumFrames.load() == 1024 );

		{
			lock_guard<mutex> lock( ctx->getMutex() );
			ctx->removeAutoPulledNode( autoPull );
		}
	}

	SECTION( "processAutoPulledNodes tolerates audio-thread add and remove mutations during traversal" )
	{
		class MutatingAutoPullNode : public Node {
		  public:
			explicit MutatingAutoPullNode( const Format &format = Format() )
				: Node( format )
			{
			}

			std::function<void()> mOnProcess;
			std::atomic<int> mProcessCount{ 0 };

		  protected:
			void process( Buffer * /*buffer*/ ) override
			{
				mProcessCount.fetch_add( 1 );
				if( mOnProcess )
					mOnProcess();
			}
		};

		auto ctx = make_shared<MockContext>();
		auto out = ctx->makeNode( new MockOutputNode() );
		ctx->setOutput( out );

		auto nodeA = ctx->makeNode( new MutatingAutoPullNode( Node::Format().autoEnable( true ) ) );
		auto nodeB = ctx->makeNode( new MutatingAutoPullNode( Node::Format().autoEnable( true ) ) );
		auto nodeC = ctx->makeNode( new MutatingAutoPullNode( Node::Format().autoEnable( true ) ) );
		auto nodeAdded = ctx->makeNode( new MutatingAutoPullNode( Node::Format().autoEnable( true ) ) );
		ctx->initializeNode( nodeAdded );

		// Deterministic removal: whichever of A/B runs first removes itself and the other, and adds nodeAdded.
		bool mutated = false;
		auto mutateFn = [&]() {
			if( mutated )
				return;
			mutated = true;
			ctx->removeAutoPulledNode( nodeA );
			ctx->removeAutoPulledNode( nodeB );
			ctx->addAutoPulledNode( nodeAdded );
		};
		nodeA->mOnProcess = mutateFn;
		nodeB->mOnProcess = mutateFn;

		{
			lock_guard<mutex> lock( ctx->getMutex() );
			ctx->addAutoPulledNode( nodeA );
			ctx->addAutoPulledNode( nodeB );
			ctx->addAutoPulledNode( nodeC );
		}
		ctx->initializeAllNodes();

		CHECK( out->renderOneBlock() );
		// Exactly one of A or B should have run (the other was removed mid-traversal and skipped), C still ran.
		CHECK( nodeA->mProcessCount.load() + nodeB->mProcessCount.load() == 1 );
		CHECK( nodeC->mProcessCount.load() == 1 );
		CHECK( nodeAdded->mProcessCount.load() == 0 );

		// Next block should pull nodeC and nodeAdded, not nodeA or nodeB.
		CHECK( out->renderOneBlock() );
		CHECK( nodeA->mProcessCount.load() + nodeB->mProcessCount.load() == 1 );
		CHECK( nodeC->mProcessCount.load() == 2 );
		CHECK( nodeAdded->mProcessCount.load() == 1 );

		{
			lock_guard<mutex> lock( ctx->getMutex() );
			CHECK( ctx->getAutoPulledNodes().size() == 2 );
			ctx->removeAutoPulledNode( nodeC );
			ctx->removeAutoPulledNode( nodeAdded );
			CHECK( ctx->getAutoPulledNodes().empty() );
		}

		// Add-only growth past current mAutoPullTraversal capacity during process() must not invalidate traversal.
		auto grower = ctx->makeNode( new MutatingAutoPullNode( Node::Format().autoEnable( true ) ) );
		vector<shared_ptr<MutatingAutoPullNode>> extras;
		for( int i = 0; i < 8; ++i ) {
			auto n = ctx->makeNode( new MutatingAutoPullNode( Node::Format().autoEnable( true ) ) );
			ctx->initializeNode( n );
			extras.push_back( n );
		}
		bool grew = false;
		grower->mOnProcess = [&]() {
			if( grew )
				return;
			grew = true;
			for( const auto &n : extras )
				ctx->addAutoPulledNode( n );
		};
		{
			lock_guard<mutex> lock( ctx->getMutex() );
			ctx->addAutoPulledNode( grower );
		}
		ctx->initializeAllNodes();

		CHECK( out->renderOneBlock() );
		CHECK( grower->mProcessCount.load() == 1 );
		CHECK( out->renderOneBlock() );
		CHECK( grower->mProcessCount.load() == 2 );
		for( const auto &n : extras )
			CHECK( n->mProcessCount.load() == 1 );

		{
			lock_guard<mutex> lock( ctx->getMutex() );
			ctx->removeAutoPulledNode( grower );
			for( const auto &n : extras )
				ctx->removeAutoPulledNode( n );
			CHECK( ctx->getAutoPulledNodes().empty() );
		}
	}

	SECTION( "NodeAutoPullable::disconnectAllOutputs on the audio thread does not deadlock" )
	{
		class SelfDisconnectingAutoPullNode : public NodeAutoPullable {
		  public:
			explicit SelfDisconnectingAutoPullNode( const Format &format = Format() )
				: NodeAutoPullable( format )
			{
			}

			std::atomic<int> mProcessCount{ 0 };

		  protected:
			void process( Buffer * /*buffer*/ ) override
			{
				mProcessCount.fetch_add( 1 );
				disconnectAllOutputs();
			}
		};

		auto ctx = make_shared<MockContext>();
		auto out = ctx->makeNode( new MockOutputNode() );
		ctx->setOutput( out );

		auto src = ctx->makeNode( new AddNode( 1.0f, Node::Format().autoEnable( true ) ) );
		auto autoPull = ctx->makeNode( new SelfDisconnectingAutoPullNode( Node::Format().autoEnable( true ) ) );
		src >> autoPull;
		ctx->initializeAllNodes();

		{
			lock_guard<mutex> lock( ctx->getMutex() );
			REQUIRE( ctx->getAutoPulledNodes().size() == 1 );
		}

		// renderOneBlock() holds ctx->getMutex() and sets audio thread ID via preProcess().
		CHECK( out->renderOneBlock() );
		CHECK( autoPull->mProcessCount.load() == 1 );
		{
			lock_guard<mutex> lock( ctx->getMutex() );
			CHECK( ctx->getAutoPulledNodes().empty() );
		}

		// Zero-input Node::disconnectAllInputs() on the audio thread must not deadlock either.
		class ZeroInputSelfDisconnectNode : public NodeAutoPullable {
		  public:
			explicit ZeroInputSelfDisconnectNode( const Format &format = Format() )
				: NodeAutoPullable( format )
			{
			}
			std::atomic<int> mProcessCount{ 0 };
		  protected:
			void process( Buffer * /*buffer*/ ) override
			{
				mProcessCount.fetch_add( 1 );
				disconnectAllInputs();
				disconnectAllOutputs();
			}
		};

		auto zeroIn = ctx->makeNode( new ZeroInputSelfDisconnectNode( Node::Format().autoEnable( true ) ) );
		{
			lock_guard<mutex> lock( ctx->getMutex() );
			ctx->addAutoPulledNode( zeroIn );
		}
		ctx->initializeAllNodes();
		CHECK( out->renderOneBlock() );
		CHECK( zeroIn->mProcessCount.load() == 1 );
	}

	SECTION( "reentrant setOutput(nullptr) inside enableProcessing rolls back enable cleanly" )
	{
		auto ctx = make_shared<MockContext>();
		auto out = ctx->makeNode( new MockOutputNode() );
		out->mOnEnableProcessing = [&]() {
			ctx->setOutput( nullptr );
		};
		ctx->setOutput( out );

		ctx->enable();
		CHECK_FALSE( ctx->isEnabled() );
		CHECK_FALSE( out->isEnabled() );
		CHECK( ctx->getOutput() == nullptr );
	}

	SECTION( "setOutput(nullptr) disables directly-enabled output and uninitializes output before upstream nodes" )
	{
		vector<string> uninitOrder;

		class OrderTrackingOutput : public MockOutputNode {
		  public:
			explicit OrderTrackingOutput( vector<string> &order ) : mOrder( order ) {}
			vector<string> &mOrder;
		  protected:
			void uninitialize() override
			{
				mOrder.push_back( "output" );
				MockOutputNode::uninitialize();
			}
		};

		class OrderTrackingUpstream : public Node {
		  public:
			explicit OrderTrackingUpstream( vector<string> &order ) : Node( Format().autoEnable( true ) ), mOrder( order ) {}
			vector<string> &mOrder;
		  protected:
			void uninitialize() override { mOrder.push_back( "upstream" ); }
		};

		auto ctx = make_shared<MockContext>();
		auto out = ctx->makeNode( new OrderTrackingOutput( uninitOrder ) );
		auto upstream = ctx->makeNode( new OrderTrackingUpstream( uninitOrder ) );
		ctx->setOutput( out );
		upstream >> out;

		// Enable output directly (Context::isEnabled() remains false)
		out->enable();
		REQUIRE( out->isEnabled() );
		REQUIRE_FALSE( ctx->isEnabled() );
		int enableCountBefore = out->mEnableCount.load();

		ctx->setOutput( nullptr );
		CHECK_FALSE( out->isEnabled() );
		REQUIRE( uninitOrder.size() == 2 );
		CHECK( uninitOrder[0] == "output" );
		CHECK( uninitOrder[1] == "upstream" );

		// Reattaching and enabling must actually re-run enableProcessing()
		ctx->setOutput( out );
		ctx->enable();
		CHECK( out->isEnabled() );
		CHECK( out->mEnableCount.load() == enableCountBefore + 1 );
		ctx->disable();
	}
}

namespace {

class MockDeviceManager : public DeviceManager {
  public:
	const vector<DeviceRef>& getDevices() override { return mDevices; }
	DeviceRef getDefaultOutput() override { return mDevices.empty() ? DeviceRef() : mDevices.front(); }
	DeviceRef getDefaultInput() override { return DeviceRef(); }

	string getName( const DeviceRef & ) override { return "MockDevice"; }
	size_t getNumInputChannels( const DeviceRef & ) override { return 0; }
	size_t getNumOutputChannels( const DeviceRef & ) override { return 2; }
	size_t getSampleRate( const DeviceRef & ) override { return mSampleRate; }
	size_t getFramesPerBlock( const DeviceRef & ) override { return mFramesPerBlock; }

	void setSampleRate( const DeviceRef &, size_t sr ) override { mSampleRate = sr; }
	void setFramesPerBlock( const DeviceRef &, size_t fpb ) override { mFramesPerBlock = fpb; }

	DeviceRef makeSyntheticDevice( const string &key, const string &name )
	{
		return createDevice( key, name );
	}

	void triggerSignals( const DeviceRef &defaultOut, const DeviceRef &defaultIn )
	{
		mSignalDevicesChanged->emit();
		mSignalDefaultOutputChanged->emit( defaultOut );
		mSignalDefaultInputChanged->emit( defaultIn );
	}

	void triggerParamsChanged( const DeviceRef &dev )
	{
		emitParamsWillChange( dev );
		emitParamsDidChange( dev );
	}

	size_t mSampleRate = 48000;
	size_t mFramesPerBlock = 512;
};

} // anonymous namespace

#if defined( CINDER_MSW )

namespace cinder { namespace audio { namespace msw {

struct DeviceManagerWasapiTestAccess {
	using DeviceInfo = DeviceManagerWasapi::DeviceInfo;
	using ScanResult = DeviceManagerWasapi::ScanResult;

	static unique_ptr<DeviceManagerWasapi> create( DeviceManagerWasapi::ScanFunc scanFunc,
		chrono::milliseconds quiet = chrono::milliseconds( 5 ),
		chrono::milliseconds maxWait = chrono::milliseconds( 15 ) )
	{
		return unique_ptr<DeviceManagerWasapi>( new DeviceManagerWasapi( move( scanFunc ), /*registerComCallback=*/false, quiet, maxWait ) );
	}

	static ::IMMNotificationClient* createClient( const DeviceManagerWasapi &mgr )
	{
		return mgr.createTestNotificationClient();
	}

	static uint64_t pendingDispatchEpoch( const DeviceManagerWasapi &mgr )
	{
		return mgr.pendingDispatchEpoch();
	}

	static bool waitForPendingDispatchEpochGreaterThan( const DeviceManagerWasapi &mgr, uint64_t prevEpoch,
		chrono::milliseconds timeout = chrono::milliseconds( 1000 ) )
	{
		const auto deadline = chrono::steady_clock::now() + timeout;
		while( chrono::steady_clock::now() < deadline ) {
			if( mgr.pendingDispatchEpoch() > prevEpoch )
				return true;
			this_thread::sleep_for( chrono::milliseconds( 2 ) );
		}
		return mgr.pendingDispatchEpoch() > prevEpoch;
	}

	static bool waitForPendingDispatch( const DeviceManagerWasapi &mgr, chrono::milliseconds timeout = chrono::milliseconds( 1000 ) )
	{
		const auto deadline = chrono::steady_clock::now() + timeout;
		while( chrono::steady_clock::now() < deadline ) {
			if( mgr.hasPendingDispatch() )
				return true;
			this_thread::sleep_for( chrono::milliseconds( 2 ) );
		}
		return mgr.hasPendingDispatch();
	}

	static DeviceInfo makeEndpoint( const string &key, const wstring &endpointId, const string &name,
		DeviceInfo::Usage usage, size_t channels, size_t sr, size_t fpb, uint16_t bits = 32, uint32_t mask = 0x3, uint16_t validBits = 0 )
	{
		DeviceInfo info;
		info.mKey = key;
		info.mEndpointId = endpointId;
		info.mName = name;
		info.mUsage = usage;
		info.mState = DEVICE_STATE_ACTIVE;
		info.mNumChannels = channels;
		info.mSampleRate = sr;
		info.mFramesPerBlock = fpb;
		info.mHardwareSampleRate = sr;
		info.mHardwareFramesPerBlock = fpb;
		info.mHardwareBitsPerSample = bits;
		info.mHardwareValidBitsPerSample = validBits ? validBits : bits;
		info.mHardwareChannelMask = mask;
		info.mActive = true;
		return info;
	}
};

} } } // namespace cinder::audio::msw

#endif

TEST_CASE( "audio/DeviceManager" )
{
	SECTION( "signals and null-safe params helpers work without hardware" )
	{
		MockDeviceManager mgr;
		auto fakeDev = mgr.makeSyntheticDevice( "mock-key-1", "Mock Output" );
		REQUIRE( fakeDev );
		CHECK( fakeDev->getKey() == "mock-key-1" );
		CHECK( fakeDev->getName() == "Mock Output" );

		int devicesChangedCount = 0;
		int defaultOutCount = 0;
		int defaultInCount = 0;
		DeviceRef receivedOut;
		DeviceRef receivedIn;

		auto c1 = mgr.getSignalDevicesChanged().connect( [&]() { devicesChangedCount++; } );
		auto c2 = mgr.getSignalDefaultOutputChanged().connect( [&]( const DeviceRef &d ) {
			defaultOutCount++;
			receivedOut = d;
		} );
		auto c3 = mgr.getSignalDefaultInputChanged().connect( [&]( const DeviceRef &d ) {
			defaultInCount++;
			receivedIn = d;
		} );

		mgr.triggerSignals( fakeDev, DeviceRef() );
		CHECK( devicesChangedCount == 1 );
		CHECK( defaultOutCount == 1 );
		CHECK( defaultInCount == 1 );
		CHECK( receivedOut == fakeDev );
		CHECK_FALSE( receivedIn );

		// Null DeviceRef to emitParamsWillChange/DidChange must not crash
		CHECK_NOTHROW( mgr.triggerParamsChanged( DeviceRef() ) );

		int willCount = 0;
		int didCount = 0;
		auto pw = fakeDev->getSignalParamsWillChange().connect( [&]() { willCount++; } );
		auto pd = fakeDev->getSignalParamsDidChange().connect( [&]() { didCount++; } );
		mgr.triggerParamsChanged( fakeDev );
		// Test Device::updateFormat() when setSampleRate() synchronously replaces Context::deviceManager()
		{
			struct ScopedMasterReset {
				~ScopedMasterReset() { Context::setMaster( nullptr, nullptr ); }
			} masterReset;

			MockDeviceManager *replacementRaw = nullptr;
			class ReplacingDeviceManager : public MockDeviceManager {
			  public:
				explicit ReplacingDeviceManager( MockDeviceManager **outReplacement )
					: mOutReplacement( outReplacement )
				{
					mFramesPerBlock = 256;
				}
				void setSampleRate( const DeviceRef &, size_t sr ) override
				{
					mSampleRate = sr;
					// Simulate PulseAudio-style synchronous emission whose slot replaces the manager
					auto *nextMgr = new MockDeviceManager(); // default mFramesPerBlock == 512
					*mOutReplacement = nextMgr;
					Context::setMaster( new MockContext(), nextMgr );
				}
				MockDeviceManager **mOutReplacement = nullptr;
			};

			auto *replacingMgr = new ReplacingDeviceManager( &replacementRaw );
			DeviceRef dev = replacingMgr->makeSyntheticDevice( "replace-key", "Replace Dev" );
			Context::setMaster( new MockContext(), replacingMgr );

			// Prime caches with original manager's values (48000, 256) before requesting (44100, 256)
			REQUIRE( dev->getSampleRate() == 48000 );
			REQUIRE( dev->getFramesPerBlock() == 256 );

			CHECK_NOTHROW( dev->updateFormat( Device::Format().sampleRate( 44100 ).framesPerBlock( 256 ) ) );
			REQUIRE( replacementRaw != nullptr );
			CHECK( replacementRaw->mFramesPerBlock == 256 ); // replacement manager received 256 despite matching old cache
			CHECK( dev->getSampleRate() == 48000 );
			CHECK( dev->getFramesPerBlock() == 256 );
		}
	}

	SECTION( "base Context::getOutput() lazy creation does not double-initialize nodes connecting to retained auto-pulled nodes" )
	{
		struct ScopedMasterReset {
			~ScopedMasterReset() { Context::setMaster( nullptr, nullptr ); }
		} masterReset;

		class SimpleMockOutputDeviceNode : public OutputDeviceNode {
		  public:
			SimpleMockOutputDeviceNode( const DeviceRef &dev, const Format &fmt = Format() )
				: OutputDeviceNode( dev, fmt )
			{
			}
			bool renderOneBlock()
			{
				auto ctx = getContext();
				if( ! ctx )
					return false;
				lock_guard<mutex> lock( ctx->getMutex() );
				ctx->preProcess();
				auto buf = getInternalBuffer();
				buf->zero();
				pullInputs( buf );
				ctx->postProcess();
				return true;
			}
		  protected:
			void enableProcessing() override {}
			void disableProcessing() override {}
		};

		class BaseLazyOutputContext : public MockContext {
		  public:
			DeviceRef mDev;
			OutputDeviceNodeRef createOutputDeviceNode( const DeviceRef & /*device*/, const Node::Format &format ) override
			{
				return makeNode( new SimpleMockOutputDeviceNode( mDev, format ) );
			}
		};

		class InitCountNode : public Node {
		  public:
			explicit InitCountNode() : Node( Format().autoEnable( true ) ) {}
			std::atomic<int> mInitCount{ 0 };
		  protected:
			void initialize() override { mInitCount.fetch_add( 1 ); }
		};

		auto *mgr = new MockDeviceManager();
		mgr->mFramesPerBlock = 256;
		DeviceRef dev = mgr->makeSyntheticDevice( "lazy-base-dev", "Lazy Base Dev" );
		auto *rawCtx = new BaseLazyOutputContext();
		rawCtx->mDev = dev;
		Context::setMaster( rawCtx, mgr );
		auto *ctx = Context::master();

		auto src = ctx->makeNode( new AddNode( 1.0f, Node::Format().autoEnable( true ) ) );
		auto autoPull = ctx->makeNode( new CountingAutoPullNode( Node::Format().autoEnable( true ) ) );
		src >> autoPull;
		ctx->initializeAllNodes();

		// Detach output: base mOutput becomes null and mAutoPullNeedsReinit is set.
		ctx->setOutput( nullptr );
		CHECK_FALSE( autoPull->isInitialized() );

		// Change device block size and connect a new node directly to the retained auto-pulled node
		// so Node::initializeImpl() -> getFramesPerBlock() -> base Context::getOutput() runs mid-init.
		mgr->mFramesPerBlock = 1024;
		dev->updateFormat( Device::Format().framesPerBlock( 1024 ) );
		auto newUpstream = ctx->makeNode( new InitCountNode() );
		newUpstream >> autoPull;
		CHECK( newUpstream->mInitCount.load() == 1 );

		// Direct enable on the lazily created output must reinitialize retained auto-pulled nodes and resize mAutoPullBuffer.
		ctx->getOutput()->enable();
		CHECK( autoPull->isInitialized() );
		CHECK( newUpstream->mInitCount.load() == 1 );

		auto outDev = std::dynamic_pointer_cast<SimpleMockOutputDeviceNode>( ctx->getOutput() );
		REQUIRE( outDev != nullptr );
		auto outOnlySrc = ctx->makeNode( new AddNode( 0.25f, Node::Format().autoEnable( true ) ) );
		outOnlySrc >> outDev;
		REQUIRE( outOnlySrc->isInitialized() );
		CHECK( outDev->renderOneBlock() );
		CHECK( autoPull->mLastNumFrames.load() == 1024 );

		// Detaching a directly enabled lazy output must disable & uninitialize it, its upstream nodes, and auto-pulled nodes.
		ctx->setOutput( nullptr );
		CHECK_FALSE( outDev->isEnabled() );
		CHECK_FALSE( outDev->isInitialized() );
		CHECK_FALSE( outOnlySrc->isInitialized() );
		CHECK_FALSE( autoPull->isInitialized() );

		// Keeping the detached OutputDeviceNode alive while updating its device format must neither
		// pre-initialize the detached graph nor disturb a subsequent active replacement output.
		mgr->mFramesPerBlock = 512;
		dev->updateFormat( Device::Format().framesPerBlock( 512 ) );
		REQUIRE_FALSE( autoPull->isInitialized() );

		// Subsequent enable() lazily creates a new 512-frame output and reinitializes retained auto-pulled nodes.
		ctx->enable();
		REQUIRE( ctx->isEnabled() );
		CHECK( autoPull->isInitialized() );

		auto outDev2 = std::dynamic_pointer_cast<SimpleMockOutputDeviceNode>( ctx->getOutput() );
		REQUIRE( outDev2 != nullptr );
		REQUIRE( outDev2 != outDev );
		CHECK( outDev2->isEnabled() );
		CHECK( outDev2->renderOneBlock() );
		CHECK( autoPull->mLastNumFrames.load() == 512 );

		// While outDev3 is actively enabled on another device, format changes on detached outDev's device must not disable outDev3.
		ctx->disable();
		DeviceRef dev2 = mgr->makeSyntheticDevice( "lazy-base-dev-2", "Lazy Base Dev 2" );
		auto outDev3 = ctx->makeNode( new SimpleMockOutputDeviceNode( dev2 ) );
		ctx->setOutput( outDev3 );
		ctx->enable();
		REQUIRE( ctx->isEnabled() );
		REQUIRE( outDev3->isEnabled() );

		// Mutating dev (owned by detached outDev/outDev2) must leave active outDev3 running.
		dev->updateFormat( Device::Format().framesPerBlock( 256 ) );
		CHECK( ctx->isEnabled() );
		CHECK( outDev3->isEnabled() );

		ctx->setOutput( nullptr );
		CHECK_FALSE( ctx->isEnabled() );
		CHECK_FALSE( outDev3->isEnabled() );
		CHECK_FALSE( outDev3->isInitialized() );
		CHECK_FALSE( autoPull->isInitialized() );
	}

#if defined( CINDER_MSW )
	SECTION( "DeviceManagerWasapi COM NotificationClient QueryInterface, refcounting, and late callbacks after destruction" )
	{
		using TestAccess = msw::DeviceManagerWasapiTestAccess;

		TestAccess::ScanResult scan;
		scan.mSucceeded = true;
		auto mgr = TestAccess::create( [scan]() { return scan; } );

		::IMMNotificationClient *client = TestAccess::createClient( *mgr );
		REQUIRE( client != nullptr );

		// QueryInterface contracts
		void *outObj = nullptr;
		CHECK( client->QueryInterface( IID_IUnknown, nullptr ) == E_POINTER );
		CHECK( client->QueryInterface( IID_IUnknown, &outObj ) == S_OK );
		CHECK( outObj == static_cast<::IMMNotificationClient *>( client ) );
		CHECK( client->Release() == 1 );

		outObj = nullptr;
		CHECK( client->QueryInterface( __uuidof( ::IMMNotificationClient ), &outObj ) == S_OK );
		CHECK( outObj == static_cast<::IMMNotificationClient *>( client ) );
		CHECK( client->Release() == 1 );

		outObj = reinterpret_cast<void *>( 0x1 );
		CHECK( client->QueryInterface( IID_IDispatch, &outObj ) == E_NOINTERFACE );
		CHECK( outObj == nullptr );

		// Retain COM ref past DeviceManagerWasapi destruction; late callbacks must be safe no-ops
		CHECK( client->AddRef() == 2 );
		mgr.reset();

		CHECK( client->OnDeviceAdded( L"ep-late" ) == S_OK );
		CHECK( client->OnDeviceRemoved( nullptr ) == S_OK );
		CHECK( client->OnDeviceStateChanged( L"ep-late", DEVICE_STATE_UNPLUGGED ) == S_OK );
		CHECK( client->OnDefaultDeviceChanged( eRender, eConsole, nullptr ) == S_OK );
		CHECK( client->OnPropertyValueChanged( L"ep-late", PKEY_AudioEngine_DeviceFormat ) == S_OK );

		CHECK( client->Release() == 1 );
		CHECK( client->Release() == 0 );
	}

	SECTION( "DeviceManagerWasapi deterministic hardware-free lifecycle: identity, stale metadata, format changes, snapshots, and teardown" )
	{
		using TestAccess = msw::DeviceManagerWasapiTestAccess;
		using Usage = TestAccess::DeviceInfo::Usage;

		mutex scanMutex;
		std::atomic<int> scanCount{ 0 };
		TestAccess::ScanResult currentScan;
		currentScan.mSucceeded = true;
		currentScan.mScannedDevices = {
			TestAccess::makeEndpoint( "ep-in-1", L"ep-in-1", "Test Mic", Usage::INPUT, 1, 48000, 480, 16, 0x4 ),
			TestAccess::makeEndpoint( "ep-out-1", L"ep-out-1", "Test Speakers", Usage::OUTPUT, 2, 44100, 441, 16, 0x3 )
		};
		currentScan.mDefaultInputKey = "ep-in-1";
		currentScan.mDefaultOutputKey = "ep-out-1";

		struct ScopedMasterReset {
			~ScopedMasterReset() { Context::setMaster( nullptr, nullptr ); }
		} masterReset;

		auto mgrOwned = TestAccess::create( [&]() {
			scanCount.fetch_add( 1, std::memory_order_release );
			lock_guard<mutex> lock( scanMutex );
			return currentScan;
		} );
		// Install our fake-scan manager as Context::deviceManager() so public Device::getSampleRate()/getFramesPerBlock()
		// and OutputDeviceNode query it without touching real hardware.
		msw::DeviceManagerWasapi *mgr = mgrOwned.release();
		auto *masterMockCtx = new MockContext();
		Context::setMaster( masterMockCtx, mgr );

		::IMMNotificationClient *client = TestAccess::createClient( *mgr );
		REQUIRE( client != nullptr );

		// Initial query establishes baseline without spurious signals
		int devicesChanged = 0;
		int defaultOutChanged = 0;
		DeviceRef lastDefaultOut;
		auto c1 = mgr->getSignalDevicesChanged().connect( [&]() { devicesChanged++; } );
		auto c2 = mgr->getSignalDefaultOutputChanged().connect( [&]( const DeviceRef &d ) {
			defaultOutChanged++;
			lastDefaultOut = d;
		} );

		const auto &snapInitial = mgr->getDevices();
		REQUIRE( snapInitial.size() == 2 );
		DeviceRef out1 = mgr->getDefaultOutput();
		DeviceRef in1 = mgr->getDefaultInput();
		REQUIRE( out1 );
		REQUIRE( in1 );
		CHECK( out1->getKey() == "ep-out-1" );
		CHECK( mgr->isDeviceActive( out1 ) );
		CHECK( devicesChanged == 0 );
		CHECK( defaultOutChanged == 0 );

		// Foreign DeviceRef with matching key must be rejected by accessors and setters
		MockDeviceManager foreignFactory;
		DeviceRef foreignSameKey = foreignFactory.makeSyntheticDevice( "ep-out-1", "Foreign Speakers" );
		CHECK( mgr->getName( foreignSameKey ).empty() );
		CHECK( mgr->getSampleRate( foreignSameKey ) == 0 );
		mgr->setSampleRate( foreignSameKey, 96000 );
		CHECK( mgr->getSampleRate( out1 ) == 44100 );

		// Order-only reorder must NOT trigger DevicesChanged
		{
			lock_guard<mutex> lock( scanMutex );
			std::reverse( currentScan.mScannedDevices.begin(), currentScan.mScannedDevices.end() );
		}
		client->OnDeviceStateChanged( L"ep-out-1", DEVICE_STATE_ACTIVE );
		REQUIRE( TestAccess::waitForPendingDispatch( *mgr ) );
		mgr->pollNotifications();
		CHECK( devicesChanged == 0 );
		CHECK( defaultOutChanged == 0 );

		// Remove output device: emits DevicesChanged + DefaultOutputChanged(nullptr), retains stale metadata, keeps snapInitial immutable
		{
			lock_guard<mutex> lock( scanMutex );
			currentScan.mScannedDevices = {
				TestAccess::makeEndpoint( "ep-in-1", L"ep-in-1", "Test Mic", Usage::INPUT, 1, 48000, 480, 16, 0x4 )
			};
			currentScan.mDefaultOutputKey.clear();
		}
		client->OnDeviceStateChanged( L"ep-out-1", DEVICE_STATE_UNPLUGGED );
		client->OnDefaultDeviceChanged( eRender, eConsole, nullptr );
		REQUIRE( TestAccess::waitForPendingDispatch( *mgr ) );
		mgr->pollNotifications();

		CHECK( devicesChanged == 1 );
		CHECK( defaultOutChanged == 1 );
		CHECK_FALSE( lastDefaultOut );
		CHECK_FALSE( mgr->isDeviceActive( out1 ) );
		CHECK( mgr->getName( out1 ) == "Test Speakers" );
		CHECK( mgr->getSampleRate( out1 ) == 44100 );
		CHECK( mgr->getFramesPerBlock( out1 ) == 441 );
		CHECK( mgr->getNumOutputChannels( out1 ) == 2 );
		// Earlier snapshot reference remains intact and unmutated
		CHECK( snapInitial.size() == 2 );
		CHECK( mgr->getDevices().size() == 1 );

		// Re-plug output device: MUST reuse exact same DeviceRef pointer identity
		{
			lock_guard<mutex> lock( scanMutex );
			currentScan.mScannedDevices = {
				TestAccess::makeEndpoint( "ep-in-1", L"ep-in-1", "Test Mic", Usage::INPUT, 1, 48000, 480, 16, 0x4 ),
				TestAccess::makeEndpoint( "ep-out-1", L"ep-out-1", "Test Speakers", Usage::OUTPUT, 2, 44100, 441, 16, 0x3 )
			};
			currentScan.mDefaultOutputKey = "ep-out-1";
		}
		client->OnDeviceStateChanged( L"ep-out-1", DEVICE_STATE_ACTIVE );
		client->OnDefaultDeviceChanged( eRender, eConsole, L"ep-out-1" );
		REQUIRE( TestAccess::waitForPendingDispatch( *mgr ) );
		mgr->pollNotifications();

		CHECK( devicesChanged == 2 );
		CHECK( defaultOutChanged == 2 );
		CHECK( lastDefaultOut == out1 );
		CHECK( mgr->getDefaultOutput() == out1 );
		CHECK( mgr->isDeviceActive( out1 ) );

		// Per-field user override + bit-depth/channel-mask format change + OLD-vs-NEW consistency
		mgr->setFramesPerBlock( out1, 256 );
		CHECK( mgr->getFramesPerBlock( out1 ) == 256 );

		// Prime public Device caches so scan-before-poll verifies both Device cache AND manager metadata stay OLD until pollNotifications()
		CHECK( out1->getSampleRate() == 44100 );
		CHECK( out1->getFramesPerBlock() == 256 );

		size_t chDuringWill = 0;
		size_t srCacheDuringWill = 0;
		size_t chDuringDid = 0;
		size_t fpbDuringDid = 0;
		auto wConn = out1->getSignalParamsWillChange().connect( [&]() {
			chDuringWill = mgr->getNumOutputChannels( out1 );
			srCacheDuringWill = out1->getSampleRate();
		} );
		auto dConn = out1->getSignalParamsDidChange().connect( [&]() {
			chDuringDid = mgr->getNumOutputChannels( out1 );
			fpbDuringDid = mgr->getFramesPerBlock( out1 );
		} );

		{
			lock_guard<mutex> lock( scanMutex );
			// Change channels (2->6), bits (16->32), mask (0x3->0x3F), keeping sampleRate/fpb unchanged
			currentScan.mScannedDevices[1] = TestAccess::makeEndpoint( "ep-out-1", L"ep-out-1", "Test Speakers", Usage::OUTPUT, 6, 44100, 441, 32, 0x3F, 24 );
		}
		client->OnPropertyValueChanged( L"ep-out-1", PKEY_AudioEngine_DeviceFormat );
		REQUIRE( TestAccess::waitForPendingDispatch( *mgr ) );
		// Calling getDevices() BEFORE pollNotifications() must NOT prematurely mutate existing device formats or break OLD->NEW order.
		CHECK( mgr->getDevices().size() == 2 );
		CHECK( mgr->getNumOutputChannels( out1 ) == 2 );
		CHECK( out1->getSampleRate() == 44100 );
		CHECK( out1->getFramesPerBlock() == 256 );
		mgr->pollNotifications();

		CHECK( chDuringWill == 2 );
		CHECK( srCacheDuringWill == 44100 );
		CHECK( chDuringDid == 6 );
		CHECK( fpbDuringDid == 256 ); // user fpb override preserved because hardware fpb did not change

		// Distinguish 24-in-32 (bits=32, valid=24) vs 24-in-24 (bits=24, valid=24)
		int containerChangeCount = 0;
		dConn.disconnect();
		dConn = out1->getSignalParamsDidChange().connect( [&]() { containerChangeCount++; } );
		{
			lock_guard<mutex> lock( scanMutex );
			currentScan.mScannedDevices[1] = TestAccess::makeEndpoint( "ep-out-1", L"ep-out-1", "Test Speakers", Usage::OUTPUT, 6, 44100, 441, 24, 0x3F, 24 );
		}
		client->OnPropertyValueChanged( L"ep-out-1", PKEY_AudioEngine_DeviceFormat );
		REQUIRE( TestAccess::waitForPendingDispatch( *mgr ) );
		mgr->pollNotifications();
		CHECK( containerChangeCount == 1 );

		wConn.disconnect();
		dConn.disconnect();

		// Throwing paramsWillChange slot connected BEFORE an OutputDeviceNode must still allow OutputDeviceNode
		// (connected at highest priority) to disable/uninitialize before commit and re-initialize/restore on paramsDidChange.
		class MockOutputDeviceNode : public OutputDeviceNode {
		  public:
			explicit MockOutputDeviceNode( const DeviceRef &dev, const Format &format = Format() )
				: OutputDeviceNode( dev, format )
			{
			}
			void enableProcessing() override { mEnabledCount++; }
			void disableProcessing() override { mDisabledCount++; }
			int mEnabledCount = 0;
			int mDisabledCount = 0;
		};

		int didCountAfterThrow = 0;
		// Connect throwing user slot BEFORE constructing OutputDeviceNode
		auto throwWill = out1->getSignalParamsWillChange().connect( []() {
			throw std::runtime_error( "simulated willChange failure" );
		} );
		auto checkDid = out1->getSignalParamsDidChange().connect( [&]() {
			didCountAfterThrow++;
		} );

		auto outDevNode = masterMockCtx->makeNode( new MockOutputDeviceNode( out1 ) );
		masterMockCtx->setOutput( outDevNode );
		masterMockCtx->initializeAllNodes();
		masterMockCtx->enable();
		REQUIRE( masterMockCtx->isEnabled() );
		REQUIRE( outDevNode->isEnabled() );

		// Prime BOTH public Device caches immediately before submitting the 48000 Hz / 480 fpb change
		REQUIRE( out1->getSampleRate() == 44100 );
		REQUIRE( out1->getFramesPerBlock() == 256 );

		{
			lock_guard<mutex> lock( scanMutex );
			currentScan.mScannedDevices[1] = TestAccess::makeEndpoint( "ep-out-1", L"ep-out-1", "Test Speakers", Usage::OUTPUT, 6, 48000, 480, 32, 0x3F );
		}
		client->OnPropertyValueChanged( L"ep-out-1", PKEY_AudioEngine_DeviceFormat );
		REQUIRE( TestAccess::waitForPendingDispatch( *mgr ) );
		// Verify getDevices() between scan and poll preserves BOTH primed public Device caches (44100, 256) until pollNotifications()
		CHECK( mgr->getDevices().size() == 2 );
		CHECK( out1->getSampleRate() == 44100 );
		CHECK( out1->getFramesPerBlock() == 256 );
		mgr->pollNotifications();

		CHECK( didCountAfterThrow == 1 );
		CHECK( out1->getSampleRate() == 48000 );
		CHECK( out1->getFramesPerBlock() == 480 ); // hardware period changed, so user override reset
		CHECK( outDevNode->mDisabledCount >= 1 );
		CHECK( outDevNode->mEnabledCount >= 2 ); // initial enable + restored enable after format change
		CHECK( masterMockCtx->isEnabled() );

		masterMockCtx->disable();
		masterMockCtx->uninitializeAllNodes();
		masterMockCtx->setOutput( masterMockCtx->makeNode( new MockOutputNode() ) );
		outDevNode.reset();
		throwWill.disconnect();
		checkDid.disconnect();

		// Two-scan-before-one-poll: new endpoint exposed via getDevices() at 256 fpb, then updated to 1024 fpb before first poll
		{
			lock_guard<mutex> lock( scanMutex );
			currentScan.mScannedDevices.push_back(
				TestAccess::makeEndpoint( "ep-out-2", L"ep-out-2", "USB DAC", Usage::OUTPUT, 2, 48000, 256, 24, 0x3 ) );
		}
		client->OnDeviceAdded( L"ep-out-2" );
		REQUIRE( TestAccess::waitForPendingDispatch( *mgr ) );
		const uint64_t firstOut2Epoch = TestAccess::pendingDispatchEpoch( *mgr );
		REQUIRE( firstOut2Epoch > 0 );
		DeviceRef out2 = mgr->findDeviceByKey( "ep-out-2" );
		REQUIRE( out2 );
		CHECK( out2->getFramesPerBlock() == 256 );

		size_t out2WillFpb = 0;
		size_t out2DidFpb = 0;
		auto o2w = out2->getSignalParamsWillChange().connect( [&]() { out2WillFpb = out2->getFramesPerBlock(); } );
		auto o2d = out2->getSignalParamsDidChange().connect( [&]() { out2DidFpb = out2->getFramesPerBlock(); } );

		{
			lock_guard<mutex> lock( scanMutex );
			currentScan.mScannedDevices.back() = TestAccess::makeEndpoint( "ep-out-2", L"ep-out-2", "USB DAC", Usage::OUTPUT, 2, 48000, 1024, 24, 0x3 );
		}
		client->OnPropertyValueChanged( L"ep-out-2", PKEY_AudioEngine_DeviceFormat );
		REQUIRE( TestAccess::waitForPendingDispatchEpochGreaterThan( *mgr, firstOut2Epoch ) );
		mgr->pollNotifications();
		CHECK( out2WillFpb == 256 );
		CHECK( out2DidFpb == 1024 );
		o2w.disconnect();
		o2d.disconnect();

		// Slot destroying the manager synchronously during emission via Context::setMaster() must not deadlock or UAF
		bool destroyedInSlot = false;
		auto selfDestructConn = mgr->getSignalDevicesChanged().connect( [&]() {
			destroyedInSlot = true;
			Context::setMaster( nullptr, nullptr );
		} );
		{
			lock_guard<mutex> lock( scanMutex );
			currentScan.mScannedDevices.clear();
			currentScan.mDefaultOutputKey.clear();
			currentScan.mDefaultInputKey.clear();
		}
		client->OnDeviceRemoved( L"ep-out-1" );
		REQUIRE( TestAccess::waitForPendingDispatch( *mgr ) );
		mgr->pollNotifications();
		CHECK( destroyedInSlot );

		client->Release();
	}

	SECTION( "DeviceManagerWasapi failed-scan retry exhaustion and concurrent readers with active notifications" )
	{
		using TestAccess = msw::DeviceManagerWasapiTestAccess;
		using Usage = TestAccess::DeviceInfo::Usage;

		// Failed-scan retry exhaustion: stops retrying cleanly after bounded attempts
		std::atomic<int> failedScanCalls{ 0 };
		auto failingMgr = TestAccess::create( [&]() {
			failedScanCalls.fetch_add( 1 );
			TestAccess::ScanResult res;
			res.mSucceeded = false;
			return res;
		} );
		::IMMNotificationClient *failClient = TestAccess::createClient( *failingMgr );
		REQUIRE( failClient != nullptr );
		failClient->OnDeviceAdded( L"ep-fail" );
		const auto retryDeadline = chrono::steady_clock::now() + chrono::milliseconds( 500 );
		while( failedScanCalls.load() < 3 && chrono::steady_clock::now() < retryDeadline )
			this_thread::sleep_for( chrono::milliseconds( 5 ) );
		this_thread::sleep_for( chrono::milliseconds( 30 ) );
		CHECK( failedScanCalls.load() == 3 ); // initial attempt + 2 bounded retries
		CHECK_FALSE( TestAccess::waitForPendingDispatch( *failingMgr, chrono::milliseconds( 10 ) ) );
		failClient->Release();
		failingMgr.reset();

		// Multi-instance snapshot independence + null/unknown DeviceRef safety
		TestAccess::ScanResult scan1;
		scan1.mSucceeded = true;
		scan1.mScannedDevices = { TestAccess::makeEndpoint( "m1-out", L"m1-out", "Out1", Usage::OUTPUT, 2, 48000, 480 ) };
		scan1.mDefaultOutputKey = "m1-out";

		mutex liveScanMutex;
		TestAccess::ScanResult liveScan;
		liveScan.mSucceeded = true;
		liveScan.mScannedDevices = {
			TestAccess::makeEndpoint( "m2-out-a", L"m2-out-a", "Out2A", Usage::OUTPUT, 2, 48000, 480 ),
			TestAccess::makeEndpoint( "m2-out-b", L"m2-out-b", "Out2B", Usage::OUTPUT, 2, 44100, 441 )
		};
		liveScan.mDefaultOutputKey = "m2-out-a";

		auto mgr1 = TestAccess::create( [scan1]() { return scan1; } );
		auto mgr2 = TestAccess::create( [&]() {
			lock_guard<mutex> lock( liveScanMutex );
			return liveScan;
		} );

		// Two managers queried on the same thread must not clobber each other's getDevices() references
		const auto &devs1 = mgr1->getDevices();
		const auto &devs2 = mgr2->getDevices();
		CHECK( devs1.size() == 1 );
		CHECK( devs2.size() == 2 );
		CHECK( devs1[0]->getKey() == "m1-out" );

		// Null and unknown DeviceRef safety (never throws std::out_of_range)
		MockDeviceManager syntheticFactory;
		DeviceRef unknownDev = syntheticFactory.makeSyntheticDevice( "nonexistent-wasapi-endpoint-key", "Fake Device" );

		CHECK( mgr1->getName( DeviceRef() ).empty() );
		CHECK( mgr1->getNumInputChannels( DeviceRef() ) == 0 );
		CHECK( mgr1->getNumOutputChannels( DeviceRef() ) == 0 );
		CHECK( mgr1->getSampleRate( DeviceRef() ) == 0 );
		CHECK( mgr1->getFramesPerBlock( DeviceRef() ) == 0 );
		CHECK_NOTHROW( mgr1->setSampleRate( DeviceRef(), 48000 ) );
		CHECK_NOTHROW( mgr1->setFramesPerBlock( DeviceRef(), 512 ) );
		CHECK( mgr1->getIMMDevice( DeviceRef() ) == nullptr );
		CHECK_FALSE( mgr1->isDeviceActive( DeviceRef() ) );

		CHECK( mgr1->getName( unknownDev ).empty() );
		CHECK( mgr1->getNumInputChannels( unknownDev ) == 0 );
		CHECK( mgr1->getNumOutputChannels( unknownDev ) == 0 );
		CHECK( mgr1->getSampleRate( unknownDev ) == 0 );
		CHECK( mgr1->getFramesPerBlock( unknownDev ) == 0 );
		CHECK_NOTHROW( mgr1->setSampleRate( unknownDev, 48000 ) );
		CHECK_NOTHROW( mgr1->setFramesPerBlock( unknownDev, 512 ) );
		CHECK( mgr1->getIMMDevice( unknownDev ) == nullptr );
		CHECK_FALSE( mgr1->isDeviceActive( unknownDev ) );
		CHECK( mgr1->findDeviceByKey( "nonexistent-wasapi-endpoint-key" ) == nullptr );
		CHECK( mgr1->findDeviceByName( "Nonexistent Device Name", true, false ) == nullptr );

		// Concurrent queries across threads WHILE live notifications toggle active devices and control thread polls
		::IMMNotificationClient *liveClient = TestAccess::createClient( *mgr2 );
		REQUIRE( liveClient != nullptr );
		std::atomic<bool> stopReaders{ false };
		std::atomic<bool> failed{ false };
		vector<thread> threads;
		struct ReaderGuard {
			std::atomic<bool> &mStop;
			vector<thread> &mThreads;
			::IMMNotificationClient *mClient;
			~ReaderGuard()
			{
				mStop.store( true, std::memory_order_release );
				for( auto &th : mThreads ) {
					if( th.joinable() )
						th.join();
				}
				if( mClient )
					mClient->Release();
			}
		} readerGuard{ stopReaders, threads, liveClient };

		for( int t = 0; t < 4; t++ ) {
			threads.emplace_back( [&]() {
				try {
					while( ! stopReaders.load( std::memory_order_acquire ) ) {
						const auto &devs = mgr2->getDevices();
						for( const auto &d : devs ) {
							(void)mgr2->getName( d );
							(void)mgr2->getSampleRate( d );
							(void)mgr2->getFramesPerBlock( d );
							(void)mgr2->isDeviceActive( d );
						}
						(void)mgr2->getDefaultOutput();
						(void)mgr2->getDefaultInput();
						(void)mgr2->findDeviceByKey( "m2-out-a" );
					}
				}
				catch( ... ) {
					failed.store( true );
				}
			} );
		}

		int concurrentDevicesChanged = 0;
		auto concConn = mgr2->getSignalDevicesChanged().connect( [&]() {
			concurrentDevicesChanged++;
		} );

		for( int iter = 0; iter < 8; iter++ ) {
			{
				lock_guard<mutex> lock( liveScanMutex );
				if( ( iter % 2 ) == 0 ) {
					liveScan.mScannedDevices = { TestAccess::makeEndpoint( "m2-out-a", L"m2-out-a", "Out2A", Usage::OUTPUT, 2, 48000, 480 ) };
				}
				else {
					liveScan.mScannedDevices = {
						TestAccess::makeEndpoint( "m2-out-a", L"m2-out-a", "Out2A", Usage::OUTPUT, 2, 48000, 480 ),
						TestAccess::makeEndpoint( "m2-out-b", L"m2-out-b", "Out2B", Usage::OUTPUT, 2, 44100, 441 )
					};
				}
			}
			liveClient->OnDeviceStateChanged( L"m2-out-b", ( iter % 2 ) == 0 ? DEVICE_STATE_UNPLUGGED : DEVICE_STATE_ACTIVE );
			REQUIRE( TestAccess::waitForPendingDispatch( *mgr2, chrono::milliseconds( 500 ) ) );
			mgr2->pollNotifications();
		}

		concConn.disconnect();
		stopReaders.store( true, std::memory_order_release );
		for( auto &th : threads )
			th.join();

		CHECK_FALSE( failed.load() );
		CHECK( concurrentDevicesChanged == 8 );
	}
#endif
}
