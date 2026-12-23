#include "DeviceTest.h"

#include "cinder/app/App.h"
#include "cinder/gl/draw.h"
#include "cinder/gl/scoped.h"
#include "cinder/Log.h"
#include "cinder/Timeline.h"
#include "cinder/CinderImGui.h"


#include "cinder/audio/Context.h"
#include "cinder/audio/GenNode.h"
#include "cinder/audio/GainNode.h"
#include "cinder/audio/ChannelRouterNode.h"
#include "cinder/audio/MonitorNode.h"
#include "cinder/audio/SampleRecorderNode.h"
#include "cinder/audio/dsp/Dsp.h"
#include "cinder/audio/Exception.h"

#if defined( CINDER_MSW )
	#include "cinder/audio/msw/ContextWasapi.h"
	#include "cinder/audio/msw/DeviceManagerWasapi.h"
	#include <Windows.h>
#endif

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <stdexcept>

#include "../../../../samples/_audio/common/AudioDrawUtils.h"

const bool SET_FRAMES_PER_BLOCK = false;
const size_t FRAMES_PER_BLOCK = 256;
const double RECORD_SECONDS = 4.0;

using namespace ci;
using namespace std;
namespace im = ImGui;

namespace {

class OneShotThrowNode : public audio::Node {
  public:
	explicit OneShotThrowNode( const Format &format = Format() )
		: Node( format )
	{
	}

	std::atomic<bool> mThrown{ false };

  protected:
	void process( audio::Buffer * /*buffer*/ ) override
	{
		if( ! mThrown.exchange( true ) )
			throw std::runtime_error( "DeviceTest injected render-thread exception" );
	}
};

} // anonymous namespace


DeviceTest::DeviceTest()
{
	mSubTests = {
		"sinewave",
		"noise",
		"input (pulled)",
		"I/O (clean)",
		"I/O (processed)",
		"I/O and sine",
		"send",
		"send stereo"
	};

	// TODO: show this in the GUI
	app::console() << audio::Device::printDevicesToString() << endl;

	auto ctx = audio::master();

	if( auto *devMgr = audio::Context::deviceManager() ) {
		if( devMgr->supportsDeviceChangeNotifications() ) {
			mSysDefaultOutput = devMgr->getDefaultOutput();
			mSysDefaultInput = devMgr->getDefaultInput();
		}
		mDevicesChangedConn = devMgr->getSignalDevicesChanged().connect( -1, [this]() {
			const auto &devs = audio::Device::getDevices();
			mSysDefaultOutput = audio::Device::getDefaultOutput();
			mSysDefaultInput = audio::Device::getDefaultInput();
			connectOutputDeviceParamSignals();
			logDeviceEvent( "DevicesChanged (" + to_string( devs.size() ) + " active)" );
		} );
		mDefaultOutputChangedConn = devMgr->getSignalDefaultOutputChanged().connect( -1, [this]( const audio::DeviceRef &dev ) {
			mSysDefaultOutput = dev;
			connectOutputDeviceParamSignals();
			logDeviceEvent( "DefaultOutputChanged -> " + ( dev ? dev->getName() : string( "(none)" ) ) );
		} );
		mDefaultInputChangedConn = devMgr->getSignalDefaultInputChanged().connect( -1, [this]( const audio::DeviceRef &dev ) {
			mSysDefaultInput = dev;
			logDeviceEvent( "DefaultInputChanged -> " + ( dev ? dev->getName() : string( "(none)" ) ) );
		} );
	}

	mMonitor = ctx->makeNode( new audio::MonitorNode( audio::MonitorNode::Format().windowSize( 480 ) ) );
	mGain = ctx->makeNode( new audio::GainNode() );
	//mGain = ctx->makeNode( new audio::GainNode( audio::Node::Format().channels( 1 ) ) ); // force mix down to mono
	mGain->setValue( 0.4f );

	mGain->connect( mMonitor );

	setDefaultFollowingOutput();
	setDefaultFollowingInput();
	//setInputDevice( audio::Device::getDefaultInput(), 1 );
	//setupRolandOctaCaptureInputMonitoring();

	//setupMultiChannelDevice( "PreSonus FIREPOD (1431)" );
	//setupMultiChannelDeviceWindows( "MOTU Analog (MOTU Audio Wave for 64 bit)" );

	mRecorder = ctx->makeNode( new audio::BufferRecorderNode( RECORD_SECONDS * ctx->getSampleRate() ) );
	mRecorder->setEnabled( false );
	mGain >> mRecorder;

	setupSubTest( mSubTests[mCurrentSubTest] );

	//setupInputPulled();
	//setupIOClean();
}

void DeviceTest::connectOutputDeviceParamSignals()
{
	mParamsWillChangeConn.disconnect();
	mParamsDidChangeConn.disconnect();

	if( ! mOutputDeviceNode || ! mOutputDeviceNode->getDevice() )
		return;

	auto dev = mOutputDeviceNode->getDevice();
	mParamsWillChangeConn = dev->getSignalParamsWillChange().connect( -1,
		[this] {
			if( mOutputDeviceNode && mOutputDeviceNode->getDevice() ) {
				auto d = mOutputDeviceNode->getDevice();
				logDeviceEvent( "ParamsWillChange: " + d->getName() + " (" + to_string( d->getSampleRate() ) + " Hz, " + to_string( d->getFramesPerBlock() ) + " fpb)" );
			}
		} );
	mParamsDidChangeConn = dev->getSignalParamsDidChange().connect( -1,
		[this] {
			CI_LOG_I( "OutputDeviceNode params changed:" );
			if( mOutputDeviceNode && mOutputDeviceNode->getDevice() ) {
				auto d = mOutputDeviceNode->getDevice();
				printDeviceDetails( d );
				logDeviceEvent( "ParamsDidChange:  " + d->getName() + " (" + to_string( d->getSampleRate() ) + " Hz, " + to_string( d->getFramesPerBlock() ) + " fpb)" );
				if( mPendingSampleRate > 0 ) {
					const size_t actualSr = d->getSampleRate();
					const size_t requestedSr = mPendingSampleRate;
					mPendingSampleRate = 0;
					if( actualSr == requestedSr )
						mStatusMessage = "Output sample rate updated to " + to_string( actualSr ) + " Hz.";
					else
						mStatusMessage = "Sample rate " + to_string( requestedSr ) + " Hz unsupported; active rate is " + to_string( actualSr ) + " Hz.";
				}
			}
		} );
}

void DeviceTest::setDefaultFollowingOutput( size_t numChannels )
{
	auto ctx = audio::master();
	ctx->uninitializeAllNodes();

	audio::Node::Format format;
	if( numChannels )
		format.channels( numChannels );

	mOutputDeviceNode = ctx->createOutputDeviceNode( format );
	connectOutputDeviceParamSignals();

	ctx->setOutput( mOutputDeviceNode );
	mMonitor->connect( mOutputDeviceNode );
	ctx->initializeAllNodes();

	if( mOutputDeviceNode && mOutputDeviceNode->getDevice() ) {
		CI_LOG_I( "OutputDeviceNode (following default) device properties: " );
		printDeviceDetails( mOutputDeviceNode->getDevice() );
	}
	else {
		CI_LOG_W( "OutputDeviceNode (following default) started suspended with no output device." );
	}
}

void DeviceTest::setDefaultFollowingInput( size_t numChannels )
{
	audio::ScopedEnableNode enableNodeScope( mInputDeviceNode, false );

	if( mInputDeviceNode )
		mInputDeviceNode->disconnectAllOutputs();

	auto format = audio::Node::Format().autoEnable();
	if( numChannels )
		format.channels( numChannels );

	auto mgr = audio::Context::deviceManager();
	if( ! audio::Device::getDefaultInput() && ( ! mgr || ! mgr->supportsDeviceChangeNotifications() ) ) {
		mInputDeviceNode.reset();
		CI_LOG_W( "No default input Device available on this backend." );
		return;
	}

	try {
		mInputDeviceNode = audio::master()->createInputDeviceNode( format );
	}
	catch( const audio::AudioDeviceExc &exc ) {
		mInputDeviceNode.reset();
		CI_LOG_W( "Could not create default input device node: " << exc.what() );
		return;
	}

	if( mInputDeviceNode && mInputDeviceNode->getDevice() ) {
		CI_LOG_I( "InputDeviceNode (following default) device properties: " );
		printDeviceDetails( mInputDeviceNode->getDevice() );
	}
	else {
		CI_LOG_W( "InputDeviceNode (following default) started suspended with no input device." );
	}
}

void DeviceTest::setOutputDevice( const audio::DeviceRef &device, size_t numChannels )
{
	// Copy to a local shared_ptr in case the caller passed mOutputDeviceNode->getDevice() by const reference.
	audio::DeviceRef dev = device;
	if( ! dev ) {
		CI_LOG_E( "Empty DeviceRef" );
		return;
	}

	if( SET_FRAMES_PER_BLOCK ) {
		dev->updateFormat( audio::Device::Format().framesPerBlock( FRAMES_PER_BLOCK ) );
	}

	auto ctx = audio::master();

	ctx->uninitializeAllNodes();

	audio::Node::Format format;
	if( numChannels )
		format.channels( numChannels );

	mOutputDeviceNode = ctx->createOutputDeviceNode( dev, format );
	connectOutputDeviceParamSignals();

	// TODO: if this call is moved to after the mMonitor->connect(), there is a chance that initialization can
	// take place with samplerate / frames-per-block derived from the default OutputNode (ses default Device)
	// Double check this doesn't effect anyone, if it does then setOutput may need to do more work to update Nodes.
	ctx->setOutput( mOutputDeviceNode );

	mMonitor->connect( mOutputDeviceNode );

	ctx->initializeAllNodes();

	CI_LOG_I( "OutputDeviceNode device properties: " );
	printDeviceDetails( dev );
}

void DeviceTest::setInputDevice( const audio::DeviceRef &device, size_t numChannels  )
{
	audio::DeviceRef dev = device;
	if( ! dev ) {
		CI_LOG_E( "Empty DeviceRef" );
		return;
	}

	audio::ScopedEnableNode enableNodeScope( mInputDeviceNode, false );

	if( SET_FRAMES_PER_BLOCK ) {
		dev->updateFormat( audio::Device::Format().framesPerBlock( FRAMES_PER_BLOCK ) );
	}

	if( mInputDeviceNode )
		mInputDeviceNode->disconnectAllOutputs();

	auto format = audio::Node::Format().autoEnable();
	if( numChannels )
		format.channels( numChannels );

	mInputDeviceNode = audio::master()->createInputDeviceNode( dev, format );

	CI_LOG_I( "InputDeviceNode device properties: " );
	printDeviceDetails( dev );
}

void DeviceTest::setupMultiChannelDevice( const string &deviceName )
{
	auto dev = audio::Device::findDeviceByName( deviceName );
	CI_ASSERT( dev );

//	setOutputDevice( dev );
//	setInputDevice( dev );

	setOutputDevice( dev, dev->getNumOutputChannels() );
	setInputDevice( dev, dev->getNumInputChannels() );
}

void DeviceTest::setupMultiChannelDeviceWindows(  const string &deviceName )
{
	auto outputDev = audio::Device::findOutputByName( deviceName );
	if( outputDev )
		setOutputDevice( outputDev, outputDev->getNumOutputChannels() );
	else
		CI_LOG_E( "could not find output device named: " << deviceName );

	auto inputDev = audio::Device::findInputByName( deviceName );
	if( inputDev )
		setInputDevice( inputDev, inputDev->getNumInputChannels() );
	else
		CI_LOG_E( "could not find input device named: " << deviceName );
}

void DeviceTest::setupRolandOctaCaptureInputMonitoring()
{
	vector<string> deviceNames = {
		"1-2 (OCTA-CAPTURE)",
		"3-4 (OCTA-CAPTURE)",
		"5-6 (OCTA-CAPTURE)"//,
		//"7-8 (OCTA-CAPTURE)",
		//"9-10 (OCTA-CAPTURE)"
	};

	size_t numChannels = deviceNames.size() * 2;
	auto channelRouter = audio::master()->makeNode<audio::ChannelRouterNode>( audio::Node::Format().channels( numChannels ) );

	channelRouter >> mGain;

	for( size_t i = 0; i < deviceNames.size(); i++ ) {
		auto devName = deviceNames[i];
		auto inputDev = audio::Device::findInputByName( devName );
		if( inputDev ) {
			if( SET_FRAMES_PER_BLOCK ) {
				inputDev->updateFormat( audio::Device::Format().framesPerBlock( FRAMES_PER_BLOCK ) );
			}

			auto inputNode = audio::master()->createInputDeviceNode( inputDev );
			inputNode >> channelRouter->route( 0, i * 2 );
			inputNode->enable();
		}
		else
			CI_LOG_E( "could not find input device named: " << devName );
	}
}

void DeviceTest::printDeviceDetails( const audio::DeviceRef &device )
{
	app::console() << "\t name: " << device->getName() << endl;
	app::console() << "\t output channels: " << device->getNumOutputChannels() << endl;
	app::console() << "\t input channels: " << device->getNumInputChannels() << endl;
	app::console() << "\t samplerate: " << device->getSampleRate() << endl;
	app::console() << "\t frames per block: " << device->getFramesPerBlock() << endl;

	bool isSyncIO = mInputDeviceNode && mOutputDeviceNode && ( mInputDeviceNode->getDevice() == mOutputDeviceNode->getDevice() && ( mInputDeviceNode->getNumChannels() == mOutputDeviceNode->getNumChannels() ) );

	app::console() << "\t sync IO: " << boolalpha << isSyncIO << dec << endl;
}

void DeviceTest::setupSine()
{
	mGen = audio::master()->makeNode( new audio::GenSineNode() );
	mGen->setFreq( 440 );

	mGen->connect( mGain );
	mGen->enable();
}

void DeviceTest::setupNoise()
{
	mGen = audio::master()->makeNode( new audio::GenNoiseNode() );

	mGen->connect( mGain );
	mGen->enable();
}

void DeviceTest::setupInputPulled()
{
	if( ! mInputDeviceNode ) {
		CI_LOG_E( "no InputDeviceNode" );
		return;
	}

	mOutputDeviceNode->disconnectAllInputs();

	mInputDeviceNode >> mGain >> mMonitor;
	mInputDeviceNode->enable();
}

void DeviceTest::setupIOClean()
{
	if( ! mInputDeviceNode ) {
		CI_LOG_E( "no InputDeviceNode" );
		return;
	}

	mInputDeviceNode->connect( mGain );
	mInputDeviceNode->enable();
}

void DeviceTest::setupIOProcessed()
{
	if( ! mInputDeviceNode ) {
		CI_LOG_E( "no InputDeviceNode" );
		return;
	}

	auto ctx = audio::master();
	auto mod = ctx->makeNode( new audio::GenSineNode( audio::Node::Format().autoEnable() ) );
	mod->setFreq( 200 );

	auto ringMod = audio::master()->makeNode( new audio::GainNode );
	ringMod->setName( "RingModGain" );
	ringMod->getParam()->setProcessor( mod );

	mGain->disconnectAllInputs();
	mInputDeviceNode >> ringMod >> mGain;

	mInputDeviceNode->enable();
}

void DeviceTest::setupIOAndSine()
{
	mGen = audio::master()->makeNode( new audio::GenSineNode() );
	mGen->setFreq( 440 );

	mGen->connect( mGain );
	mGen->enable();

	if( ! mInputDeviceNode ) {
		CI_LOG_E( "no InputDeviceNode" );
		return;
	}

	mInputDeviceNode->connect( mGain );
	mInputDeviceNode->enable();
}

void DeviceTest::setupSend()
{
	auto ctx = audio::master();
	ctx->disconnectAllNodes();

	auto router = ctx->makeNode( new audio::ChannelRouterNode( audio::Node::Format().channels( mOutputDeviceNode->getNumChannels()	) ) );

	mGen = audio::master()->makeNode( new audio::GenSineNode( 440 ) );

	auto input = mGen;

	CI_LOG_I( "routing input to channel: " << mSendChannel );

	input >> mGain >> router->route( 0, mSendChannel );
	router >> mMonitor >> ctx->getOutput();

	mGen->enable();
}

void DeviceTest::setupSendStereo()
{
	auto ctx = audio::master();
	ctx->disconnectAllNodes();

	auto router = ctx->makeNode( new audio::ChannelRouterNode( audio::Node::Format().channels( mOutputDeviceNode->getNumChannels()	) ) );
	auto upmix = ctx->makeNode( new audio::Node( audio::Node::Format().channels( 2 ) ) );

	CI_LOG_I( "routing input to channel: " << mSendChannel );

	mGen >> upmix >> mGain >> router->route( 0, mSendChannel );
	router >> mMonitor >> ctx->getOutput();

	mGen->enable();
}

void DeviceTest::startRecording()
{
	CI_LOG_I( "begin record..." );

	mRecorder->start();
	app::timeline().add( [this] {
		writeRecordedToFile();
		mRecorder->disable();
	}, app::timeline().getCurrentTime() + RECORD_SECONDS );
}

void DeviceTest::writeRecordedToFile()
{
	const string fileName = "recorder_out.wav";
	CI_LOG_I( "writing to: " << fileName );

	mRecorder->writeToFile( fileName );

	CI_LOG_I( "...complete." );
}

#if 0
void DeviceTest::setupUI()
{
	mInputDeviceNodeUnderrunFade = mInputDeviceNodeOverrunFade = mOutputDeviceNodeClipFade = 0;
	mViewYOffset = 0;

	mPlayButton = Button( true, "stopped", "playing" );
	mWidgets.push_back( &mPlayButton );

	mRecordButton = Button( false, "record" );
	mWidgets.push_back( &mRecordButton );

	mTestSelector.mSegments.push_back( "sinewave" );
	mTestSelector.mSegments.push_back( "noise" );
	mTestSelector.mSegments.push_back( "input (pulled)" );
	mTestSelector.mSegments.push_back( "I/O (clean)" );
	mTestSelector.mSegments.push_back( "I/O (processed)" );
	mTestSelector.mSegments.push_back( "I/O and sine" );
	mTestSelector.mSegments.push_back( "send" );
	mTestSelector.mSegments.push_back( "send stereo" );
	mTestSelector.mCurrentSectionIndex = 0;
	mWidgets.push_back( &mTestSelector );

#if defined( CINDER_COCOA_TOUCH )
	mPlayButton.mBounds = Rectf( 0, 0, 120, 60 );
	mRecordButton.mBounds = Rectf( 130, 0, 190, 34 );
	mTestSelector.mBounds = Rectf( getWindowWidth() - 190, 0, getWindowWidth(), 180 );
#else
	mPlayButton.mBounds = Rectf( 0, 0, 200, 60 );
	mRecordButton.mBounds = Rectf( 210, 0, 310, 40 );
#endif
	mTestSelector.mBounds = Rectf( (float)getWindowWidth() - 210, 0, (float)getWindowWidth(), 180 );

	mGainSlider.mBounds = Rectf( mTestSelector.mBounds.x1, mTestSelector.mBounds.y2 + 10, mTestSelector.mBounds.x2, mTestSelector.mBounds.y2 + 50 );
	mGainSlider.mTitle = "GainNode";
	mGainSlider.set( mGain->getValue() );
	mWidgets.push_back( &mGainSlider );

	mOutputSelector.mTitle = "Output Devices";
	mOutputSelector.mBounds = Rectf( mTestSelector.mBounds.x1, getWindowCenter().y + 40, (float)getWindowWidth(), (float)getWindowHeight() );
	if( mOutputDeviceNode ) {
		for( const auto &dev : audio::Device::getOutputDevices() ) {
			if( dev == mOutputDeviceNode->getDevice() )
				mOutputSelector.mCurrentSectionIndex = mOutputSelector.mSegments.size();
			mOutputSelector.mSegments.push_back( dev->getName() );
		}
	}
	mWidgets.push_back( &mOutputSelector );

	mInputSelector.mTitle = "Input Devices";
	mInputSelector.mBounds = mOutputSelector.mBounds - vec2( mOutputSelector.mBounds.getWidth() + 10, 0 );
	if( mInputDeviceNode ) {
		for( const auto &dev : audio::Device::getInputDevices() ) {
			if( dev == mInputDeviceNode->getDevice() )
				mInputSelector.mCurrentSectionIndex = mInputSelector.mSegments.size();
			mInputSelector.mSegments.push_back( dev->getName() );
		}
	}
	mWidgets.push_back( &mInputSelector );

	Rectf textInputBounds( 0, getWindowCenter().y + 40, 200, getWindowCenter().y + 70  );
	mSamplerateInput.mBounds = textInputBounds;
	mSamplerateInput.mTitle = "samplerate";
	mSamplerateInput.setValue( audio::master()->getSampleRate() );
	mWidgets.push_back( &mSamplerateInput );

	textInputBounds += vec2( 0, textInputBounds.getHeight() + 24 );
	mFramesPerBlockInput.mBounds = textInputBounds;
	mFramesPerBlockInput.mTitle = "frames per block";
	mFramesPerBlockInput.setValue( audio::master()->getFramesPerBlock() );
	mWidgets.push_back( &mFramesPerBlockInput );

	textInputBounds += vec2( 0, textInputBounds.getHeight() + 24 );
	mNumInChannelsInput.mBounds = textInputBounds;
	mNumInChannelsInput.mTitle = "num inputs";
	if( mInputDeviceNode )
		mNumInChannelsInput.setValue( mInputDeviceNode->getNumChannels() );
	mWidgets.push_back( &mNumInChannelsInput );

	textInputBounds += vec2( 0, textInputBounds.getHeight() + 24 );
	mNumOutChannelsInput.mBounds = textInputBounds;
	mNumOutChannelsInput.mTitle = "num outputs";
	if( mOutputDeviceNode )
		mNumOutChannelsInput.setValue( mOutputDeviceNode->getNumChannels() );
	mWidgets.push_back( &mNumOutChannelsInput );

	textInputBounds += vec2( 0, textInputBounds.getHeight() + 24 );
	mSendChannelInput.mBounds = textInputBounds;
	mSendChannelInput.mTitle = "send channel";
	mSendChannelInput.setValue( 2 );
	mWidgets.push_back( &mSendChannelInput );

	vec2 xrunSize( 80, 26 );
	mUnderrunRect = Rectf( 0, mPlayButton.mBounds.y2 + 10, xrunSize.x, mPlayButton.mBounds.y2 + xrunSize.y + 10 );
	mOverrunRect = mUnderrunRect + vec2( xrunSize.x + 10, 0 );
	mClipRect = mOverrunRect + vec2( xrunSize.x + 10, 0 );

	getWindow()->getSignalMouseDown().connect( [this] ( MouseEvent &event ) { processTap( event.getPos() ); } );
	getWindow()->getSignalMouseDrag().connect( [this] ( MouseEvent &event ) { processDrag( event.getPos() ); } );
	getWindow()->getSignalTouchesBegan().connect( [this] ( TouchEvent &event ) { processTap( event.getTouches().front().getPos() ); } );
	getWindow()->getSignalTouchesMoved().connect( [this] ( TouchEvent &event ) {
		for( const TouchEvent::Touch &touch : getActiveTouches() )
			processDrag( touch.getPos() );
	} );

#if defined( CINDER_COCOA_TOUCH )
	getSignalKeyboardWillShow().connect( [this] { timeline().apply( &mViewYOffset, -100.0f, 0.3f, EaseInOutCubic() );	} );
	getSignalKeyboardWillHide().connect( [this] { timeline().apply( &mViewYOffset, 0.0f, 0.3f, EaseInOutCubic() ); } );
#endif

	gl::enableAlphaBlending();
}

void DeviceTest::processDrag( ivec2 pos )
{
	if( mGainSlider.hitTest( pos ) )
		mGain->getParam()->applyRamp( mGainSlider.mValueScaled, 0.025f );
}

void DeviceTest::processTap( ivec2 pos )
{
//	TextInput *selectedInput = false;
	if( mPlayButton.hitTest( pos ) )
		audio::master()->setEnabled( ! audio::master()->isEnabled() );
	else if( mRecordButton.hitTest( pos ) )
		startRecording();
	else if( mSamplerateInput.hitTest( pos ) ) {
	}
	else if( mFramesPerBlockInput.hitTest( pos ) ) {
	}
	else if( mNumInChannelsInput.hitTest( pos ) ) {
	}
	else if( mNumOutChannelsInput.hitTest( pos ) ) {
	}
	else if( mSendChannelInput.hitTest( pos ) ) {
	}

#if defined( CINDER_COCOA_TOUCH )
	TextInput *currentSelected = TextInput::getCurrentSelected();
	if( currentSelected )
		showKeyboard( KeyboardOptions().type( KeyboardType::NUMERICAL ).initialString( currentSelected->mInputString ) );
#endif

	size_t currentTestIndex = mTestSelector.mCurrentSectionIndex;
	if( mTestSelector.hitTest( pos ) && currentTestIndex != mTestSelector.mCurrentSectionIndex ) {
		string currentTest = mTestSelector.currentSection();
		CI_LOG_I( "selected: " << currentTest );

		setupTest( currentTest );
		return;
	}

	size_t currentOutputIndex = mOutputSelector.mCurrentSectionIndex;
	if( mOutputSelector.hitTest( pos ) && currentOutputIndex != mOutputSelector.mCurrentSectionIndex ) {
		auto dev = audio::Device::findOutputByName( mOutputSelector.mSegments[mOutputSelector.mCurrentSectionIndex] );
		CI_LOG_I( "selected output device named: " << dev->getName() << ", key: " << dev->getKey() );

		setOutputDevice( dev );
		// Don't need to reset test as the Device will be updated on the Context's OutputDeviceNode and the change will propagate through the graph
		return;
	}

	size_t currentInputIndex = mInputSelector.mCurrentSectionIndex;
	if( mInputSelector.hitTest( pos ) && currentInputIndex != mInputSelector.mCurrentSectionIndex ) {
		auto dev = audio::Device::findInputByName( mInputSelector.mSegments[mInputSelector.mCurrentSectionIndex] );
		CI_LOG_I( "selected input named: " << dev->getName() << ", key: " << dev->getKey() );

		setInputDevice( dev );
		setupTest( mTestSelector.currentSection() ); // need to reset the test so that we construct the InputDeviceNode with the proper Device
		return;
	}
}

#endif

void DeviceTest::setupSubTest( const string &test )
{
	CI_LOG_I( "test: " << test );

	audio::ScopedEnableContext disableContext( audio::master(), false );
	mGain->disconnectAllInputs();

	if( test == "sinewave" )
		setupSine();
	else if( test == "noise" )
		setupNoise();
	else if( test == "input (pulled)" )
		setupInputPulled();
	else if( test == "I/O (clean)" )
		setupIOClean();
	else if( test == "I/O (processed)" )
		setupIOProcessed();
	else if( test == "I/O and sine" )
		setupIOAndSine();
	else if( test == "send" )
		setupSend();
	else if( test == "send stereo" )
		setupSendStereo();
	else
		CI_ASSERT_NOT_REACHABLE();
}

#if 0
void DeviceTest::keyDown( KeyEvent event )
{
	TextInput *currentSelected = TextInput::getCurrentSelected();
	if( ! currentSelected )
		return;

	if( event.getCode() == KeyEvent::KEY_RETURN ) {
#if defined( CINDER_COCOA_TOUCH )
		hideKeyboard();
#endif

		try {
			if( currentSelected == &mSamplerateInput ) {
				int sr = currentSelected->getValue();
				CI_LOG_I( "updating samplerate from: " << mOutputDeviceNode->getSampleRate() << " to: " << sr );
				mOutputDeviceNode->getDevice()->updateFormat( audio::Device::Format().sampleRate( sr ) );
			}
			else if( currentSelected == &mFramesPerBlockInput ) {
				int frames = currentSelected->getValue();
				CI_LOG_I( "updating frames per block from: " << mOutputDeviceNode->getFramesPerBlock() << " to: " << frames );
				mOutputDeviceNode->getDevice()->updateFormat( audio::Device::Format().framesPerBlock( frames ) );
			}
			else if( currentSelected == &mNumInChannelsInput ) {
				int numChannels = currentSelected->getValue();
				CI_LOG_I( "updating nnm input channels from: " << mInputDeviceNode->getNumChannels() << " to: " << numChannels );
				setInputDevice( mInputDeviceNode->getDevice(), numChannels );
			}
			else if( currentSelected == &mNumOutChannelsInput ) {
				int numChannels = currentSelected->getValue();
				CI_LOG_I( "updating nnm output channels from: " << mOutputDeviceNode->getNumChannels() << " to: " << numChannels );
				setOutputDevice( mOutputDeviceNode->getDevice(), numChannels );
			}
			else if( currentSelected == &mSendChannelInput ) {
				if( mTestSelector.currentSection() == "send" || mTestSelector.currentSection() == "send stereo" )
					setupTest( mTestSelector.currentSection() );
			}
			else
				CI_LOG_E( "unhandled return for string: " << currentSelected->mInputString );
		}
		catch( audio::AudioDeviceExc &exc ) {
			CI_LOG_E( "AudioDeviceExc caught, what: " << exc.what() );
			auto ctx = audio::master();
			mSamplerateInput.setValue( ctx->getSampleRate() );
			mFramesPerBlockInput.setValue( ctx->getFramesPerBlock() );
			return;
		}
	}
	else {
		if( event.getCode() == KeyEvent::KEY_BACKSPACE )
			currentSelected->processBackspace();
		else {
			currentSelected->processChar( event.getChar() );
		}
	}
}

#endif

void DeviceTest::update()
{
	const float xrunFadeTime = 1.3f;

	if( mInputDeviceNode ) {
		if( mInputDeviceNode->getLastUnderrun() ) {
			mUnderrunCount++;
			app::timeline().apply( &mInputDeviceNodeUnderrunFade, 1.0f, 0.0f, xrunFadeTime );
		}
		if( mInputDeviceNode->getLastOverrun() ) {
			mOverrunCount++;
			app::timeline().apply( &mInputDeviceNodeOverrunFade, 1.0f, 0.0f, xrunFadeTime );
		}
	}

	if( mOutputDeviceNode ) {
		if( mOutputDeviceNode->getLastClip() )
			app::timeline().apply( &mOutputDeviceNodeClipFade, 1.0f, 0.0f, xrunFadeTime );
	}

	if( mThrowingNode ) {
		auto throwNode = static_pointer_cast<OneShotThrowNode>( mThrowingNode );
		if( throwNode->mThrown.load() ) {
			mThrowingNode->disconnectAll();
			mThrowingNode.reset();
			auto ctx = audio::master();
			mStatusMessage = string( "Injected exception caught; Context enabled = " ) + ( ctx->isEnabled() ? "true (UNEXPECTED)" : "false (OK - click enabled to recover)" );
			CI_LOG_I( mStatusMessage );
		}
	}

	if( mLoopbackCheckActive && app::getElapsedSeconds() >= mLoopbackCheckEndTime ) {
		finishLoopbackCheck();
	}
}

void DeviceTest::draw()
{
	gl::ScopedMatrices scopedMat;

	gl::pushMatrices();
	gl::translate( 0, mViewYOffset );

	if( mMonitor && mMonitor->isEnabled() ) {

		Rectf scopeRect( 10, 10, (float)app::getWindowWidth() - 10, (float)app::getWindowHeight() - 10 );
		drawAudioBuffer( mMonitor->getBuffer(), scopeRect, true );

		float volume = mMonitor->getVolume();
		const float padding = 20;
		Rectf volumeRect( padding, padding, padding * 2, padding + volume * 200 );
		gl::drawSolidRect( volumeRect );
	}

	if( mInputDeviceNodeUnderrunFade > 0.0001f ) {
		gl::color( ColorA( 0.8f, 0.2f, 0, mInputDeviceNodeUnderrunFade ) );
		gl::drawSolidRect( mUnderrunRect );
		gl::drawStringCentered( "in underrun", mUnderrunRect.getCenter(), Color::black() );
	}
	if( mInputDeviceNodeOverrunFade > 0.0001f ) {
		gl::color( ColorA( 0.8f, 0.2f, 0, mInputDeviceNodeOverrunFade ) );
		gl::drawSolidRect( mOverrunRect );
		gl::drawStringCentered( "in overrun", mOverrunRect.getCenter(), Color::black() );
	}
	if( mOutputDeviceNodeClipFade > 0.0001f ) {
		gl::color( ColorA( 0.8f, 0.2f, 0, mOutputDeviceNodeClipFade ) );
		gl::drawSolidRect( mClipRect );
		gl::drawStringCentered( "out clip", mClipRect.getCenter(), Color::black() );
	}

	gl::popMatrices();
}


// -----------------------------------------------------------------------
// Diagnostics
// -----------------------------------------------------------------------

void DeviceTest::runRapidToggleStress()
{
	auto ctx = audio::master();
	const bool wasEnabled = ctx->isEnabled();
	const bool inputWasEnabled = ( mInputDeviceNode && mInputDeviceNode->isEnabled() );

	Timer timer( true );
	const int iterations = 50;
	for( int i = 0; i < iterations; i++ ) {
		ctx->disable();
		if( mInputDeviceNode )
			mInputDeviceNode->disable();
		ctx->enable();
		if( mInputDeviceNode && inputWasEnabled )
			mInputDeviceNode->enable();
	}

	ctx->setEnabled( wasEnabled );
	if( mInputDeviceNode )
		mInputDeviceNode->setEnabled( inputWasEnabled );
	timer.stop();

	stringstream ss;
	ss << "Rapid toggle (" << iterations << "x) done in " << int( timer.getSeconds() * 1000.0 )
	   << " ms. ctx enabled=" << boolalpha << ctx->isEnabled();
	mStatusMessage = ss.str();
	CI_LOG_I( mStatusMessage );
}

void DeviceTest::runInitDestroySoak()
{
	if( ! mOutputDeviceNode || ! mOutputDeviceNode->getDevice() ) {
		mStatusMessage = "Soak skipped: no active output device.";
		return;
	}

	auto ctx = audio::master();
	const bool wasEnabled = ctx->isEnabled();
	ctx->disable();
	auto dev = mOutputDeviceNode->getDevice();

	// Release our own active output client first so exclusive-mode soak doesn't collide with itself.
	const bool wasInitialized = mOutputDeviceNode->isInitialized();
	if( wasInitialized )
		ctx->uninitializeNode( mOutputDeviceNode );

#if defined( CINDER_MSW )
	DWORD handlesBefore = 0;
	::GetProcessHandleCount( ::GetCurrentProcess(), &handlesBefore );
#endif

	Timer timer( true );
	const int iterations = 100;
	int failures = 0;
	for( int i = 0; i < iterations; i++ ) {
		try {
			auto node = ctx->createOutputDeviceNode( dev );
			ctx->initializeNode( node );
			ctx->uninitializeNode( node );
		}
		catch( const std::exception &exc ) {
			failures++;
			CI_LOG_E( "Soak iter " << i << " failed: " << exc.what() );
			break;
		}
	}
	timer.stop();

#if defined( CINDER_MSW )
	// Sample handles immediately after the soak loop, before restoring the active output client.
	DWORD handlesAfter = 0;
	::GetProcessHandleCount( ::GetCurrentProcess(), &handlesAfter );
#endif

	string restoreErr;
	try {
		if( wasInitialized )
			ctx->initializeNode( mOutputDeviceNode );
		if( wasEnabled ) {
			ctx->setEnabled( true );
			if( ! ctx->isEnabled() )
				restoreErr = "Context failed to restart";
		}
	}
	catch( const std::exception &exc ) {
		restoreErr = exc.what();
		CI_LOG_E( "Failed to restore active output after soak: " << restoreErr );
	}

	stringstream ss;
	ss << "Init/destroy soak (" << iterations << "x) in " << int( timer.getSeconds() * 1000.0 )
	   << " ms, failures=" << failures;
#if defined( CINDER_MSW )
	ss << ", handles " << handlesBefore << " -> " << handlesAfter
	   << " (delta " << ( (int64_t)handlesAfter - (int64_t)handlesBefore ) << ")";
#endif
	if( ! restoreErr.empty() )
		ss << " [restore failed: " << restoreErr << "]";
	mStatusMessage = ss.str();
	CI_LOG_I( mStatusMessage );
}

void DeviceTest::triggerRenderException()
{
	auto ctx = audio::master();
	if( ! ctx->isEnabled() )
		ctx->enable();

	mThrowingNode = ctx->makeNode( new OneShotThrowNode( audio::Node::Format().autoEnable( true ) ) );
	mThrowingNode >> mGain;
	mStatusMessage = "Injected one-shot throwing node into graph...";
	CI_LOG_I( mStatusMessage );
}

void DeviceTest::startLoopbackCheck()
{
	if( mLoopbackCheckActive )
		return;

	if( ! mOutputDeviceNode || ! mOutputDeviceNode->getDevice() || ! mInputDeviceNode || ! mInputDeviceNode->getDevice() ) {
		mStatusMessage = "Loopback check requires both an active output and a loopback input (e.g. What U Hear).";
		return;
	}

	auto ctx = audio::master();
	ctx->disable();
	setupSubTest( "sinewave" );
	mGain->setValue( 0.4f );
	if( ! mMonitor->isConnectedToOutput( mOutputDeviceNode ) )
		mMonitor->connect( mOutputDeviceNode );

	mLoopbackSpectral = ctx->makeNode( new audio::MonitorSpectralNode( audio::MonitorSpectralNode::Format().fftSize( 4096 ).windowSize( 2048 ) ) );
	mLoopbackSpectral->setSmoothingFactor( 0.0f );
	mInputDeviceNode >> mLoopbackSpectral;
	mInputDeviceNode->enable();
	ctx->enable();

	mLoopbackCheckActive = true;
	mLoopbackCheckEndTime = app::getElapsedSeconds() + 0.5;
	mStatusMessage = "Running 440 Hz loopback check on '" + mInputDeviceNode->getDevice()->getName() + "'...";
	CI_LOG_I( mStatusMessage );
}

void DeviceTest::finishLoopbackCheck()
{
	mLoopbackCheckActive = false;
	if( ! mLoopbackSpectral )
		return;

	auto ctx = audio::master();
	// Copy spectrum by value BEFORE disconnecting and releasing mLoopbackSpectral.
	const vector<float> mag = mLoopbackSpectral->getMagSpectrum();
	const double sampleRate = (double)ctx->getSampleRate();
	const size_t fftSize = mLoopbackSpectral->getFftSize();

	{
		audio::ScopedEnableContext scopedDisable( ctx, false );
		mLoopbackSpectral->disconnectAll();
		mLoopbackSpectral.reset();
	}

	if( mag.empty() || fftSize == 0 || sampleRate <= 0.0 ) {
		mStatusMessage = "Loopback check FAIL: empty spectrum.";
		CI_LOG_W( mStatusMessage );
		return;
	}

	size_t peakBin = 0;
	float peakMag = 0.0f;
	for( size_t i = 1; i < mag.size(); i++ ) {
		if( mag[i] > peakMag ) {
			peakMag = mag[i];
			peakBin = i;
		}
	}

	vector<float> sortedMag( mag.begin() + 1, mag.end() );
	std::nth_element( sortedMag.begin(), sortedMag.begin() + sortedMag.size() / 2, sortedMag.end() );
	float medianMag = std::max( sortedMag[sortedMag.size() / 2], 1e-9f );

	double peakFreq = (double)peakBin * sampleRate / (double)fftSize;
	double snrDb = 20.0 * std::log10( std::max( peakMag, 1e-9f ) / medianMag );
	bool freqOk = std::abs( peakFreq - 440.0 ) <= ( sampleRate / (double)fftSize ) * 2.0;
	bool snrOk = ( peakMag > 1e-4f ) && ( snrDb >= 25.0 );

	stringstream ss;
	ss << "Loopback 440Hz " << ( ( freqOk && snrOk ) ? "PASS" : "FAIL" )
	   << ": peak=" << int( peakFreq + 0.5 ) << " Hz, SNR=" << int( snrDb + 0.5 ) << " dB";
	mStatusMessage = ss.str();
	CI_LOG_I( mStatusMessage );
}

void DeviceTest::logDeviceEvent( const string &event )
{
	stringstream ss;
	ss << "[" << fixed << setprecision( 1 ) << app::getElapsedSeconds() << "s] " << event;
	mEventLog.push_back( ss.str() );
	while( mEventLog.size() > 16 )
		mEventLog.pop_front();
	CI_LOG_I( "[DeviceEvent] " << event );
}

// -----------------------------------------------------------------------
// UI
// -----------------------------------------------------------------------

void DeviceTest::updateUI()
{
	auto ctx = audio::master();
	auto *devMgr = audio::Context::deviceManager();
	const bool supportsDeviceNotifications = ( devMgr && devMgr->supportsDeviceChangeNotifications() );

	if( mOutputDeviceNode ) {
		const char *followTag = mOutputDeviceNode->isFollowingDefaultDevice() ? "following default" : "pinned";
		const char *stateTag = mOutputDeviceNode->isEnabled() ? "enabled"
			: ( mOutputDeviceNode->isPendingResume() ? "suspended - will resume" : "disabled" );
		if( auto dev = mOutputDeviceNode->getDevice() ) {
			const char *activeTag = "";
			if( supportsDeviceNotifications )
				activeTag = devMgr->isDeviceActive( dev ) ? ", active" : ", DISCONNECTED";
			im::Text( "Output: %s (%zuch, %zu Hz, %zu fpb, %s, %s%s)",
				dev->getName().c_str(), mOutputDeviceNode->getNumChannels(),
				dev->getSampleRate(), dev->getFramesPerBlock(),
				stateTag, followTag, activeTag );
		}
		else {
			im::Text( "Output: (No Device, %s, %s)", followTag, mOutputDeviceNode->isPendingResume() ? "suspended - will resume" : "suspended" );
		}
	}
	else {
		im::Text( "Output: (none)" );
	}

	if( mInputDeviceNode ) {
		const char *followTag = mInputDeviceNode->isFollowingDefaultDevice() ? "following default" : "pinned";
		const char *stateTag = mInputDeviceNode->isEnabled() ? "enabled"
			: ( mInputDeviceNode->isPendingResume() ? "suspended - will resume" : "disabled" );
		if( auto dev = mInputDeviceNode->getDevice() ) {
			const char *activeTag = "";
			if( supportsDeviceNotifications )
				activeTag = devMgr->isDeviceActive( dev ) ? ", active" : ", DISCONNECTED";
			im::Text( "Input:  %s (%zuch, %zu Hz, %s, %s%s, xruns: %llu/%llu)",
				dev->getName().c_str(), mInputDeviceNode->getNumChannels(),
				dev->getSampleRate(),
				stateTag, followTag, activeTag,
				(unsigned long long)mUnderrunCount, (unsigned long long)mOverrunCount );
		}
		else {
			im::Text( "Input:  (No Device, %s, %s)", followTag, mInputDeviceNode->isPendingResume() ? "suspended - will resume" : "suspended" );
		}
	}
	else {
		im::Text( "Input:  (none)" );
	}

	if( supportsDeviceNotifications ) {
		im::Text( "Sys Default Out: %s", mSysDefaultOutput ? mSysDefaultOutput->getName().c_str() : "(none)" );
		im::Text( "Sys Default In:  %s", mSysDefaultInput ? mSysDefaultInput->getName().c_str() : "(none)" );
	}

	if( ! mStatusMessage.empty() ) {
		im::TextWrapped( "Status: %s", mStatusMessage.c_str() );
	}

	im::Separator();

	float gain = mGain->getValue();
	if( im::SliderFloat( "gain", &gain, 0, 1 ) ) {
		mGain->setValue( gain );
	}

	if( mOutputDeviceNode ) {
		bool followOut = mOutputDeviceNode->isFollowingDefaultDevice();
		if( im::Checkbox( "Follow default output", &followOut ) ) {
			mOutputDeviceNode->setFollowsDefaultDevice( followOut );
			connectOutputDeviceParamSignals();
		}
	}
	if( mInputDeviceNode ) {
		bool followIn = mInputDeviceNode->isFollowingDefaultDevice();
		im::SameLine();
		if( im::Checkbox( "Follow default input", &followIn ) ) {
			mInputDeviceNode->setFollowsDefaultDevice( followIn );
		}
	}

#if defined( CINDER_MSW )
	if( auto *ctxWasapi = dynamic_cast<audio::msw::ContextWasapi *>( ctx ) ) {
		bool exclusive = ctxWasapi->isExclusiveModeEnabled();
		if( im::Checkbox( "WASAPI exclusive mode", &exclusive ) ) {
			const bool wasEnabled = ctx->isEnabled() || ( mOutputDeviceNode && mOutputDeviceNode->isPendingResume() );
			const bool wasFollowingOut = mOutputDeviceNode ? mOutputDeviceNode->isFollowingDefaultDevice() : true;
			const bool wasFollowingIn = mInputDeviceNode ? mInputDeviceNode->isFollowingDefaultDevice() : true;
			auto outDev = mOutputDeviceNode ? mOutputDeviceNode->getDevice() : audio::Device::getDefaultOutput();
			auto inDev = mInputDeviceNode ? mInputDeviceNode->getDevice() : audio::Device::getDefaultInput();
			ctx->disable();
			ctxWasapi->setExclusiveModeEnabled( exclusive );
			auto rebuildNodes = [&]() {
				if( wasFollowingOut )
					setDefaultFollowingOutput();
				else if( outDev )
					setOutputDevice( outDev );
				if( wasFollowingIn )
					setDefaultFollowingInput();
				else if( inDev )
					setInputDevice( inDev );
				setupSubTest( mSubTests[mCurrentSubTest] );
			};
			try {
				rebuildNodes();
				ctx->setEnabled( wasEnabled );
				if( wasEnabled && ! ctx->isEnabled() && ! ( mOutputDeviceNode && mOutputDeviceNode->isPendingResume() ) )
					throw std::runtime_error( "Context failed to start after switching mode" );
				mStatusMessage = string( "WASAPI exclusive mode: " ) + ( exclusive ? "ON" : "OFF" );
			}
			catch( const std::exception &exc ) {
				const string toggleErr = exc.what();
				CI_LOG_E( "Exclusive mode toggle failed: " << toggleErr );
				ctxWasapi->setExclusiveModeEnabled( ! exclusive );
				try {
					rebuildNodes();
					ctx->setEnabled( wasEnabled );
					if( wasEnabled && ! ctx->isEnabled() && ! ( mOutputDeviceNode && mOutputDeviceNode->isPendingResume() ) )
						throw std::runtime_error( "Context failed to restart" );
					mStatusMessage = string( "Exclusive mode toggle failed (reverted): " ) + toggleErr;
				}
				catch( const std::exception &revertExc ) {
					CI_LOG_E( "Failed to restore previous mode: " << revertExc.what() );
					mStatusMessage = string( "Exclusive mode toggle failed (revert failed: " ) + revertExc.what() + "): " + toggleErr;
				}
			}
		}
	}
#endif

	if( im::Button( "record" ) ) {
		startRecording();
	}
	im::SameLine();
	if( im::Button( "print devices" ) ) {
		app::console() << audio::Device::printDevicesToString() << endl;
	}

	if( mOutputDeviceNode ) {
		if( auto outDev = mOutputDeviceNode->getDevice() ) {
			im::Text( "Sample Rate:" );
			const size_t rates[] = { 44100, 48000, 96000, 12345 };
			for( size_t targetSr : rates ) {
				im::SameLine();
				string btnLabel = to_string( targetSr ) + " Hz";
				if( im::SmallButton( btnLabel.c_str() ) ) {
					const size_t prevSr = outDev->getSampleRate();
					const bool wasEnabled = ctx->isEnabled();
					const bool isAsync = ( devMgr && devMgr->isFormatUpdatedAsync() );
					if( isAsync && targetSr == prevSr ) {
						mPendingSampleRate = 0;
						mStatusMessage = "Output sample rate is already " + to_string( targetSr ) + " Hz.";
						continue;
					}
					try {
						if( isAsync ) {
							mPendingSampleRate = targetSr;
							mStatusMessage = "Requested sample rate " + to_string( targetSr ) + " Hz (awaiting async update)...";
						}
						outDev->updateFormat( audio::Device::Format().sampleRate( targetSr ) );
						if( ! isAsync ) {
							if( wasEnabled && ! ctx->isEnabled() ) {
								outDev->updateFormat( audio::Device::Format().sampleRate( prevSr ) );
								mStatusMessage = "Sample rate " + to_string( targetSr ) + " Hz unsupported; reverted to " + to_string( prevSr ) + " Hz.";
							}
							else {
								mStatusMessage = "Output sample rate updated to " + to_string( outDev->getSampleRate() ) + " Hz (ctx: " + to_string( ctx->getSampleRate() ) + " Hz).";
							}
						}
					}
					catch( const std::exception &exc ) {
						mPendingSampleRate = 0;
						CI_LOG_E( "Sample rate change failed: " << exc.what() );
						if( ! isAsync ) {
							try {
								outDev->updateFormat( audio::Device::Format().sampleRate( prevSr ) );
							}
							catch( ... ) {
							}
						}
						mStatusMessage = string( "Sample rate change failed: " ) + exc.what();
					}
				}
			}
		}
	}

	im::Separator();
	im::Text( "Diagnostics:" );
	if( im::Button( "Rapid Toggle (50x)" ) ) {
		runRapidToggleStress();
	}
	im::SameLine();
	if( im::Button( "Init/Destroy Soak (100x)" ) ) {
		runInitDestroySoak();
	}
#if defined( CINDER_MSW )
	if( im::Button( "Trigger Render Exception" ) ) {
		triggerRenderException();
	}
	im::SameLine();
#endif
	if( im::Button( "Loopback 440Hz Check" ) ) {
		startLoopbackCheck();
	}

	im::Separator();
	const int maxVisibleDevices = 8;

	const auto &inputDevices = audio::Device::getInputDevices();
	int currentInputIndex = -1;
	vector<string> inputNames;
	for( int i = 0; i < (int)inputDevices.size(); i++ ) {
		string label = inputDevices[i]->getName();
		if( mSysDefaultInput && mSysDefaultInput->getKey() == inputDevices[i]->getKey() )
			label += " [default]";
		inputNames.push_back( label );
		if( mInputDeviceNode && mInputDeviceNode->getDevice() && mInputDeviceNode->getDevice()->getKey() == inputDevices[i]->getKey() ) {
			currentInputIndex = i;
		}
	}
	if( ! inputNames.empty() && im::ListBox( "input devices", &currentInputIndex, inputNames, std::min<int>( maxVisibleDevices, (int)inputNames.size() ) ) ) {
		if( currentInputIndex >= 0 && currentInputIndex < (int)inputDevices.size() ) {
			try {
				setInputDevice( inputDevices[currentInputIndex] );
				setupSubTest( mSubTests[mCurrentSubTest] );
				mStatusMessage = "Switched input to: " + inputDevices[currentInputIndex]->getName();
			}
			catch( const std::exception &exc ) {
				mStatusMessage = string( "Input switch failed: " ) + exc.what();
				CI_LOG_E( mStatusMessage );
			}
		}
	}

	const auto &outputDevices = audio::Device::getOutputDevices();
	int currentOutputIndex = -1;
	vector<string> outputNames;
	for( int i = 0; i < (int)outputDevices.size(); i++ ) {
		string label = outputDevices[i]->getName();
		if( mSysDefaultOutput && mSysDefaultOutput->getKey() == outputDevices[i]->getKey() )
			label += " [default]";
		outputNames.push_back( label );
		if( mOutputDeviceNode && mOutputDeviceNode->getDevice() && mOutputDeviceNode->getDevice()->getKey() == outputDevices[i]->getKey() ) {
			currentOutputIndex = i;
		}
	}
	if( ! outputNames.empty() && im::ListBox( "output devices", &currentOutputIndex, outputNames, std::min<int>( maxVisibleDevices, (int)outputNames.size() ) ) ) {
		if( currentOutputIndex >= 0 && currentOutputIndex < (int)outputDevices.size() ) {
			const bool wasEnabled = ctx->isEnabled();
			ctx->disable();
			try {
				setOutputDevice( outputDevices[currentOutputIndex] );
				setupSubTest( mSubTests[mCurrentSubTest] );
				ctx->setEnabled( wasEnabled );
				mStatusMessage = "Switched output to: " + outputDevices[currentOutputIndex]->getName();
			}
			catch( const std::exception &exc ) {
				mStatusMessage = string( "Output switch failed: " ) + exc.what();
				CI_LOG_E( mStatusMessage );
			}
		}
	}

	im::Separator();
	if( im::ListBox( "sub-tests", &mCurrentSubTest, mSubTests, (int)mSubTests.size() ) ) {
		setupSubTest( mSubTests[mCurrentSubTest] );
	}

	im::Separator();
	im::Text( "Device Events (%zu):", mEventLog.size() );
	im::SameLine();
	if( im::SmallButton( "Clear" ) ) {
		mEventLog.clear();
	}
	if( mEventLog.empty() ) {
		im::TextDisabled( "(no hot-plug / format events yet)" );
	}
	else {
		for( const auto &entry : mEventLog ) {
			im::TextWrapped( "%s", entry.c_str() );
		}
	}
}

