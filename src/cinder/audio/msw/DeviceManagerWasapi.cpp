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

#include "cinder/Cinder.h"

#if( _WIN32_WINNT >= 0x0600 ) // Requires Windows Vista+

#include "cinder/audio/msw/DeviceManagerWasapi.h"
#include "cinder/audio/msw/MswUtil.h"
#include "cinder/CinderAssert.h"
#include "cinder/Log.h"
#include "cinder/msw/CinderMsw.h"
#include "cinder/app/App.h" // For dispatching device activated / deactivated signals. TODO: remove once those are formalized

#include <initguid.h> // must be included before mmdeviceapi.h for the pkey defines to be properly instantiated. Both must be first included from a translation unit.
#include <mmdeviceapi.h>
#include <Functiondiscoverykeys_devpkey.h>
#include <Audioclient.h>

#define ASSERT_HR_OK( hr ) CI_ASSERT_MSG( hr == S_OK, hresultToString( hr ) )

using namespace std;

namespace cinder { namespace audio { namespace msw {

struct DeviceManagerWasapi::Impl : public ::IMMNotificationClient {
	Impl( DeviceManagerWasapi *parent )
		: mParent( parent )
	{}

	const DeviceRef& getDevice( const std::wstring &enpointId );

	// IMMNotificationClient methods
	STDMETHOD_(ULONG, AddRef)();
	STDMETHOD_(ULONG, Release)();
	STDMETHOD(QueryInterface)(REFIID iid, void** object);
	STDMETHOD(OnDeviceStateChanged)(LPCWSTR device_id, DWORD new_state);
	STDMETHOD(OnDefaultDeviceChanged)(EDataFlow flow, ERole role, LPCWSTR new_default_device_id);
	STDMETHOD(OnDeviceAdded)(LPCWSTR device_id);
	STDMETHOD(OnDeviceRemoved)(LPCWSTR device_id);
	STDMETHOD(OnPropertyValueChanged)(LPCWSTR device_id, const PROPERTYKEY key);

	DeviceManagerWasapi*							mParent = nullptr;
	ci::msw::ManagedComPtr<::IMMDeviceEnumerator>	mIMMDeviceEnumerator;
};

namespace {

struct ScopedPropVariant {
	::PROPVARIANT value;

	ScopedPropVariant()
	{
		::PropVariantInit( &value );
	}
	~ScopedPropVariant()
	{
		::PropVariantClear( &value );
	}

	ScopedPropVariant( const ScopedPropVariant & ) = delete;
	ScopedPropVariant& operator=( const ScopedPropVariant & ) = delete;
};

const char*	deviceStateToStr( DWORD state )
{
	switch( state ) {
		case DEVICE_STATE_ACTIVE:		return "ACTIVE";
		case DEVICE_STATE_DISABLED:		return "DISABLED";
		case DEVICE_STATE_NOTPRESENT:	return "NOTPRESENT";
		case DEVICE_STATE_UNPLUGGED:	return "UNPLUGGED";
		default:						break;
	}

	return "(unknown)";
}

const char*	deviceFlowToStr( EDataFlow flow )
{
	switch( flow ) {
		case eRender:		return "eRender";
		case eCapture:		return "eCapture";
		default:			break;
	}

	return "(unknown)";
}

const char*	deviceRoloToStr( ERole role )
{
	switch( role ) {
		case eConsole:			return "eConsole";
		case eMultimedia:		return "eMultimedia";
		case eCommunications:	return "eCommunications";
		default:				break;
	}

	return "(unknown)";
}

} // anonymouse namespace

// ----------------------------------------------------------------------------------------------------
// DeviceManagerWasapi Public
// ----------------------------------------------------------------------------------------------------

DeviceManagerWasapi::DeviceManagerWasapi()
	: mImpl( new Impl( this ) )
{
	ci::msw::initializeCom();

	::IMMDeviceEnumerator *enumerator = nullptr;
	HRESULT hr = ::CoCreateInstance( __uuidof( ::MMDeviceEnumerator ), NULL, CLSCTX_ALL, __uuidof( ::IMMDeviceEnumerator ), (void**)&enumerator );
	if( FAILED( hr ) || ! enumerator ) {
		CI_LOG_E( "Failed to create IMMDeviceEnumerator: " << hresultToString( hr ) );
		return;
	}
	mImpl->mIMMDeviceEnumerator = ci::msw::makeComUnique( enumerator );	// TODO: use throughout

	hr = mImpl->mIMMDeviceEnumerator->RegisterEndpointNotificationCallback( mImpl.get() );
	if( FAILED( hr ) )
		CI_LOG_W( "Failed to register endpoint notification callback: " << hresultToString( hr ) );
}

DeviceManagerWasapi::~DeviceManagerWasapi()
{
	if( mImpl && mImpl->mIMMDeviceEnumerator )
		mImpl->mIMMDeviceEnumerator->UnregisterEndpointNotificationCallback( mImpl.get() );
}

DeviceRef DeviceManagerWasapi::getDefaultOutput()
{
	::IMMDeviceEnumerator *enumerator = nullptr;
	HRESULT hr = ::CoCreateInstance( __uuidof( ::MMDeviceEnumerator ), NULL, CLSCTX_ALL, __uuidof( ::IMMDeviceEnumerator ), (void**)&enumerator );
	if( FAILED( hr ) || ! enumerator )
		return nullptr;
	auto enumeratorPtr = ci::msw::makeComUnique( enumerator );

	::IMMDevice *device = nullptr;
	hr = enumerator->GetDefaultAudioEndpoint( eRender, eConsole, &device );
	if( FAILED( hr ) || ! device )
		return nullptr; // no device available

	auto devicePtr = ci::msw::makeComUnique( device );

	::LPWSTR idStrRaw = nullptr;
	hr = device->GetId( &idStrRaw );
	if( FAILED( hr ) || ! idStrRaw )
		return nullptr;
	unique_ptr<WCHAR, decltype( &::CoTaskMemFree )> idStr( idStrRaw, &::CoTaskMemFree );

	string key( ci::msw::toUtf8String( idStr.get() ) );
	return findDeviceByKey( key );
}

DeviceRef DeviceManagerWasapi::getDefaultInput()
{
	::IMMDeviceEnumerator *enumerator = nullptr;
	HRESULT hr = ::CoCreateInstance( __uuidof( ::MMDeviceEnumerator ), NULL, CLSCTX_ALL, __uuidof( ::IMMDeviceEnumerator ), (void**)&enumerator );
	if( FAILED( hr ) || ! enumerator )
		return nullptr;
	auto enumeratorPtr = ci::msw::makeComUnique( enumerator );

	::IMMDevice *device = nullptr;
	hr = enumerator->GetDefaultAudioEndpoint( eCapture, eConsole, &device );
	if( FAILED( hr ) || ! device )
		return nullptr; // no device available

	auto devicePtr = ci::msw::makeComUnique( device );

	::LPWSTR idStrRaw = nullptr;
	hr = device->GetId( &idStrRaw );
	if( FAILED( hr ) || ! idStrRaw )
		return nullptr;
	unique_ptr<WCHAR, decltype( &::CoTaskMemFree )> idStr( idStrRaw, &::CoTaskMemFree );

	string key( ci::msw::toUtf8String( idStr.get() ) );
	return findDeviceByKey( key );
}

const std::vector<DeviceRef>& DeviceManagerWasapi::getDevices()
{
	if( mDevices.empty() ) {
		rebuildDeviceInfoSet();
	}
	return mDevices;
}

std::string DeviceManagerWasapi::getName( const DeviceRef &device )
{
	return getDeviceInfo( device ).mName;
}

size_t DeviceManagerWasapi::getNumInputChannels( const DeviceRef &device )
{
	auto& devInfo = getDeviceInfo( device );
	if( devInfo.mUsage != DeviceInfo::Usage::INPUT )
		return 0;

	return devInfo.mNumChannels;
}

size_t DeviceManagerWasapi::getNumOutputChannels( const DeviceRef &device )
{
	auto& devInfo = getDeviceInfo( device );
	if( devInfo.mUsage != DeviceInfo::Usage::OUTPUT )
		return 0;	

	return devInfo.mNumChannels;
}

size_t DeviceManagerWasapi::getSampleRate( const DeviceRef &device )
{
	return getDeviceInfo( device ).mSampleRate;
}

size_t DeviceManagerWasapi::getFramesPerBlock( const DeviceRef &device )
{
	size_t frames = getDeviceInfo( device ).mFramesPerBlock;
	//return getDeviceInfo( device ).mFramesPerBlock;
	return frames;
}

// TODO: it is really only possible to change the devices samplerate in exclusive mode
// - but this is a kludge to allow context's other samplerates / block sizes until Context handles it.
void DeviceManagerWasapi::setSampleRate( const DeviceRef &device, size_t sampleRate )
{
	getDeviceInfo( device ).mSampleRate = sampleRate;

	// emitParamsWillDidChange() will be called by Device::updatFormat() next
}

void DeviceManagerWasapi::setFramesPerBlock( const DeviceRef &device, size_t framesPerBlock )
{
	// TODO: this is a bit of a kludge - we can't check if this value will actually be accepted by the IAudioClient until
	// Initialize() is called on it followed by GetBufferSize().
	// - so for now OutputDeviceNode / InputDeviceNode will later try this value, and update it as necessary
	// - later this should be done more in sync.
	getDeviceInfo( device ).mFramesPerBlock = framesPerBlock;

	// emitParamsWillDidChange() will be called by Device::updatFormat() next
}

shared_ptr<::IMMDevice> DeviceManagerWasapi::getIMMDevice( const DeviceRef &device )
{
	::IMMDeviceEnumerator *enumerator = nullptr;
	HRESULT hr = ::CoCreateInstance( __uuidof( ::MMDeviceEnumerator ), NULL, CLSCTX_ALL, __uuidof( ::IMMDeviceEnumerator ), (void**)&enumerator );
	if( FAILED( hr ) || ! enumerator )
		return nullptr;
	auto enumeratorPtr = ci::msw::makeComUnique( enumerator );

	::IMMDevice *deviceImm = nullptr;
	const wstring &endpointId = getDeviceInfo( device ).mEndpointId;
	hr = enumerator->GetDevice( endpointId.c_str(), &deviceImm );
	if( FAILED( hr ) || ! deviceImm )
		return nullptr;

	return ci::msw::makeComShared( deviceImm );
}

// ----------------------------------------------------------------------------------------------------
// DeviceManagerWasapi Private
// ----------------------------------------------------------------------------------------------------

DeviceManagerWasapi::DeviceInfo& DeviceManagerWasapi::getDeviceInfo( const DeviceRef &device )
{
	return mDeviceInfoSet.at( device );
}

void DeviceManagerWasapi::rebuildDeviceInfoSet()
{
	mDevices.clear();
	mDeviceInfoSet.clear();
	parseDevices( DeviceInfo::Usage::INPUT );
	parseDevices( DeviceInfo::Usage::OUTPUT );
}

// This call is performed twice because a separate Device subclass is used for input and output
// and by using eRender / eCapture instead of eAll when enumerating the endpoints, it is easier
// to distinguish between the two.
// TODO: this isn't true any more, at the moment there are no Device subclasses, just DeviceManager subclasses
void DeviceManagerWasapi::parseDevices( DeviceInfo::Usage usage )
{
	::IMMDeviceEnumerator *enumerator = nullptr;
	const ::CLSID CLSID_MMDeviceEnumerator = __uuidof( ::MMDeviceEnumerator );
	const ::IID IID_IMMDeviceEnumerator = __uuidof( ::IMMDeviceEnumerator );
	HRESULT hr = CoCreateInstance( CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, IID_IMMDeviceEnumerator, (void**)&enumerator );
	if( FAILED( hr ) || ! enumerator ) {
		CI_LOG_E( "Failed to create IMMDeviceEnumerator in parseDevices: " << hresultToString( hr ) );
		return;
	}
	auto enumeratorPtr = ci::msw::makeComUnique( enumerator );

	::EDataFlow dataFlow = ( usage == DeviceInfo::Usage::INPUT ? eCapture : eRender );
	::IMMDeviceCollection *devices = nullptr;
	hr = enumerator->EnumAudioEndpoints( dataFlow, DEVICE_STATE_ACTIVE, &devices );
	if( FAILED( hr ) || ! devices ) {
		CI_LOG_E( "EnumAudioEndpoints failed: " << hresultToString( hr ) );
		return;
	}
	auto devicesPtr = ci::msw::makeComUnique( devices );

	UINT numDevices = 0;
	hr = devices->GetCount( &numDevices );
	if( FAILED( hr ) )
		return;

	for( UINT i = 0; i < numDevices; i++ ) {
		DeviceInfo devInfo;
		devInfo.mUsage = usage;

		::IMMDevice *deviceImm = nullptr;
		hr = devices->Item( i, &deviceImm );
		if( FAILED( hr ) || ! deviceImm )
			continue;
		auto devicePtr = ci::msw::makeComUnique( deviceImm );

		::IPropertyStore *properties = nullptr;
		hr = deviceImm->OpenPropertyStore( STGM_READ, &properties );
		if( FAILED( hr ) || ! properties )
			continue;
		auto propertiesPtr = ci::msw::makeComUnique( properties );

		ScopedPropVariant nameVar;
		hr = properties->GetValue( PKEY_Device_FriendlyName, &nameVar.value );
		if( FAILED( hr ) || nameVar.value.vt != VT_LPWSTR || ! nameVar.value.pwszVal )
			continue;
		devInfo.mName = ci::msw::toUtf8String( nameVar.value.pwszVal );

		LPWSTR endpointIdRaw = nullptr;
		hr = deviceImm->GetId( &endpointIdRaw );
		if( FAILED( hr ) || ! endpointIdRaw )
			continue;
		unique_ptr<WCHAR, decltype( &::CoTaskMemFree )> endpointIdPtr( endpointIdRaw, &::CoTaskMemFree );
		devInfo.mEndpointId = wstring( endpointIdPtr.get() );
		devInfo.mKey = ci::msw::toUtf8String( devInfo.mEndpointId );

		DWORD endpointState = 0;
		hr = deviceImm->GetState( &endpointState );
		if( FAILED( hr ) )
			continue;
		devInfo.mState = endpointState;

		ScopedPropVariant formatVar;
		hr = properties->GetValue( PKEY_AudioEngine_DeviceFormat, &formatVar.value );
		if( FAILED( hr ) || formatVar.value.vt != VT_BLOB || ! formatVar.value.blob.pBlobData || formatVar.value.blob.cbSize < sizeof( ::WAVEFORMATEX ) ) {
			CI_LOG_W( "Skipping device '" << devInfo.mName << "' with missing or invalid PKEY_AudioEngine_DeviceFormat." );
			continue;
		}
		::WAVEFORMATEX *format = (::WAVEFORMATEX *)formatVar.value.blob.pBlobData;

		devInfo.mNumChannels = format->nChannels;
		devInfo.mSampleRate = format->nSamplesPerSec;
		if( devInfo.mNumChannels == 0 || devInfo.mSampleRate == 0 )
			continue;

		// activate IAudioClient to get the default device period (for frames-per-block)
		{
			::IAudioClient *audioClient = nullptr;
			hr = deviceImm->Activate( __uuidof( ::IAudioClient ), CLSCTX_ALL, NULL, (void**)&audioClient );
			if( FAILED( hr ) || ! audioClient ) {
				CI_LOG_W( "Failed to activate IAudioClient for device '" << devInfo.mName << "': " << hresultToString( hr ) );
				continue;
			}

			auto audioClientPtr = ci::msw::makeComUnique( audioClient );

			::REFERENCE_TIME defaultDevicePeriod = 0; // engine time, this is for shared mode
			::REFERENCE_TIME minDevicePeriod = 0; // this is for exclusive mode
			hr = audioClient->GetDevicePeriod( &defaultDevicePeriod, &minDevicePeriod );
			if( FAILED( hr ) ) {
				// noticed this once in a blue moon when a device is re-plugged in.
				CI_LOG_W( "IAudioClient::GetDevicePeriod() failed (" << hresultToString( hr ) << ") for "
					<< ( usage == DeviceInfo::Usage::INPUT ? "input" : "output" ) << " Device named: '" << devInfo.mName << "'" );

				devInfo.mFramesPerBlock = 512; // set to a reasonable default for windows.
			}
			else {
				devInfo.mFramesPerBlock = hundredNanoSecondsToFrames( defaultDevicePeriod, devInfo.mSampleRate );
			}
		}

		DeviceRef addedDevice = addDevice( devInfo.mKey );
		auto result = mDeviceInfoSet.insert( make_pair( addedDevice, devInfo ) );
	}
}

// ----------------------------------------------------------------------------------------------------
// DeviceManagerWasapi::Impl
// ----------------------------------------------------------------------------------------------------

const DeviceRef& DeviceManagerWasapi::Impl::getDevice( const std::wstring &enpointId )
{
	for( const auto &dp : mParent->mDeviceInfoSet ) {
		if( dp.second.mEndpointId == enpointId ) {
			return dp.first;
		}
	}

	static DeviceRef sNullDevice;
	return sNullDevice;
}

// ----------------------------------------------------------------------------------------------------
// DeviceManagerWasapi::Impl IMMNotificationClient implementation
// ----------------------------------------------------------------------------------------------------

// Implementation of IUnknown is trivial in this case.
// See msdn.microsoft.com/en-us/library/windows/desktop/dd371403(v=vs.85).aspx

ULONG DeviceManagerWasapi::Impl::AddRef()
{
	CI_ASSERT_NOT_REACHABLE();
	return 1;
}

ULONG DeviceManagerWasapi::Impl::Release()
{
	CI_ASSERT_NOT_REACHABLE();
	return 1;
}

HRESULT DeviceManagerWasapi::Impl::QueryInterface( REFIID iid, void** object )
{
	CI_ASSERT_NOT_REACHABLE();
	if( iid == IID_IUnknown || iid == __uuidof( IMMNotificationClient ) ) {
		*object = static_cast <IMMNotificationClient*>( this );
	}
	else {
		return E_NOINTERFACE;
	}
	return S_OK;
}

STDMETHODIMP DeviceManagerWasapi::Impl::OnDeviceStateChanged( LPCWSTR device_id, DWORD new_state )
{
	std::string stateStr = deviceStateToStr( new_state );

	auto device = getDevice( device_id );
	if( ! device ) {
		// device may not be present if it was unplugged or disabled
		CI_LOG_I( "device with id not present, rebuilding device set.." );
		mParent->rebuildDeviceInfoSet();
	}

	device = getDevice( device_id );
	string devName = ( (bool)device ? device->getName() : "(???)" );
	CI_LOG_I( "State changed to " << stateStr << " for device: " << devName );

	return S_OK;
}

HRESULT DeviceManagerWasapi::Impl::OnDefaultDeviceChanged( EDataFlow flow, ERole role, LPCWSTR new_default_device_id )
{
#if 0
	auto devName = getDevice( new_default_device_id )->getName();
	
	CI_LOG_I( "device name: " << devName << ", flow: " << deviceFlowToStr( flow ) << ", role: " << deviceRoloToStr( role ) );

	if( new_default_device_id == NULL ) {
		// The user has removed or disabled the default device for our
		// particular role, and no other device is available to take that role.
		CI_LOG_E( "All devices are disabled." );
		return E_FAIL;
	}

	// TODO: if playing with a default device and user changes it, update to new default
	if( flow == eRender && role == device_role_ ) {
		// Initiate a stream switch if not already initiated by signaling the
		// stream-switch event to inform the render thread that it is OK to
		// re-initialize the active audio renderer. All the action takes place
		// on the WASAPI render thread.
		if( ! restart_rendering_mode_ ) {
			restart_rendering_mode_ = true;
			SetEvent( stream_switch_event_.Get() );
		}
	}
#endif
	return S_OK;
}

HRESULT DeviceManagerWasapi::Impl::OnDeviceAdded( LPCWSTR device_id )
{
	auto device = getDevice( device_id );
	string devName = device ? device->getName() : "(unknown)";
	CI_LOG_I( "device name: " << devName );
	return S_OK;
}

HRESULT DeviceManagerWasapi::Impl::OnDeviceRemoved( LPCWSTR device_id )
{
	auto device = getDevice( device_id );
	string devName = device ? device->getName() : "(unknown)";
	CI_LOG_I( "device name: " << devName );
	return S_OK;
}

HRESULT DeviceManagerWasapi::Impl::OnPropertyValueChanged( LPCWSTR device_id, const PROPERTYKEY key )
{
	//auto devName = getDevice( device_id )->getName();
	//CI_LOG_I( "device name: " << devName );
	return S_OK;
}

} } } // namespace cinder::audio::msw

#endif // ( _WIN32_WINNT >= _WIN32_WINNT_VISTA )
