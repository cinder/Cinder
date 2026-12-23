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

#include "cinder/audio/cocoa/ContextAudioUnit.h"
#include "cinder/audio/cocoa/CinderCoreAudio.h"
#include "cinder/audio/Exception.h"
#include "cinder/CinderAssert.h"
#include "cinder/Utilities.h"
#include "cinder/Log.h"

#include <cmath>

#if defined( CINDER_MAC )
	#include "cinder/audio/cocoa/DeviceManagerCoreAudio.h"
#else
	#include "cinder/audio/cocoa/DeviceManagerAudioSession.h"
#endif

using namespace std;

namespace cinder { namespace audio { namespace cocoa {

enum DeviceBus { OUTPUT = 0, INPUT = 1 };

namespace {

template<typename PropT>
void setAudioUnitPropertyOrThrow( ::AudioUnit audioUnit, ::AudioUnitPropertyID propertyId, const PropT &property, ::AudioUnitScope scope, ::AudioUnitElement bus, const char *label )
{
	OSStatus status = ::AudioUnitSetProperty( audioUnit, propertyId, scope, bus, &property, sizeof( property ) );
	if( status != noErr )
		throw AudioDeviceExc( string( "Failed to set AudioUnit property " ) + label + " (status=" + to_string( status ) + ")." );
}

} // anonymous namespace

// ----------------------------------------------------------------------------------------------------
// MARK: - NodeAudioUnit
// ----------------------------------------------------------------------------------------------------

NodeAudioUnit::~NodeAudioUnit()
{
	if( mAudioUnit && mOwnsAudioUnit ) {
		OSStatus status = ::AudioComponentInstanceDispose( mAudioUnit );
		CI_VERIFY( status == noErr );
	}
}

void NodeAudioUnit::initAu()
{
	OSStatus status = ::AudioUnitInitialize( mAudioUnit );
	CI_VERIFY( status == noErr );
}

void NodeAudioUnit::uninitAu()
{
	OSStatus status = ::AudioUnitUninitialize( mAudioUnit );
	CI_VERIFY( status == noErr );
}

// ----------------------------------------------------------------------------------------------------
// MARK: - OutputDeviceNodeAudioUnit
// ----------------------------------------------------------------------------------------------------

OutputDeviceNodeAudioUnit::OutputDeviceNodeAudioUnit( const DeviceRef &device, const Format &format )
	: OutputDeviceNode( device, format ), mSynchronousIO( false )
{
	findAndCreateAudioComponent( getOutputAudioUnitDesc(), &mAudioUnit );
}

void OutputDeviceNodeAudioUnit::initialize()
{
	mAudioUnitInitialized.store( false, std::memory_order_release );
	mBoundDeviceIncarnation.store( 0, std::memory_order_release );
	mRenderData.node = this;
	mRenderData.context = dynamic_cast<ContextAudioUnit *>( getContext().get() );

	DeviceRef device = getDevice();
	if( ! device )
		return;

#if defined( CINDER_MAC )
	auto manager = dynamic_pointer_cast<DeviceManagerCoreAudio>( Context::getDeviceManagerShared() );
	CI_ASSERT( manager );
	if( ! manager || ! manager->isDeviceActive( device ) )
		return;
#endif

	const size_t sampleRate = getOutputSampleRate();
	const size_t framesPerBlock = getOutputFramesPerBlock();
	const size_t numChannels = getNumChannels();
#if defined( CINDER_MAC )
	if( sampleRate == 0 || framesPerBlock == 0 || numChannels == 0 )
		return;
#else
	(void)framesPerBlock;
	if( sampleRate == 0 || numChannels == 0 )
		return;
#endif

	UInt32 enableOutput = 1;
	setAudioUnitPropertyOrThrow( mAudioUnit, kAudioOutputUnitProperty_EnableIO, enableOutput, kAudioUnitScope_Output, DeviceBus::OUTPUT, "EnableIO(output)" );

	UInt32 enableInput = mSynchronousIO;
	setAudioUnitPropertyOrThrow( mAudioUnit, kAudioOutputUnitProperty_EnableIO, enableInput, kAudioUnitScope_Input, DeviceBus::INPUT, "EnableIO(input)" );

#if defined( CINDER_MAC )
	uint64_t boundIncarnation = 0;
	manager->setCurrentOutputDevice( device, mAudioUnit, &boundIncarnation );
#endif

	::AudioStreamBasicDescription asbd = createFloatAsbd( sampleRate, numChannels );
	setAudioUnitPropertyOrThrow( mAudioUnit, kAudioUnitProperty_StreamFormat, asbd, kAudioUnitScope_Input, DeviceBus::OUTPUT, "StreamFormat(output)" );

	if( enableInput )
		setAudioUnitPropertyOrThrow( mAudioUnit, kAudioUnitProperty_StreamFormat, asbd, kAudioUnitScope_Output, DeviceBus::INPUT, "StreamFormat(input)" );

	::AURenderCallbackStruct callbackStruct { OutputDeviceNodeAudioUnit::renderCallback, &mRenderData };
	setAudioUnitPropertyOrThrow( mAudioUnit, kAudioUnitProperty_SetRenderCallback, callbackStruct, kAudioUnitScope_Input, DeviceBus::OUTPUT, "SetRenderCallback" );

	OSStatus status = ::AudioUnitInitialize( mAudioUnit );
	if( status != noErr )
		throw AudioDeviceExc( string( "AudioUnitInitialize failed for output device '" ) + device->getName() + "' (status=" + to_string( status ) + ")." );

#if defined( CINDER_MAC )
	mBoundDeviceIncarnation.store( boundIncarnation, std::memory_order_release );
#endif
	mAudioUnitInitialized.store( true, std::memory_order_release );
}

void OutputDeviceNodeAudioUnit::uninitialize()
{
	mBoundDeviceIncarnation.store( 0, std::memory_order_release );
	if( auto syncIn = mSyncInputNode.lock() ) {
		mSyncInputNode.reset();
		if( auto ctx = getContext() )
			ctx->uninitializeNode( syncIn );
	}
	if( mAudioUnitInitialized.exchange( false, std::memory_order_acq_rel ) && mAudioUnit ) {
		OSStatus status = ::AudioUnitUninitialize( mAudioUnit );
		if( status != noErr )
			CI_LOG_W( "AudioUnitUninitialize failed for output (status=" << status << ")" );
	}
}

bool OutputDeviceNodeAudioUnit::isDeviceClientHealthy() const
{
	DeviceRef dev = getDevice();
	if( ! dev || ! isInitialized() || ! mAudioUnitInitialized.load( std::memory_order_acquire ) )
		return false;

#if defined( CINDER_MAC )
	auto mgr = dynamic_pointer_cast<DeviceManagerCoreAudio>( Context::getDeviceManagerShared() );
	const uint64_t boundInc = mBoundDeviceIncarnation.load( std::memory_order_acquire );
	if( mgr && ( boundInc == 0 || ! mgr->isDeviceIncarnationCurrent( dev, boundInc ) ) )
		return false;
#endif
	return true;
}

void OutputDeviceNodeAudioUnit::enableProcessing()
{
	if( ! mAudioUnitInitialized.load( std::memory_order_acquire ) || ! mAudioUnit || ! getDevice() ) {
		markPendingResume();
		clearEnabledState();
		return;
	}

	OSStatus status = ::AudioOutputUnitStart( mAudioUnit );
	if( status != noErr ) {
		CI_LOG_W( "AudioOutputUnitStart failed for output (status=" << status << ")" );
		markPendingResume();
		clearEnabledState();
	}
}

void OutputDeviceNodeAudioUnit::disableProcessing()
{
	if( mAudioUnit ) {
		OSStatus status = ::AudioOutputUnitStop( mAudioUnit );
		if( status != noErr )
			CI_LOG_W( "AudioOutputUnitStop failed for output (status=" << status << ")" );
	}
}

OSStatus OutputDeviceNodeAudioUnit::renderCallback( void *data, ::AudioUnitRenderActionFlags *flags, const ::AudioTimeStamp *timeStamp, UInt32 busNumber, UInt32 numFrames, ::AudioBufferList *bufferList )
{
	RenderData *renderData = static_cast<NodeAudioUnit::RenderData *>( data );

	auto ctx = renderData->node->getContext();
	if( ! ctx ) {
		zeroBufferList( bufferList );
		return noErr;
	}

	lock_guard<mutex> lock( ctx->getMutex() );

	// verify associated context still exists, which may not be true if we blocked in ~Context() and were then deallocated.
	ctx = renderData->node->getContext();
	if( ! ctx ) {
		zeroBufferList( bufferList );
		return noErr;
	}

	OutputDeviceNodeAudioUnit *outputDeviceNode = static_cast<OutputDeviceNodeAudioUnit *>( renderData->node );
	Buffer *internalBuffer = outputDeviceNode->getInternalBuffer();
	if( ! internalBuffer || internalBuffer->getNumFrames() == 0 ) {
		zeroBufferList( bufferList );
		return noErr;
	}

	const size_t blockFrames = internalBuffer->getNumFrames();
	if( bufferList->mNumberBuffers != internalBuffer->getNumChannels() ) {
		zeroBufferList( bufferList );
		return noErr;
	}

	renderData->context->setCurrentTimeStamp( timeStamp );

	for( size_t startFrame = 0; startFrame < numFrames; startFrame += blockFrames ) {
		const size_t framesThisIter = std::min<size_t>( numFrames - startFrame, blockFrames );
		internalBuffer->zero();

		ctx->preProcess();
		outputDeviceNode->pullInputs( internalBuffer );

		// if clip detection is enabled and buffer clipped, silence it
		if( outputDeviceNode->checkNotClipping() )
			zeroBufferList( bufferList, startFrame, framesThisIter );
		else
			copyToBufferList( bufferList, internalBuffer, startFrame, framesThisIter );

		ctx->postProcess();
	}

	return noErr;
}

// ----------------------------------------------------------------------------------------------------
// MARK: - InputDeviceNodeAudioUnit
// ----------------------------------------------------------------------------------------------------

InputDeviceNodeAudioUnit::InputDeviceNodeAudioUnit( const DeviceRef &device, const Format &format )
	: InputDeviceNode( device, format ), mSynchronousIO( false )
{
}

InputDeviceNodeAudioUnit::~InputDeviceNodeAudioUnit()
{
	// Stop and dispose any running capture AudioUnit before derived members (mBufferList, mConverter, mRingBuffer) are destroyed.
	uninitialize();
}

void InputDeviceNodeAudioUnit::initialize()
{
	mAudioUnitInitialized.store( false, std::memory_order_release );
	mBoundDeviceIncarnation.store( 0, std::memory_order_release );
	mRenderData.node = this;
	mRenderData.context = dynamic_cast<ContextAudioUnit *>( getContext().get() );
	auto device = getDevice();
	if( ! device )
		return;

#if defined( CINDER_MAC )
	auto manager = dynamic_pointer_cast<DeviceManagerCoreAudio>( Context::getDeviceManagerShared() );
	CI_ASSERT( manager );
	if( ! manager || ! manager->isDeviceActive( device ) )
		return;
#endif

	// see if synchronous I/O is possible by looking at the OutputDeviceNode
	auto outputDeviceNodeAu = dynamic_pointer_cast<OutputDeviceNodeAudioUnit>( getContext()->getOutput() );
	if( ! outputDeviceNodeAu )
		return;

	size_t framesPerBlock = outputDeviceNodeAu->getOutputFramesPerBlock();
	size_t sampleRate = outputDeviceNodeAu->getOutputSampleRate();
	size_t numChannels = getNumChannels();
	if( framesPerBlock == 0 || sampleRate == 0 || numChannels == 0 )
		return;

	if( device == outputDeviceNodeAu->getDevice() && numChannels == outputDeviceNodeAu->getNumChannels() ) {
		if( mAudioUnit && mOwnsAudioUnit ) {
			::AudioOutputUnitStop( mAudioUnit );
			::AudioUnitUninitialize( mAudioUnit );
			::AudioComponentInstanceDispose( mAudioUnit );
			mAudioUnit = nullptr;
		}
		mSynchronousIO = true;
		mAudioUnit = outputDeviceNodeAu->getAudioUnit();
		mOwnsAudioUnit = false;
		mSyncOutputNode = outputDeviceNodeAu;
	}
	else {
		// stop and dispose any previously owned AudioUnit so device switches don't leak instances or carry stale config
		if( mAudioUnit && mOwnsAudioUnit ) {
			::AudioOutputUnitStop( mAudioUnit );
			::AudioUnitUninitialize( mAudioUnit );
			::AudioComponentInstanceDispose( mAudioUnit );
			mAudioUnit = nullptr;
		}
		mSyncOutputNode.reset();
		findAndCreateAudioComponent( getOutputAudioUnitDesc(), &mAudioUnit );

		mSynchronousIO = false;
		mOwnsAudioUnit = true;
	}

	::AudioStreamBasicDescription asbd = createFloatAsbd( sampleRate, numChannels );

	if( mSynchronousIO ) {
		// OutputDeviceNodeAudioUnit is expected to initialize the AudioUnit, since it is pulling to here. But make sure input is enabled.
		// TODO: this path can surely be optimized to not require line out being initialized twice
		bool outputWasInitialized = outputDeviceNodeAu->isInitialized();
		bool outputWasEnabled = outputDeviceNodeAu->isEnabled();
		if( outputWasInitialized ) {
			outputDeviceNodeAu->disable();
			outputDeviceNodeAu->uninitialize();
		}

		// Set mSynchronousIO after uninitialize() because uninitializing an older sync input clears it.
		outputDeviceNodeAu->mSynchronousIO = true;
		mInputBufferCapacity = framesPerBlock;
		mBufferList = createNonInterleavedBufferList( framesPerBlock, numChannels );

		if( outputWasInitialized )
			outputDeviceNodeAu->initialize();

		if( outputWasEnabled )
			outputDeviceNodeAu->enable();

#if defined( CINDER_MAC )
		// Drop any stale listener from a previously used separate input device; output manages the shared device listener.
		manager->clearCurrentInputDevice();
#endif
		// In sync mode, actual AU readiness is queried live from mSyncOutputNode because Context::initRecursisve()
		// initializes upstream inputs before the output node. Register back-pointer so equal-format setOutput() uninitializes us.
		outputDeviceNodeAu->mSyncInputNode = dynamic_pointer_cast<InputDeviceNodeAudioUnit>( weak_from_this().lock() );
		mAudioUnitInitialized.store( true, std::memory_order_release );
	}
	else {
		mConverter.reset();
#if ! defined( CINDER_MAC )
		auto deviceFormat = Device::Format();
		bool deviceFormatNeedsUpdate = false;

		if( device->getSampleRate() != sampleRate ) {
			deviceFormatNeedsUpdate = true;
			deviceFormat.sampleRate( sampleRate );
		}
		if( device->getFramesPerBlock() != framesPerBlock ) {
			deviceFormatNeedsUpdate = true;
			deviceFormat.framesPerBlock( framesPerBlock );
		}
		if( deviceFormatNeedsUpdate )
			device->updateFormat( deviceFormat );
#endif
		// On macOS, avoid calling device->updateFormat() inside initialize() because it synchronously emits
		// ParamsWillChange and re-enters graph teardown; instead convert when the input hardware rate differs.
		const size_t deviceFramesPerBlock = device->getFramesPerBlock();
		const size_t inputMaxFrames = std::max<size_t>( framesPerBlock, deviceFramesPerBlock );
		mInputBufferCapacity = inputMaxFrames;

		const size_t deviceSampleRate = device->getSampleRate();
		if( deviceSampleRate > 0 && deviceSampleRate != sampleRate ) {
			mConverter = audio::dsp::Converter::create( deviceSampleRate, sampleRate, numChannels, numChannels, inputMaxFrames );
			mReadBuffer.setSize( inputMaxFrames, numChannels );
			mConvertedReadBuffer.setSize( mConverter->getDestMaxFramesPerBlock(), numChannels );
			const size_t producerMaxFrames = mConverter->getDestMaxFramesPerBlock();
			const size_t paddedFrames = static_cast<size_t>( std::ceil( static_cast<double>( std::max<size_t>( framesPerBlock, producerMaxFrames ) ) * static_cast<double>( getRingBufferPaddingFactor() ) ) );
			const size_t ringFrames = std::max<size_t>( paddedFrames, framesPerBlock + producerMaxFrames );
			mRingBuffers.clear();
			mRingBuffers.reserve( numChannels );
			for( size_t ch = 0; ch < numChannels; ch++ )
				mRingBuffers.emplace_back( ringFrames );

			asbd = createFloatAsbd( deviceSampleRate, numChannels );

			// the AudioBufferList just points at the ReadBuffer to avoid an extra copy
			mBufferList = createNonInterleavedBufferListShallow( numChannels );
			for( size_t ch = 0; ch < numChannels; ch++ ) {
				::AudioBuffer *buffer = &mBufferList->mBuffers[ch];
				buffer->mNumberChannels = 1;
				buffer->mDataByteSize = static_cast<UInt32>( inputMaxFrames * sizeof( float ) );
				buffer->mData = mReadBuffer.getChannel( ch );
			}
		}
		else {
			mBufferList = createNonInterleavedBufferList( inputMaxFrames, numChannels );
			const size_t paddedFrames = static_cast<size_t>( std::ceil( static_cast<double>( inputMaxFrames ) * static_cast<double>( getRingBufferPaddingFactor() ) ) );
			const size_t ringFrames = std::max<size_t>( paddedFrames, framesPerBlock + inputMaxFrames );
			mRingBuffers.clear();
			mRingBuffers.reserve( numChannels );
			for( size_t ch = 0; ch < numChannels; ch++ )
				mRingBuffers.emplace_back( ringFrames );
		}

		UInt32 enableInput = 1;
		setAudioUnitPropertyOrThrow( mAudioUnit, kAudioOutputUnitProperty_EnableIO, enableInput, kAudioUnitScope_Input, DeviceBus::INPUT, "EnableIO(input)" );

		UInt32 enableOutput = 0;
		setAudioUnitPropertyOrThrow( mAudioUnit, kAudioOutputUnitProperty_EnableIO, enableOutput, kAudioUnitScope_Output, DeviceBus::OUTPUT, "EnableIO(output)" );

#if defined( CINDER_MAC )
		uint64_t boundIncarnation = 0;
		manager->setCurrentInputDevice( device, mAudioUnit, &boundIncarnation );
#endif

		setAudioUnitPropertyOrThrow( mAudioUnit, kAudioUnitProperty_StreamFormat, asbd, kAudioUnitScope_Output, DeviceBus::INPUT, "StreamFormat(input)" );

		::AURenderCallbackStruct callbackStruct = { InputDeviceNodeAudioUnit::inputCallback, &mRenderData };
		setAudioUnitPropertyOrThrow( mAudioUnit, kAudioOutputUnitProperty_SetInputCallback, callbackStruct, kAudioUnitScope_Global, DeviceBus::INPUT, "SetInputCallback" );

		OSStatus status = ::AudioUnitInitialize( mAudioUnit );
		if( status != noErr )
			throw AudioDeviceExc( string( "AudioUnitInitialize failed for input device '" ) + device->getName() + "' (status=" + to_string( status ) + ")." );

#if defined( CINDER_MAC )
		mBoundDeviceIncarnation.store( boundIncarnation, std::memory_order_release );
#endif
		mAudioUnitInitialized.store( true, std::memory_order_release );

		// If the graph was torn down and rebuilt (e.g. output device/format change) while this manually-enabled
		// input stayed logically enabled, restart the newly created capture AudioUnit.
		if( isEnabled() )
			enableProcessing();
	}
}

void InputDeviceNodeAudioUnit::uninitialize()
{
	mBoundDeviceIncarnation.store( 0, std::memory_order_release );
	const bool wasInitialized = mAudioUnitInitialized.exchange( false, std::memory_order_acq_rel );
	if( mSynchronousIO ) {
		if( auto outputDeviceNodeAu = mSyncOutputNode.lock() ) {
			if( outputDeviceNodeAu->getAudioUnit() == mAudioUnit )
				outputDeviceNodeAu->mSynchronousIO = false;
		}
		else if( auto ctx = getContext() ) {
			if( auto outputDeviceNodeAu = dynamic_pointer_cast<OutputDeviceNodeAudioUnit>( ctx->getOutputSnapshot() ) ) {
				if( outputDeviceNodeAu->getAudioUnit() == mAudioUnit )
					outputDeviceNodeAu->mSynchronousIO = false;
			}
		}
		mSyncOutputNode.reset();
		mAudioUnit = nullptr;
		mSynchronousIO = false;
	}
	else if( mAudioUnit ) {
		// Always stop before uninitializing/disposing because manually-enabled inputs may still be running.
		::AudioOutputUnitStop( mAudioUnit );
		if( wasInitialized ) {
			OSStatus status = ::AudioUnitUninitialize( mAudioUnit );
			if( status != noErr )
				CI_LOG_W( "AudioUnitUninitialize failed for input (status=" << status << ")" );
		}
		if( mOwnsAudioUnit ) {
			::AudioComponentInstanceDispose( mAudioUnit );
			mAudioUnit = nullptr;
		}
	}
	mInputBufferCapacity = 0;
	mConverter.reset();
}

bool InputDeviceNodeAudioUnit::isDeviceClientHealthy() const
{
	DeviceRef dev = getDevice();
	if( ! dev || ! isInitialized() )
		return false;

	if( mSynchronousIO ) {
		auto out = mSyncOutputNode.lock();
		auto ctx = getContext();
		if( ! out || ! ctx || ctx->getOutputSnapshot() != out || out->getAudioUnit() != mAudioUnit )
			return false;
		return out->isDeviceClientHealthy();
	}

	if( ! mAudioUnitInitialized.load( std::memory_order_acquire ) )
		return false;

#if defined( CINDER_MAC )
	auto mgr = dynamic_pointer_cast<DeviceManagerCoreAudio>( Context::getDeviceManagerShared() );
	const uint64_t boundInc = mBoundDeviceIncarnation.load( std::memory_order_acquire );
	if( mgr && ( boundInc == 0 || ! mgr->isDeviceIncarnationCurrent( dev, boundInc ) ) )
		return false;
#endif
	return true;
}

void InputDeviceNodeAudioUnit::enableProcessing()
{
	if( ! getDevice() ) {
		markPendingResume();
		clearEnabledState();
		return;
	}

	if( mSynchronousIO ) {
		// In sync mode, the owning output AU drives capture and may not have finished initializing yet during initRecursisve().
		if( mSyncOutputNode.expired() ) {
			markPendingResume();
			clearEnabledState();
		}
		return;
	}

	if( ! mAudioUnitInitialized.load( std::memory_order_acquire ) || ! mAudioUnit ) {
		markPendingResume();
		clearEnabledState();
		return;
	}

	OSStatus status = ::AudioOutputUnitStart( mAudioUnit );
	if( status != noErr ) {
		CI_LOG_W( "AudioOutputUnitStart failed for input (status=" << status << ")" );
		markPendingResume();
		clearEnabledState();
	}
}

void InputDeviceNodeAudioUnit::disableProcessing()
{
	if( ! mSynchronousIO && mAudioUnit ) {
		OSStatus status = ::AudioOutputUnitStop( mAudioUnit );
		if( status != noErr )
			CI_LOG_W( "AudioOutputUnitStop failed for input (status=" << status << ")" );
	}
}

void InputDeviceNodeAudioUnit::process( Buffer *buffer )
{
	if( mSynchronousIO ) {
		auto out = mSyncOutputNode.lock();
		auto ctx = getContext();
		if( ! out || ! ctx || ctx->getOutputSnapshot() != out || out->getAudioUnit() != mAudioUnit
			|| ! out->mAudioUnitInitialized.load( std::memory_order_acquire )
			|| ! mBufferList || buffer->getNumFrames() > mInputBufferCapacity ) {
			buffer->zero();
			return;
		}
		mProcessBuffer = buffer;
		::AudioUnitRenderActionFlags flags = 0;
		const ::AudioTimeStamp *timeStamp = mRenderData.context->getCurrentTimeStamp();
		for( UInt32 ch = 0; ch < mBufferList->mNumberBuffers; ch++ )
			mBufferList->mBuffers[ch].mDataByteSize = static_cast<UInt32>( buffer->getNumFrames() * sizeof( float ) );
		OSStatus status = ::AudioUnitRender( mAudioUnit, &flags, timeStamp, DeviceBus::INPUT, (UInt32)buffer->getNumFrames(), mBufferList.get() );
		if( status != noErr ) {
			buffer->zero();
			return;
		}

		copyFromBufferList( buffer, mBufferList.get() );
	}
	else {
		if( ! mAudioUnitInitialized.load( std::memory_order_acquire ) ) {
			buffer->zero();
			return;
		}
		const size_t numChannels = buffer->getNumChannels();
		const size_t numFrames = buffer->getNumFrames();
		if( mRingBuffers.size() != numChannels ) {
			buffer->zero();
			return;
		}
		// Require all channels to have a full block available so planar channel streams never skew across underruns.
		for( size_t ch = 0; ch < numChannels; ch++ ) {
			if( mRingBuffers[ch].getAvailableRead() < numFrames ) {
				buffer->zero();
				markUnderrun();
				return;
			}
		}
		for( size_t ch = 0; ch < numChannels; ch++ )
			mRingBuffers[ch].read( buffer->getChannel( ch ), numFrames );
	}
}

// note: Not all AudioUnitRender status errors are fatal here. For instance, if samplerate just changed we may not be able to pull input just yet, but we will next frame.
OSStatus InputDeviceNodeAudioUnit::inputCallback( void *data, ::AudioUnitRenderActionFlags *flags, const ::AudioTimeStamp *timeStamp, UInt32 bus, UInt32 numFrames, ::AudioBufferList *bufferList )
{
	RenderData *renderData = static_cast<NodeAudioUnit::RenderData *>( data );
	InputDeviceNodeAudioUnit *inputDeviceNode = static_cast<InputDeviceNodeAudioUnit *>( renderData->node );

	// this method is called async by Core Audio, so first check that our Context hasn't already been destroyed.
	if( ! inputDeviceNode->getContext() || ! inputDeviceNode->mAudioUnitInitialized.load( std::memory_order_acquire ) )
		return noErr;

	::AudioBufferList *nodeBufferList = inputDeviceNode->mBufferList.get();
	if( ! nodeBufferList || numFrames == 0 || numFrames > inputDeviceNode->mInputBufferCapacity )
		return kAudioUnitErr_TooManyFramesToProcess;

	const size_t numChannels = nodeBufferList->mNumberBuffers;
	if( inputDeviceNode->mConverter ) {
		// Resize mReadBuffer to the exact callback frame count before rendering so channel offsets match (no realloc since numFrames <= mInputBufferCapacity).
		inputDeviceNode->mReadBuffer.setNumFrames( numFrames );
		for( size_t ch = 0; ch < numChannels; ch++ ) {
			nodeBufferList->mBuffers[ch].mData = inputDeviceNode->mReadBuffer.getChannel( ch );
			nodeBufferList->mBuffers[ch].mDataByteSize = static_cast<UInt32>( numFrames * sizeof( float ) );
		}
	}
	else {
		for( size_t ch = 0; ch < numChannels; ch++ )
			nodeBufferList->mBuffers[ch].mDataByteSize = static_cast<UInt32>( numFrames * sizeof( float ) );
	}

	OSStatus status = ::AudioUnitRender( inputDeviceNode->getAudioUnit(), flags, timeStamp, DeviceBus::INPUT, numFrames, nodeBufferList );
	if( status != noErr )
		return status;

	if( inputDeviceNode->mRingBuffers.size() != numChannels )
		return noErr;

	if( inputDeviceNode->mConverter ) {
		pair<size_t, size_t> count = inputDeviceNode->mConverter->convert( &inputDeviceNode->mReadBuffer, &inputDeviceNode->mConvertedReadBuffer );
		const size_t framesOut = count.second;
		if( framesOut == 0 )
			return noErr;
		for( size_t ch = 0; ch < numChannels; ch++ ) {
			if( inputDeviceNode->mRingBuffers[ch].getAvailableWrite() < framesOut ) {
				inputDeviceNode->markOverrun();
				return noErr;
			}
		}
		for( size_t ch = 0; ch < numChannels; ch++ )
			inputDeviceNode->mRingBuffers[ch].write( inputDeviceNode->mConvertedReadBuffer.getChannel( ch ), framesOut );
	}
	else {
		for( size_t ch = 0; ch < numChannels; ch++ ) {
			if( inputDeviceNode->mRingBuffers[ch].getAvailableWrite() < numFrames ) {
				inputDeviceNode->markOverrun();
				return noErr;
			}
		}
		for( size_t ch = 0; ch < numChannels; ch++ ) {
			float *channel = static_cast<float *>( nodeBufferList->mBuffers[ch].mData );
			inputDeviceNode->mRingBuffers[ch].write( channel, numFrames );
		}
	}

	return noErr;
}

// ----------------------------------------------------------------------------------------------------
// MARK: - EffectAudioUnitNode
// ----------------------------------------------------------------------------------------------------

EffectAudioUnitNode::EffectAudioUnitNode( UInt32 effectSubType, const Format &format )
	: Node( format ), mEffectSubType( effectSubType )
{
}

EffectAudioUnitNode::~EffectAudioUnitNode()
{
}

void EffectAudioUnitNode::initialize()
{
	mRenderData.node = this;
	mRenderData.context = dynamic_cast<ContextAudioUnit *>( getContext().get() );

	::AudioComponentDescription comp{ 0 };
	comp.componentType = kAudioUnitType_Effect;
	comp.componentSubType = mEffectSubType;
	comp.componentManufacturer = kAudioUnitManufacturer_Apple;
	findAndCreateAudioComponent( comp, &mAudioUnit );

	mBufferList = createNonInterleavedBufferList( getFramesPerBlock(), getNumChannels() );

	::AudioStreamBasicDescription asbd = createFloatAsbd( getSampleRate(), getNumChannels() );
	setAudioUnitProperty( mAudioUnit, kAudioUnitProperty_StreamFormat, asbd, kAudioUnitScope_Input, 0 );
	setAudioUnitProperty( mAudioUnit, kAudioUnitProperty_StreamFormat, asbd, kAudioUnitScope_Output, 0 );

	::AURenderCallbackStruct callbackStruct = { EffectAudioUnitNode::renderCallback, &mRenderData };
	setAudioUnitProperty( mAudioUnit, kAudioUnitProperty_SetRenderCallback, callbackStruct, kAudioUnitScope_Input, 0 );

	initAu();
}

void EffectAudioUnitNode::uninitialize()
{
	uninitAu();
}

// TODO: try pointing buffer list at processBuffer instead of copying
void EffectAudioUnitNode::process( Buffer *buffer )
{
	mProcessBuffer = buffer;

	::AudioUnitRenderActionFlags flags = 0;
	const ::AudioTimeStamp *timeStamp = mRenderData.context->getCurrentTimeStamp();
	OSStatus status = ::AudioUnitRender( mAudioUnit, &flags, timeStamp, 0, (UInt32)buffer->getNumFrames(), mBufferList.get() );
	CI_VERIFY( status == noErr );

	copyFromBufferList( buffer, mBufferList.get() );
}

OSStatus EffectAudioUnitNode::renderCallback( void *data, ::AudioUnitRenderActionFlags *flags, const ::AudioTimeStamp *timeStamp, UInt32 busNumber, UInt32 numFrames, ::AudioBufferList *bufferList )
{
	RenderData *renderData = static_cast<NodeAudioUnit::RenderData *>( data );
	EffectAudioUnitNode *effectNode = static_cast<EffectAudioUnitNode *>( renderData->node );

	copyToBufferList( bufferList, effectNode->mProcessBuffer );
	return noErr;
}

void EffectAudioUnitNode::setParameter( ::AudioUnitParameterID paramId, float val )
{
	setAudioUnitParam( mAudioUnit, paramId, val, kAudioUnitScope_Global, 0 );
}

// ----------------------------------------------------------------------------------------------------
// MARK: - ContextAudioUnit
// ----------------------------------------------------------------------------------------------------

OutputDeviceNodeRef ContextAudioUnit::createOutputDeviceNode( const DeviceRef &device, const OutputNode::Format &format )
{
	return makeNode( new OutputDeviceNodeAudioUnit( device, format ) );
}

InputDeviceNodeRef ContextAudioUnit::createInputDeviceNode( const DeviceRef &device, const Node::Format &format )
{
	return makeNode( new InputDeviceNodeAudioUnit( device, format ) );
}

ContextAudioUnit::~ContextAudioUnit()
{
}

} } } // namespace cinder::audio::cocoa
