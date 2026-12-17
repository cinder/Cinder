
#include "cinder/app/App.h"
#include "cinder/app/RendererGl.h"
#include "cinder/gl/gl.h"
#include "cinder/Timeline.h"
#include "cinder/Log.h"
#include "cinder/Utilities.h"
#include "cinder/audio/Context.h"
#include "cinder/CinderImGui.h"

#include "Factory.h"
#include "NodeBasicTest.h"
#include "NodeEffectsTest.h"
#include "ParamTest.h"
#include "DeviceTest.h"
#include "SamplePlayerTest.h"
#include "SpectralTest.h"
#include "WaveTableTest.h"
#include "VoiceTest.h"
#include "StressTest.h"

using namespace ci;
using namespace std;
namespace im = ImGui;

#define TEST_LOW_LATENCY 0
#define WASAPI_EXCLUSIVE_MODE 0 // MSW only

#if WASAPI_EXCLUSIVE_MODE && defined( CINDER_MSW )
#include "cinder/audio/msw/ContextWasapi.h"
#endif

// To use Live++, place necessary files in a folder called LivePP next to the cinder folder
#define	LIVEPP_ENABLED 0
#if LIVEPP_ENABLED
#include "LPP_API_x64_CPP.h"
#endif

const int	SCREEN_INDEX	= 0;
const ivec2 WINDOW_POS		= { 200, 200 };
const ivec2 WINDOW_SIZE		= { 1600, 1000 };

class AudioTestsApp : public app::App {
  public:
	void setup() override;
	void keyDown( app::KeyEvent event ) override;
	void fileDrop( app::FileDropEvent event ) override;
	void resize() override;
	void update() override;
	void draw() override;

	void reload();
	void printDefaultOutput();

	void initImGui();
	void updateImGui();
	void updateContextUI();

	bool	mImGuiEnabled		= true;
	bool	mContextUIEnabled	= true;

	audiotest::Factory<AudioTest>	mTestFactory;
	AudioTestRef					mCurrentTest;
	int								mCurrenTestIndex = 0;
};

void prepareSettings( app::App::Settings *settings )
{
#if LIVEPP_ENABLED
	{
		CI_LOG_I( "executable path:" << app::Platform::get()->getExecutablePath() );

		lpp::LppDefaultAgent lppAgent = lpp::LppCreateDefaultAgent( nullptr, L"../../../../../../../../../../LivePP" );
		lppAgent.EnableModule( lpp::LppGetCurrentModulePath(), lpp::LPP_MODULES_OPTION_ALL_IMPORT_MODULES, nullptr, nullptr );
	}
#endif

	settings->setWindowPos( WINDOW_POS );
	settings->setWindowSize( WINDOW_SIZE );
	if( SCREEN_INDEX > 0 && Display::getDisplays().size() >= SCREEN_INDEX ) {
		settings->setDisplay( Display::getDisplays()[SCREEN_INDEX] );
	}
}

void AudioTestsApp::setup()
{
	initImGui();

	mTestFactory.registerBuilder<NodeBasicTest>( "Node Basic" );
	mTestFactory.registerBuilder<NodeEffectsTest>( "Node Effects" );
	mTestFactory.registerBuilder<ParamTest>( "Param" );
	mTestFactory.registerBuilder<DeviceTest>( "Device" );
	mTestFactory.registerBuilder<SamplePlayerTest>( "Samples" );
	mTestFactory.registerBuilder<SpectralTest>( "Spectral" );
	mTestFactory.registerBuilder<WaveTableTest>( "WaveTable" );
	mTestFactory.registerBuilder<VoiceTest>( "Voice" );
	mTestFactory.registerBuilder<StressTest>( "Stress" );

	auto ctx = audio::master();

#if WASAPI_EXCLUSIVE_MODE && defined( CINDER_MSW )
	CI_LOG_I( "enabling WASAPI exlusive mode" );
	dynamic_cast<audio::msw::ContextWasapi *>( ctx )->setExclusiveModeEnabled();
#endif
#if TEST_LOW_LATENCY
	auto lineOut = ctx->createOutputDeviceNode();
	if( auto dev = lineOut->getDevice() )
		dev->updateFormat( audio::Device::Format().framesPerBlock( 64 ) );
	ctx->setOutput( lineOut );
#endif

	CI_LOG_I( "Context samplerate: " << ctx->getSampleRate() << ", frames per block: " << ctx->getFramesPerBlock() );
	printDefaultOutput();

	reload();
}

void AudioTestsApp::reload()
{
	auto ctx = audio::master();
	audio::ScopedEnableContext scopedDisableCtx( ctx, false );
	ctx->disconnectAllNodes();

	auto firstRun = mCurrentTest == nullptr;

	string testName = mTestFactory.getAllKeys()[mCurrenTestIndex];
	mCurrentTest = mTestFactory.build( testName );
	mCurrentTest->setName( testName );

	if( ! firstRun ) {
		mCurrentTest->resize();
	}

	CI_LOG_I( "finished building test '" << testName << "', type: " << System::demangleTypeName( typeid( *mCurrentTest.get() ).name() ) );
}

void AudioTestsApp::printDefaultOutput()
{
	audio::DeviceRef device = audio::Device::getDefaultOutput();
	if( ! device ) {
		CI_LOG_W( "No default output device available." );
		return;
	}

	CI_LOG_I( "device name: " << device->getName() );
	console() << "\t input channels: " << device->getNumInputChannels() << endl;
	console() << "\t output channels: " << device->getNumOutputChannels() << endl;
	console() << "\t samplerate: " << device->getSampleRate() << endl;
	console() << "\t frames per block: " << device->getFramesPerBlock() << endl;
}

void AudioTestsApp::keyDown( app::KeyEvent event )
{
	bool handled = false;
	if( event.isControlDown() ) {
		handled = true;
		if( tolower( event.getChar() ) == 'r' ) {
			reload();
		}
		else if( event.getChar() == 'f' ) {
			setFullScreen( ! isFullScreen() );
		}
		else if( event.getChar() == 'g' ) {
			mImGuiEnabled = ! mImGuiEnabled;
			CI_LOG_I( "ImGui enabled: " << mImGuiEnabled );
		}
		else if( event.getChar() == 'q' ) {
			CI_LOG_I( "Ctrl + q: quitting app." );
			quit();
		}
		else {
			handled = false;
		}
	}
	else if( event.getCode() == app::KeyEvent::KEY_SLASH ) {
		try {
			auto *ctx = audio::master();
			auto outDev = dynamic_pointer_cast<audio::OutputDeviceNode>( ctx->getOutputSnapshot() );
			const bool enabledOrPending = ctx->isEnabled() || ( outDev && outDev->isPendingResume() );
			ctx->setEnabled( ! enabledOrPending );
		}
		catch( const std::exception &exc ) {
			CI_LOG_E( "Context::setEnabled() failed: " << exc.what() );
		}
	}

	//if( ! handled ) {
	//	mCurrentTest->keyDown( event );
	//}
}

void AudioTestsApp::fileDrop( app::FileDropEvent event )
{
	if( mCurrentTest ) {
		const fs::path &filePath = event.getFile( 0 );
		CI_LOG_I( "opening file: " << filePath );
		mCurrentTest->openFile( filePath );
	}
}

void AudioTestsApp::resize()
{
	if( mCurrentTest ) {
		mCurrentTest->resize();
	}
}

void AudioTestsApp::update()
{
	if( mImGuiEnabled ) {
		updateImGui();	
	}
	if( mCurrentTest ) {
		mCurrentTest->update();
	}
}

void AudioTestsApp::draw()
{
	gl::clear( Color( 0, 0, 0 ) );

	if( mCurrentTest ) {
		mCurrentTest->draw();
	}
}

// ----------------------------------------------------------------------------------------------------
// ImGui
// ----------------------------------------------------------------------------------------------------

namespace {

const ImGuiCond sWindowCond = ImGuiCond_FirstUseEver;
//const ImGuiCond sWindowCond = ImGuiCond_Always;
const float sWindowPadding = 10;

static bool sThemeIsDark = true;
static float sThemeAlpha = 0.85f;

void substituteNodeLabel( std::string &label )
{
	static vector<pair<string,string>> nameSubstitutes = {
		{ "class cinder::", "ci::" },
		{ "class mason::", "ma::" }
	};

	for( const auto &sub : nameSubstitutes ) {
		auto pos = label.find( sub.first, 0 );
		if( pos != string::npos ) {
			label.replace( pos, sub.first.size(), sub.second );
		}
	}
}

void showNodeFn( ci::audio::Context *ctx, const audio::NodeRef &node, bool expand, audio::NodeRef *hovered, set<audio::Node *> &traversedNodes )
{
	if( ! node )
		return;

	string label = node->getName();
	substituteNodeLabel( label );

	set<audio::NodeRef> inputs;
	{
		lock_guard<mutex> lock( ctx->getMutex() );
		inputs = node->getInputs();
	}

	ImGuiTreeNodeFlags treeNodeFlags = 0;
	im::PushStyleColor( ImGuiCol_Text, node->isEnabled() ? ImVec4( 1, 1, 1, 1 ) : im::GetStyleColorVec4( ImGuiCol_TextDisabled ) );
	if( ! inputs.empty() ) {
		if( expand )
			im::SetNextItemOpen( true );

		if( im::TreeNodeEx( label.c_str(), treeNodeFlags ) ) {

			if( traversedNodes.count( node.get() ) ) {
				im::Text( "** recursion detected **" );
				im::PopStyleColor();
				im::TreePop();
				return;
			}
			else {
				traversedNodes.insert( node.get() );
			}

			if( im::IsItemHovered() ) {
				*hovered = node;
			}

			for( const auto &input : inputs ) {
				showNodeFn( ctx, input, expand, hovered, traversedNodes );
			}

			im::TreePop();
		}
	}
	else {
		treeNodeFlags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiTreeNodeFlags_Bullet;
		im::TreeNodeEx( label.c_str(), treeNodeFlags );

		if( im::IsItemHovered() ) {
			*hovered = node;
		}
	}

	im::PopStyleColor();
};

//! util function for showing all nodes in a tree
void showContextGraph( ci::audio::Context *ctx )
{
	set<audio::Node *> traversedNodes;
	im::Text( "Context Graph:" );
	im::SameLine();

	static bool expand = false;
	im::Checkbox( "expand all", &expand );

	im::BeginChild( "Context Graph", vec2( 0, im::GetWindowHeight() - 100 ) );
	audio::NodeRef hovered;
	if( auto output = ctx->getOutput() )
		showNodeFn( ctx, output, expand, &hovered, traversedNodes );

	vector<audio::NodeRef> autoPulledNodes;
	{
		lock_guard<mutex> lock( ctx->getMutex() );
		const auto &cached = ctx->getAutoPulledNodes();
		autoPulledNodes.reserve( cached.size() );
		for( audio::Node *node : cached ) {
			if( node )
				autoPulledNodes.push_back( node->shared_from_this() );
		}
	}
	if( ! autoPulledNodes.empty() ) {
		im::Separator();
		im::Text( "auto pulled nodes: %d", (int)autoPulledNodes.size() );
		for( const auto &node : autoPulledNodes ) {
			showNodeFn( ctx, node, expand, &hovered, traversedNodes );
		}
	}

	im::EndChild();

	// show info at bottom of window for hovered audio::Nodes
	im::Separator();
	if( hovered ) {
		string name = hovered->getName();
		substituteNodeLabel( name );

		bool processesInPlace = false;
		audio::Node::ChannelMode mode = audio::Node::ChannelMode::SPECIFIED;
		size_t numChannels = 0;
		{
			lock_guard<mutex> lock( ctx->getMutex() );
			processesInPlace = hovered->getProcessesInPlace();
			mode = hovered->getChannelMode();
			numChannels = hovered->getNumChannels();
		}

		const char *processMode = processesInPlace ? "in-place" : "sum";
		string channelMode;
		switch( mode ) {
			case audio::Node::ChannelMode::SPECIFIED:		channelMode = "specified"; break;
			case audio::Node::ChannelMode::MATCHES_INPUT:	channelMode = "matches input"; break;
			case audio::Node::ChannelMode::MATCHES_OUTPUT:	channelMode = "matches output"; break;
			default: CI_ASSERT_NOT_REACHABLE(); break;
		}

		im::Text( "%s: channels: %d, mode: %s (%s)", name.c_str(), (int)numChannels, processMode, channelMode.c_str() );

		auto mathNode = dynamic_cast<audio::MathNode *>( hovered.get() );
		if( mathNode ) {
			im::SameLine();
			im::Text( "| value: %0.3f", mathNode->getValue() );
		}
	}
	else {
		im::Text( "" );
	}

}

} // anon namespace

// called on first render loop, because we need a valid gl::context
void AudioTestsApp::initImGui()
{
	IMGUI_CHECKVERSION();
	im::Initialize();
}

// only called from main thread, after ImGui has been initialized on the first Window's render thread
void AudioTestsApp::updateImGui()
{
	im::GetIO().FontGlobalScale = getWindowContentScale();
	im::GetIO().FontAllowUserScaling = true;

	im::SetNextWindowPos( { sWindowPadding, sWindowPadding }, sWindowCond );
	im::SetNextWindowSize( { 334, 375 }, sWindowCond );
	if( im::Begin( "General", nullptr ) ) {
		im::Text( "fps: %0.2f, seconds running: %0.1f", app::App::get()->getAverageFps(), app::App::get()->getElapsedSeconds() );
		im::Separator();

		if( im::Button( "reload" ) ) {
			reload();
		}
		im::SameLine();
		im::Text( "user settings" );

		im::Checkbox( "GUI (ctrl + g)", &mImGuiEnabled );
		im::Checkbox( "Show audio::Context UI", &mContextUIEnabled );

		im::Separator();
		im::Text( "Audio" );

		auto *ctx = audio::master();
		auto outDev = dynamic_pointer_cast<audio::OutputDeviceNode>( ctx->getOutputSnapshot() );
		bool audioEnabled = ctx->isEnabled() || ( outDev && outDev->isPendingResume() );
		if( im::Checkbox( "enabled ('/')", &audioEnabled ) ) {
			try {
				ctx->setEnabled( audioEnabled );
			}
			catch( const std::exception &exc ) {
				CI_LOG_E( "Context::setEnabled() failed: " << exc.what() );
			}
		}

		if( im::Button( "print audio graph" ) ) {
			app::console() << audio::master()->printGraphToString();
			app::console() << "--------------------------------------------------" << endl;
			app::console() << "-------------- Graph configuration: --------------" << endl;
		}
		if( im::Button( "print default output" ) ) {
			printDefaultOutput();
		}
		static vector<string> sTests = mTestFactory.getAllKeys();
		if( im::ListBox( "tests", &mCurrenTestIndex, sTests, (int)sTests.size() ) ) {
			reload();
		}

	}
	im::End(); // "General"

	if( mCurrentTest ) {
		im::SetNextWindowPos( { 354, 100 }, sWindowCond );
		im::SetNextWindowSize( { 800, 490 }, sWindowCond );
		im::Begin( mCurrentTest->getName().c_str() );

		mCurrentTest->updateUI();

		im::End();
	}

	if( mContextUIEnabled ) {
		updateContextUI();
	}
}

void AudioTestsApp::updateContextUI()
{
	const vec2 contextWindowSize = { 430, 420 };
	im::SetNextWindowPos( vec2( getWindowSize() ) - contextWindowSize - vec2( sWindowPadding ), sWindowCond );
	im::SetNextWindowSize( contextWindowSize, sWindowCond );

	if( ! im::Begin( "Audio Context", &mContextUIEnabled ) ) {
		im::End();
		return;
	}

	auto ctx = audio::master();

	im::Text( "dsp %s, samplerate: %d, frames per block: %d", ( ctx->isEnabled() ? "enabled" : "disabled" ), (int)ctx->getSampleRate(), (int)ctx->getFramesPerBlock() );
	im::Text( "processed frames: %llu (%.2fs)", (unsigned long long)ctx->getNumProcessedFrames(), ctx->getNumProcessedSeconds() );
	im::Separator();
	showContextGraph( ctx );

	im::End(); // Audio Context
}

CINDER_APP( AudioTestsApp, app::RendererGl( app::RendererGl::Options().msaa( 2 ) ), prepareSettings )
