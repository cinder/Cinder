#include "catch.hpp"

#include "cinder/audio/Context.h"
#include "cinder/audio/Node.h"
#include "cinder/audio/OutputNode.h"

#include <atomic>
#include <chrono>
#include <functional>
#include <stdexcept>
#include <thread>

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

  protected:
	void process( Buffer * /*buffer*/ ) override
	{
		mProcessCount.fetch_add( 1 );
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
}
