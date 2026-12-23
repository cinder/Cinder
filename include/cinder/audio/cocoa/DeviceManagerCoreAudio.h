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

#pragma once

#include "cinder/audio/Device.h"

#include <AudioUnit/AudioUnit.h>
#include <CoreAudio/CoreAudio.h>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace cinder { namespace audio { namespace cocoa {

struct DeviceManagerCoreAudioTestAccess;

class DeviceManagerCoreAudio : public DeviceManager {
  public:
	DeviceManagerCoreAudio();
	~DeviceManagerCoreAudio() override;

	DeviceRef findDeviceByKey( const std::string &key )							override;

	const std::vector<DeviceRef>& getDevices()									override;
	DeviceRef getDefaultOutput()												override;
	DeviceRef getDefaultInput()													override;

	std::string getName( const DeviceRef &device )								override;
	size_t getNumInputChannels( const DeviceRef &device )						override;
	size_t getNumOutputChannels( const DeviceRef &device )						override;
	size_t getSampleRate( const DeviceRef &device )								override;
	size_t getFramesPerBlock( const DeviceRef &device )							override;

	void setSampleRate( const DeviceRef &device, size_t sampleRate )			override;
	void setFramesPerBlock( const DeviceRef &device, size_t framesPerBlock )	override;

	bool isFormatUpdatedAsync() const											override	{ return true; }
	bool isDeviceActive( const DeviceRef &device )								override;
	bool supportsDeviceChangeNotifications() const								override	{ return true; }
	void pollNotifications()													override;

	//! Sets the device related to \a device and managed by \a componentInstance as the current active audio device.
	//! If \a outIncarnation is non-null, writes the exact (serviceGeneration << 32) | AudioDeviceID bound to the AudioUnit.
	void setCurrentOutputDevice( const DeviceRef &device, ::AudioComponentInstance componentInstance, uint64_t *outIncarnation = nullptr );
	void setCurrentInputDevice( const DeviceRef &device, ::AudioComponentInstance componentInstance, uint64_t *outIncarnation = nullptr );
	//! Clears the currently tracked input device listener (e.g. when switching to synchronous I/O sharing the output device).
	void clearCurrentInputDevice();

	//! Returns the current (serviceGeneration << 32) | AudioDeviceID incarnation for \a device, or 0 if inactive.
	uint64_t getDeviceIncarnation( const DeviceRef &device );
	//! Returns true if \a device is active and still matches the given \a incarnation.
	bool isDeviceIncarnationCurrent( const DeviceRef &device, uint64_t incarnation );

  protected:
	void onSignalAccessed() override;

  private:
	struct ScannedDevice {
		::AudioDeviceID	mDeviceId = kAudioObjectUnknown;
		std::string		mKey;
		std::string		mLegacyKey;
		std::string		mName;
		size_t			mNumInputChannels = 0;
		size_t			mNumOutputChannels = 0;
		size_t			mSampleRate = 0;
		size_t			mFramesPerBlock = 0;
	};

	struct ScanResult {
		bool						mSucceeded = true;
		bool						mHasDefaultOutput = true;
		bool						mHasDefaultInput = true;
		std::vector<ScannedDevice>	mDevices;
		std::string					mDefaultOutputKey;
		std::string					mDefaultInputKey;
	};

	using ScanFunc = std::function<ScanResult()>;

	struct SharedState;
	struct Impl;

	DeviceManagerCoreAudio( ScanFunc scanOverride, bool registerHalListeners );

	void tryAttachToApp();
	void ensureDevicesPopulated();
	void registerSystemListeners();
	void unregisterSystemListeners();
	void setCurrentDeviceImpl( const DeviceRef &device, DeviceRef &current, ::AudioDeviceID &currentDeviceId, ::AudioComponentInstance componentInstance, bool isOutput, uint64_t *outIncarnation );
	bool hasListenerCoverageLocked( ::AudioDeviceID deviceId, uint32_t propBit ) const;
	void resolveUncoveredPendingUserFormat( const DeviceRef &device, ::AudioDeviceID deviceId );
	void registerPropertyListeners( const DeviceRef &device, ::AudioDeviceID deviceId, bool isOutput );
	void unregisterPropertyListeners( ::AudioDeviceID deviceId, bool isOutput );

	static void flushPendingDispatch( std::shared_ptr<SharedState> state, bool fromAppDispatch );
	ScanResult runScan() const;
	static ScanResult scanSystemDevices();
	void mergeScanLocked( const ScanResult &scan, uint64_t scanEpoch, bool updateExistingFormats );
	bool hasPendingDispatch() const;
	void enqueueSystemChange( bool serviceRestarted = false );
	void enqueueFormatChange( const DeviceRef &device, bool emitWillChange, bool isUserCompletion = false );
	void handlePropertyFormatCallback( const DeviceRef &device, uint32_t firedMask );
	void markPendingUserFormat( const DeviceRef &device, uint32_t propMask );

	static bool					isSampleRateSupported( ::AudioDeviceID deviceId, size_t sampleRate );
	std::pair<size_t, size_t>	getAcceptableFramesPerBlockRange( ::AudioDeviceID deviceId );

	static std::string legacyKeyForDeviceId( ::AudioDeviceID deviceId );
	static std::string keyForDeviceId( ::AudioDeviceID deviceId );

	std::unique_ptr<Impl> mImpl;

	friend class Context;
	friend struct DeviceManagerCoreAudioTestAccess;
};

} } } // namespace cinder::audio::cocoa
