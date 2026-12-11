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

#include "cinder/Cinder.h"
#include "cinder/audio/Device.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

struct IMMDevice;
struct IMMNotificationClient;

namespace cinder { namespace audio { namespace msw {

struct DeviceManagerWasapiTestAccess;

class CI_API DeviceManagerWasapi : public DeviceManager {
  public:
	DeviceManagerWasapi();
	~DeviceManagerWasapi() override;

	DeviceRef getDefaultOutput() override;
	DeviceRef getDefaultInput() override;

	//! Returns the currently active devices. Returned snapshot references remain valid and immutable for the lifetime of this manager.
	const std::vector<DeviceRef>& getDevices() override;

	DeviceRef findDeviceByName( const std::string &name, bool supportsOutput, bool supportsInput ) override;
	DeviceRef findDeviceByKey( const std::string &key ) override;

	std::string getName( const DeviceRef &device ) override;
	size_t getNumInputChannels( const DeviceRef &device ) override;
	size_t getNumOutputChannels( const DeviceRef &device ) override;
	size_t getSampleRate( const DeviceRef &device ) override;
	size_t getFramesPerBlock( const DeviceRef &device ) override;

	void setSampleRate( const DeviceRef &device, size_t sampleRate ) override;
	void setFramesPerBlock( const DeviceRef &device, size_t framesPerBlock ) override;

	void pollNotifications() override;

	//! Returns the active IMMDevice for \a device, or nullptr if \a device is null, unknown, or not currently active.
	std::shared_ptr<::IMMDevice> getIMMDevice( const DeviceRef &device );
	//! Returns true if \a device is currently active and available on the system.
	bool isDeviceActive( const DeviceRef &device ) override;
	//! Returns true because WASAPI monitors live endpoint, default-device, and format notifications.
	bool supportsDeviceChangeNotifications() const override { return true; }
	//! Schedules a coalesced control-thread DevicesChanged check after a WASAPI stream invalidation (even if the scan diff is empty).
	void notifyStreamInvalidated();

  protected:
	void onSignalAccessed() override;

  private:
	struct DeviceInfo {
		enum Usage { INPUT, OUTPUT };

		std::string		mKey;						//! UTF-8 endpoint key used by Device
		std::string		mName;						//! friendly device name
		Usage			mUsage = OUTPUT;
		std::wstring	mEndpointId;				//! wide endpoint id used by WASAPI / MMDevice
		unsigned long	mState = 0;
		size_t			mNumChannels = 0;
		size_t			mSampleRate = 0;
		size_t			mFramesPerBlock = 0;
		size_t			mHardwareSampleRate = 0;
		size_t			mHardwareFramesPerBlock = 0;
		uint16_t		mHardwareBitsPerSample = 0;
		uint16_t		mHardwareValidBitsPerSample = 0;
		uint32_t		mHardwareChannelMask = 0;
		bool			mHasUserSampleRate = false;
		bool			mHasUserFramesPerBlock = false;
		bool			mActive = false;
	};

	struct HardwareFormat {
		size_t		mNumChannels = 0;
		size_t		mSampleRate = 0;
		size_t		mFramesPerBlock = 0;
		uint16_t	mBitsPerSample = 0;
		uint16_t	mValidBitsPerSample = 0;
		uint32_t	mChannelMask = 0;

		bool operator==( const HardwareFormat &rhs ) const
		{
			return mNumChannels == rhs.mNumChannels
				&& mSampleRate == rhs.mSampleRate
				&& mFramesPerBlock == rhs.mFramesPerBlock
				&& mBitsPerSample == rhs.mBitsPerSample
				&& mValidBitsPerSample == rhs.mValidBitsPerSample
				&& mChannelMask == rhs.mChannelMask;
		}
		bool operator!=( const HardwareFormat &rhs ) const { return ! ( *this == rhs ); }
	};

	struct ScanResult {
		bool					mSucceeded = false;
		std::vector<DeviceInfo>	mScannedDevices;
		std::string				mDefaultOutputKey;
		std::string				mDefaultInputKey;
	};

	struct PendingBatch;
	struct PendingDispatch;
	struct DispatcherState;
	class NotificationClient;
	struct Impl;

	using ScanFunc = std::function<ScanResult()>;

	DeviceManagerWasapi( ScanFunc scanOverride, bool registerComCallback,
		std::chrono::milliseconds debounceQuiet, std::chrono::milliseconds debounceMax );

	void tryAttachToApp();
	void ensureDevicesPopulated();
	void commitPendingHeadlessScanIfReady();
	void refreshDevices();
	static void flushPendingDispatch( std::shared_ptr<DispatcherState> state, bool fromAppDispatch );
	static ::IMMNotificationClient* createNotificationClient( const std::shared_ptr<DispatcherState> &state );
	::IMMNotificationClient* createTestNotificationClient() const;
	bool hasPendingDispatch() const;
	uint64_t pendingDispatchEpoch() const;
	bool copyDeviceInfo( const DeviceRef &device, DeviceInfo *outInfo );
	ScanResult runScan() const;
	ScanResult scanSystemDevices() const;
	void mergeScanLocked( uint64_t scanEpoch, const ScanResult &scan, bool updateExistingFormats );
	static HardwareFormat makeHardwareFormat( const DeviceInfo &info );

	std::unique_ptr<Impl> mImpl;

	friend struct DeviceManagerWasapiTestAccess;
};

} } } // namespace cinder::audio::msw
