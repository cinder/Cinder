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
#include <string>

class DeviceTest : public AudioTest {
  public:
	DeviceTest();

	void update() override;
	void draw() override;
	void updateUI() override;

	void setOutputDevice( const ci::audio::DeviceRef &device, size_t numChannels = 0 );
	void setInputDevice( const ci::audio::DeviceRef &device, size_t numChannels = 0 );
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

	ci::audio::InputDeviceNodeRef		mInputDeviceNode;
	ci::audio::OutputDeviceNodeRef		mOutputDeviceNode;
	ci::audio::MonitorNodeRef			mMonitor;
	ci::audio::MonitorSpectralNodeRef	mLoopbackSpectral;
	ci::audio::BufferRecorderNodeRef	mRecorder;
	ci::audio::GainNodeRef				mGain;
	ci::audio::GenNodeRef				mGen;
	ci::audio::NodeRef					mThrowingNode;
	ci::signals::ScopedConnection		mParamsDidChangeConn;

	int mSendChannel = 2;
	uint64_t mUnderrunCount = 0;
	uint64_t mOverrunCount = 0;
	bool mLoopbackCheckActive = false;
	double mLoopbackCheckEndTime = 0.0;
	std::string mStatusMessage;

	ci::Anim<float> mInputDeviceNodeUnderrunFade, mInputDeviceNodeOverrunFade, mOutputDeviceNodeClipFade;
	ci::Anim<float> mViewYOffset; // for iOS keyboard
	ci::Rectf mUnderrunRect, mOverrunRect, mClipRect;
};
