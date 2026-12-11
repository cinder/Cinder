#pragma once

#include "AudioTest.h"

#include "cinder/Rect.h"
#include "cinder/Tween.h"

#include "cinder/audio/GainNode.h"
#include "cinder/audio/GenNode.h"
#include "cinder/audio/OutputNode.h"
#include "cinder/audio/MonitorNode.h"
#include "cinder/audio/SampleRecorderNode.h"

#include <atomic>
#include <deque>
#include <string>

class DeviceTest : public AudioTest {
  public:
	DeviceTest();

	void update() override;
	void draw() override;
	void updateUI() override;

	void setOutputDevice( const ci::audio::DeviceRef &device, size_t numChannels = 0 );
	void setInputDevice( const ci::audio::DeviceRef &device, size_t numChannels = 0 );
	void setDefaultFollowingOutput( size_t numChannels = 0 );
	void setDefaultFollowingInput( size_t numChannels = 0 );
	void connectOutputDeviceParamSignals();
	void setupMultiChannelDevice( const std::string &deviceName );
	void setupMultiChannelDeviceWindows( const std::string &deviceName );
	void setupRolandOctaCaptureInputMonitoring();
	void printDeviceDetails( const ci::audio::DeviceRef &device );
	void startRecording();
	void writeRecordedToFile();

	void setupSine();
	void setupNoise();
	void setupInputPulled();
	void setupIOClean();
	void setupIOProcessed();
	void setupIOAndSine();
	void setupSend();
	void setupSendStereo();

	void setupSubTest( const std::string &testName );
	void runRapidToggleStress();
	void runInitDestroySoak();
	void triggerRenderException();
	void startLoopbackCheck();
	void finishLoopbackCheck();
	void logDeviceEvent( const std::string &event );

	ci::audio::InputDeviceNodeRef		mInputDeviceNode;
	ci::audio::OutputDeviceNodeRef		mOutputDeviceNode;
	ci::audio::MonitorNodeRef			mMonitor;
	ci::audio::MonitorSpectralNodeRef	mLoopbackSpectral;
	ci::audio::BufferRecorderNodeRef	mRecorder;
	ci::audio::GainNodeRef				mGain;
	ci::audio::GenNodeRef				mGen;
	ci::audio::NodeRef					mThrowingNode;

	int mSendChannel = 2;
	uint64_t mUnderrunCount = 0;
	uint64_t mOverrunCount = 0;
	bool mLoopbackCheckActive = false;
	double mLoopbackCheckEndTime = 0.0;
	std::string mStatusMessage;
	std::deque<std::string> mEventLog;
#if defined( CINDER_MSW )
	ci::audio::DeviceRef mSysDefaultOutput;
	ci::audio::DeviceRef mSysDefaultInput;
#endif

	ci::Anim<float> mInputDeviceNodeUnderrunFade, mInputDeviceNodeOverrunFade, mOutputDeviceNodeClipFade;
	ci::Anim<float> mViewYOffset; // for iOS keyboard
	ci::Rectf mUnderrunRect, mOverrunRect, mClipRect;

	ci::signals::ScopedConnection		mParamsWillChangeConn;
	ci::signals::ScopedConnection		mParamsDidChangeConn;
	ci::signals::ScopedConnection		mDevicesChangedConn;
	ci::signals::ScopedConnection		mDefaultOutputChangedConn;
	ci::signals::ScopedConnection		mDefaultInputChangedConn;
};
