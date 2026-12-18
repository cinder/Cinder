/*
 Copyright (c) 2012, The Cinder Project, All rights reserved.
 Copyright (c) Microsoft Open Technologies, Inc. All rights reserved.

 This code is intended for use with the Cinder C++ library: http://libcinder.org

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

#include "cinder/Cinder.h"
#include <mutex>

#if defined( __ANDROID__ ) && defined( __clang__ )
 	#if defined( __GNUC__ )
 		#define SAVED__GNUC__ __GNUC__
 		#undef __GNUC__
 	#endif

 	#if defined( __GNUC_MINOR__ )
 		#define SAVED__GNUC_MINOR__ __GNUC_MINOR__
 		#undef __GNUC_MINOR__
 	#endif

 	#define __GNUC__ 		4
 	#define __GNUC_MINOR__	9
	#include "asio/asio.hpp"

 	#if defined( SAVED__GNUC__ )
 		#undef  __GNUC__
 		#define __GNUC__ SAVED__GNUC__
 		#undef  SAVED__GNUC__
 	#else
		#undef __GNUC__
 	#endif 

 	#if defined( SAVED__GNUC_MINOR__ )
 		#undef  __GNUC_MINOR__
 		#define __GNUC_MINOR__ SAVED__GNUC_MINOR__
 		#undef  SAVED__GNUC_MINOR__
 	#else
		#undef __GNUC_MINOR__
 	#endif
#else
  #if defined( linux ) || defined( __linux ) || defined( __linux__ )
    #define CINDER_ASIO_CLANG_BUILTIN_OFFSETOF
  #endif
 	#if defined( __ANDROID__ )
 		#include "cinder/android/libc_helper.h"
 	#endif
	#include "asio/asio.hpp"
#endif

#include "cinder/app/AppBase.h"
#include "cinder/app/Renderer.h"
#include "cinder/Camera.h"
#include "cinder/System.h"
#include "cinder/Utilities.h"
#include "cinder/Timeline.h"
#include "cinder/Thread.h"
#include "cinder/Log.h"

#include <atomic>

using namespace std;


#if defined( CINDER_ANDROID )
#include "cinder/android/AndroidDevLog.h"
using namespace ci::android;
#endif

namespace cinder { namespace app {

AppBase*					AppBase::sInstance = nullptr;			// Static instance of App, effectively a singleton
AppBase::Settings*			AppBase::sSettingsFromMain = nullptr;
static std::thread::id		sPrimaryThreadId = std::this_thread::get_id();
static std::atomic<int>		sExitCode{ 0 };

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// AppBase::Settings

#if defined( CINDER_ANDROID )
AppBase::Settings::Settings()
	: mShouldQuit( false ), mQuitOnLastWindowClose( true ), mPowerManagementEnabled( false ),
	  mFrameRate( 60 ), mFrameRateEnabled( true ), mHighDensityDisplayEnabled( false ), mMultiTouchEnabled( true )
#else
AppBase::Settings::Settings()
	: mShouldQuit( false ), mQuitOnLastWindowClose( true ), mPowerManagementEnabled( false ),
	  mFrameRate( 60 ), mFrameRateEnabled( true ), mHighDensityDisplayEnabled( false ), mMultiTouchEnabled( false )
#endif		
{
}

void AppBase::Settings::init( const RendererRef &defaultRenderer, const char *title )
{
	mDefaultRenderer = defaultRenderer;
	if( title )
		mTitle = title;
}

void AppBase::Settings::disableFrameRate()
{
	mFrameRateEnabled = false;
}

void AppBase::Settings::setFrameRate( float frameRate )
{
	mFrameRate = frameRate;
}

void AppBase::Settings::prepareWindow( const Window::Format &format )
{
	mWindowFormats.push_back( format );
}

void AppBase::Settings::setShouldQuit( bool shouldQuit )
{
	mShouldQuit = shouldQuit;
}

namespace {

std::mutex						sAppIoRegistryMutex;
std::weak_ptr<asio::io_context>	sActiveAppIo;
bool							sAppIoExisted = false;
bool							sAppIoShuttingDown = false;

} // anonymous namespace

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// AppBase

// static
std::weak_ptr<asio::io_context> AppBase::getActiveIoContext( bool *outAppExisted, bool *outShuttingDown )
{
	std::lock_guard<std::mutex> lock( sAppIoRegistryMutex );
	if( outAppExisted )
		*outAppExisted = sAppIoExisted;
	if( outShuttingDown )
		*outShuttingDown = sAppIoShuttingDown;
	return sActiveAppIo;
}

AppBase::AppBase()
	: mFrameCount( 0 ), mAverageFps( 0 ), mFpsSampleInterval( 1 ), mTimer( true ), mTimeline( Timeline::create() ),
		mFpsLastSampleFrame( 0 ), mFpsLastSampleTime( 0 ), mLaunchCalled( false ), mQuitRequested( false )
{
	sInstance = this;

	mDefaultRenderer = sSettingsFromMain->getDefaultRenderer();
	mMultiTouchEnabled = sSettingsFromMain->isMultiTouchEnabled();
	mHighDensityDisplayEnabled = sSettingsFromMain->isHighDensityDisplayEnabled();

	mIo = shared_ptr<asio::io_context>( new asio::io_context() );
	mIoWork = shared_ptr<asio::executor_work_guard<asio::io_context::executor_type>>(
		new asio::executor_work_guard<asio::io_context::executor_type>( asio::make_work_guard( *mIo ) ) );

	{
		std::lock_guard<std::mutex> lock( sAppIoRegistryMutex );
		sActiveAppIo = mIo;
		sAppIoExisted = true;
		sAppIoShuttingDown = false;
	}

	// due to an issue with boost::filesystem's static initialization on Windows, 
	// it's necessary to create a fs::path here in case of secondary threads doing the same thing simultaneously
#if defined( CINDER_MSW )
	fs::path dummyPath( "dummy" );
#endif
}

AppBase::~AppBase()
{
	{
		std::lock_guard<std::mutex> lock( sAppIoRegistryMutex );
		sAppIoShuttingDown = true;
		sActiveAppIo.reset();
	}
	if( mIo )
		mIo->stop();
	mIoWork.reset();
	mIo.reset();
	if( sInstance == this )
		sInstance = nullptr;
}

AppBase* AppBase::get() 
{ 
	return sInstance; 
}

void AppBase::setExitCode( int code )
{
	sExitCode.store( code, std::memory_order_relaxed );
}

int AppBase::getExitCode()
{
	return sExitCode.load( std::memory_order_relaxed );
}

// These are called by application instantiation main functions
// static
void AppBase::prepareLaunch()
{
	sExitCode.store( 0, std::memory_order_relaxed );
	Platform::get()->prepareLaunch();
}

// static
void AppBase::initialize( Settings *settings, const RendererRef &defaultRenderer, const char *title )
{
	settings->init( defaultRenderer, title );

	sSettingsFromMain = settings;
}

void AppBase::onTerminate()
{
	if( auto excptr = std::current_exception() ) {
		try {
			std::rethrow_exception( excptr );
		}
		catch( const std::exception & exc ) {
			CI_LOG_F( "Terminating due to uncaught exception, type: " << System::demangleTypeName( typeid( exc ).name() ) << ", what: " << exc.what() );
		}
		catch( ... ) {
			CI_LOG_F( "Terminating due to unknown uncaught exception" );
		}
	}
	std::exit( EXIT_FAILURE );
}

void AppBase::executeLaunch()
{
	std::set_terminate( onTerminate );

	// a quit() was called from the app constructor; don't launch
	if( mQuitRequested )
		return;

	mLaunchCalled = true;
	launch();
}

// static
void AppBase::cleanupLaunch()
{
	Platform::get()->cleanupLaunch();

#if defined( CINDER_ANDROID ) || defined( CINDER_LINUX )
	// This will delete Platform::sInstance if it's not null. 
	// Afterwards Platform::sInstance will be set to null.
	Platform::set( nullptr );
#endif 	
}

void AppBase::privateSetup__()
{
	mTimeline->stepTo( static_cast<float>( getElapsedSeconds() ) );

	setup();
}

void AppBase::privateUpdate__()
{
	mFrameCount++;

	// service asio::io_context
	mIo->poll();

	if( getNumWindows() > 0 ) {
		WindowRef mainWin = getWindowIndex( 0 );
		if( mainWin )
			mainWin->getRenderer()->makeCurrentContext();
	}

	mSignalUpdate.emit();

	update();

	mTimeline->stepTo( static_cast<float>( getElapsedSeconds() ) );

	double now = mTimer.getSeconds();
	if( now > mFpsLastSampleTime + mFpsSampleInterval ) {
		//calculate average Fps over sample interval
		uint32_t framesPassed = mFrameCount - mFpsLastSampleFrame;
		mAverageFps = (float)(framesPassed / (now - mFpsLastSampleTime));

		mFpsLastSampleTime = now;
		mFpsLastSampleFrame = mFrameCount;
	}
}

void AppBase::emitCleanup()
{
	{
		std::lock_guard<std::mutex> lock( sAppIoRegistryMutex );
		sAppIoShuttingDown = true;
		sActiveAppIo.reset();
	}
	mQuitRequested = true;
	if( mIo )
		mIo->stop();
	mSignalCleanup.emit();
	cleanup();
}

void AppBase::emitWillResignActive()
{
	mSignalWillResignActive.emit();
}

void AppBase::emitDidBecomeActive()
{
	mSignalDidBecomeActive.emit();
}

void AppBase::emitDisplayConnected( const DisplayRef &display )
{
	mSignalDisplayConnected.emit( display );
}

void AppBase::emitDisplayDisconnected( const DisplayRef &display )
{
	mSignalDisplayDisconnected.emit( display );
}

void AppBase::emitDisplayChanged( const DisplayRef &display )
{
	mSignalDisplayChanged.emit( display );
}

fs::path AppBase::getOpenFilePath( const fs::path &initialPath, const vector<string> &extensions )
{
	return Platform::get()->getOpenFilePath( initialPath, extensions );
}

fs::path AppBase::getFolderPath( const fs::path &initialPath )
{
	return Platform::get()->getFolderPath( initialPath );
}

fs::path AppBase::getSaveFilePath( const fs::path &initialPath, const vector<string> &extensions )
{
	return Platform::get()->getSaveFilePath( initialPath, extensions );
}

std::ostream& AppBase::console()
{
	return Platform::get()->console();
}

bool AppBase::isMainThread()
{
	return std::this_thread::get_id() == sPrimaryThreadId;
}

void AppBase::dispatchAsync( const std::function<void()> &fn )
{
	asio::post( io_context(), fn );
}

Surface	AppBase::copyWindowSurface()
{
	return getWindow()->getRenderer()->copyWindowSurface(
			getWindow()->toPixels( getWindow()->getBounds() ), getWindow()->toPixels( getWindow()->getHeight() ) );
}

Surface	AppBase::copyWindowSurface( const Area &area )
{
	Area clippedArea = area.getClipBy( getWindow()->toPixels( getWindow()->getBounds() ) );
	return getWindow()->getRenderer()->copyWindowSurface( clippedArea, getWindow()->toPixels( getWindow()->getHeight() ) );
}

void AppBase::restoreWindowContext()
{
	getWindow()->getRenderer()->makeCurrentContext();
}

} } // namespace cinder::app
