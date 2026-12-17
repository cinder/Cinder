#include "catch.hpp"
#include "cinder/audio/Buffer.h"
#include "cinder/audio/dsp/Converter.h"
#include "utils.h"

#include <algorithm>
#include <limits>

using namespace ci;
using namespace ci::audio;

TEST_CASE( "audio/Buffer" )
{

SECTION( "size" )
{
	Buffer buffer( 4, 2 );
    REQUIRE( buffer.getSize() == 8 );
}

SECTION( "copy" )
{
	Buffer a( 4, 2 );
	fillRandom( &a );
	Buffer b( a );

	REQUIRE( a.getSize() == b.getSize() );
	REQUIRE( a.getNumFrames() == b.getNumFrames() );
	REQUIRE( a.getNumChannels() == b.getNumChannels() );

	float maxErr = maxError( a, b );
	REQUIRE( maxErr < ACCEPTABLE_FLOAT_ERROR );
}

SECTION( "interleave 3x3" )
{
	BufferInterleavedT<int> interleaved( 3, 3 );
	BufferT<int> nonInterleaved( 3, 3 );

	nonInterleaved[0] = 10;
	nonInterleaved[1] = 11;
	nonInterleaved[2] = 12;
	nonInterleaved[3] = 20;
	nonInterleaved[4] = 21;
	nonInterleaved[5] = 22;
	nonInterleaved[6] = 30;
	nonInterleaved[7] = 31;
	nonInterleaved[8] = 32;

	dsp::interleaveBuffer( &nonInterleaved, &interleaved );

    REQUIRE( interleaved[0] == 10 );
    REQUIRE( interleaved[1] == 20 );
    REQUIRE( interleaved[2] == 30 );
    REQUIRE( interleaved[3] == 11 );
    REQUIRE( interleaved[4] == 21 );
    REQUIRE( interleaved[5] == 31 );
    REQUIRE( interleaved[6] == 12 );
    REQUIRE( interleaved[7] == 22 );
    REQUIRE( interleaved[8] == 32 );

	dsp::deinterleaveBuffer( &interleaved, &nonInterleaved );

	REQUIRE( nonInterleaved[0] == 10 );
    REQUIRE( nonInterleaved[1] == 11 );
    REQUIRE( nonInterleaved[2] == 12 );
    REQUIRE( nonInterleaved[3] == 20 );
    REQUIRE( nonInterleaved[4] == 21 );
    REQUIRE( nonInterleaved[5] == 22 );
    REQUIRE( nonInterleaved[6] == 30 );
    REQUIRE( nonInterleaved[7] == 31 );
    REQUIRE( nonInterleaved[8] == 32 );
}

SECTION( "interleave stereo" )
{
	BufferInterleavedT<int> interleaved( 4, 2 );
	BufferT<int> nonInterleaved( 4, 2 );

	nonInterleaved[0] = 10;
	nonInterleaved[1] = 11;
	nonInterleaved[2] = 12;
	nonInterleaved[3] = 13;
	nonInterleaved[4] = 20;
	nonInterleaved[5] = 21;
	nonInterleaved[6] = 22;
	nonInterleaved[7] = 23;

	dsp::interleaveStereoBuffer( &nonInterleaved, &interleaved );

    REQUIRE( interleaved[0] == 10 );
    REQUIRE( interleaved[1] == 20 );
    REQUIRE( interleaved[2] == 11 );
    REQUIRE( interleaved[3] == 21 );
    REQUIRE( interleaved[4] == 12 );
    REQUIRE( interleaved[5] == 22 );
    REQUIRE( interleaved[6] == 13 );
    REQUIRE( interleaved[7] == 23 );

	dsp::deinterleaveStereoBuffer( &interleaved, &nonInterleaved );

	REQUIRE( nonInterleaved[0] == 10 );
    REQUIRE( nonInterleaved[1] == 11 );
    REQUIRE( nonInterleaved[2] == 12 );
    REQUIRE( nonInterleaved[3] == 13 );
    REQUIRE( nonInterleaved[4] == 20 );
    REQUIRE( nonInterleaved[5] == 21 );
    REQUIRE( nonInterleaved[6] == 22 );
    REQUIRE( nonInterleaved[7] == 23 );
}

SECTION( "mismatched deinterleave stereo" )
{
	BufferInterleavedT<int> interleaved( 4, 2 );
	BufferT<int> nonInterleaved( 3, 2 );

	interleaved[0] = 10;
	interleaved[1] = 20;
	interleaved[2] = 11;
	interleaved[3] = 21;
	interleaved[4] = 12;
	interleaved[5] = 22;
	interleaved[6] = 13;
	interleaved[7] = 23;

	dsp::deinterleaveStereoBuffer( &interleaved, &nonInterleaved );

	REQUIRE( nonInterleaved[0] == 10 );
    REQUIRE( nonInterleaved[1] == 11 );
    REQUIRE( nonInterleaved[2] == 12 );
    REQUIRE( nonInterleaved[3] == 20 );
    REQUIRE( nonInterleaved[4] == 21 );
    REQUIRE( nonInterleaved[5] == 22 );
}

SECTION( "mismatched interleave streo" )
{
	BufferInterleavedT<int> interleaved( 3, 2 );
	BufferT<int> nonInterleaved( 4, 2 );

	nonInterleaved[0] = 10;
	nonInterleaved[1] = 11;
	nonInterleaved[2] = 12;
	nonInterleaved[3] = 13;
	nonInterleaved[4] = 20;
	nonInterleaved[5] = 21;
	nonInterleaved[6] = 22;
	nonInterleaved[7] = 23;

	dsp::interleaveStereoBuffer( &nonInterleaved, &interleaved );

    REQUIRE( interleaved[0] == 10 );
    REQUIRE( interleaved[1] == 20 );
    REQUIRE( interleaved[2] == 11 );
    REQUIRE( interleaved[3] == 21 );
    REQUIRE( interleaved[4] == 12 );
    REQUIRE( interleaved[5] == 22 );
}

SECTION( "convert int24 round trip" )
{
	const float src[] = { 0.0f, 0.5f, -0.5f, 1.0f, -1.0f, 0.123456f, -0.765432f, 1.5f, -1.5f };
	const size_t count = sizeof( src ) / sizeof( src[0] );

	char packed[count * 3];
	float dst[count];

	dsp::convertFloatToInt24( src, packed, count );

	// Independent byte-level checks for 0.0 (00 00 00), +1.0 (FF FF 7F), -1.0 (01 00 80)
	CHECK( (uint8_t)packed[0] == 0x00 );
	CHECK( (uint8_t)packed[1] == 0x00 );
	CHECK( (uint8_t)packed[2] == 0x00 );
	CHECK( (uint8_t)packed[3 * 3 + 0] == 0xFF );
	CHECK( (uint8_t)packed[3 * 3 + 1] == 0xFF );
	CHECK( (uint8_t)packed[3 * 3 + 2] == 0x7F );
	CHECK( (uint8_t)packed[4 * 3 + 0] == 0x01 );
	CHECK( (uint8_t)packed[4 * 3 + 1] == 0x00 );
	CHECK( (uint8_t)packed[4 * 3 + 2] == 0x80 );

	dsp::convertInt24ToFloat( packed, dst, count );

	for( size_t i = 0; i < count; i++ ) {
		float expected = std::max( -1.0f, std::min( 1.0f, src[i] ) );
		CHECK( dst[i] == Approx( expected ).margin( 1e-6 ) );
	}

	// Minimum signed 24-bit value (-8388608 = 00 00 80)
	const char minInt24[3] = { 0x00, 0x00, (char)0x80 };
	float minDecoded = 0.0f;
	dsp::convertInt24ToFloat( minInt24, &minDecoded, 1 );
	CHECK( minDecoded == Approx( -8388608.0f / 8388607.0f ).margin( 1e-6 ) );

	// NaN clamps safely to 0
	const float nanVal = std::numeric_limits<float>::quiet_NaN();
	char nanPacked[3] = { 0x55, 0x55, 0x55 };
	dsp::convertFloatToInt24( &nanVal, nanPacked, 1 );
	CHECK( nanPacked[0] == 0 );
	CHECK( nanPacked[1] == 0 );
	CHECK( nanPacked[2] == 0 );
}

SECTION( "interleave and deinterleave int24" )
{
	const size_t numFramesPerChannel = 6;
	const size_t numCopyFrames = 4;
	const size_t numChannels = 3;

	Buffer src( numFramesPerChannel, numChannels );
	for( size_t ch = 0; ch < numChannels; ch++ ) {
		float *chan = src.getChannel( ch );
		for( size_t i = 0; i < numFramesPerChannel; i++ )
			chan[i] = -0.8f + 0.1f * float( ch * numFramesPerChannel + i );
	}
	// Put exact known endpoints at frame 0 across channels: ch0=+1.0, ch1=-1.0, ch2=0.0
	src.getChannel( 0 )[0] = 1.0f;
	src.getChannel( 1 )[0] = -1.0f;
	src.getChannel( 2 )[0] = 0.0f;

	std::vector<char> interleaved( numCopyFrames * numChannels * 3, 0 );
	dsp::interleaveFloatToInt24( src.getData(), interleaved.data(), numFramesPerChannel, numChannels, numCopyFrames );

	// Verify independent interleaved byte layout for frame 0: [ch0][ch1][ch2]
	CHECK( (uint8_t)interleaved[0] == 0xFF );
	CHECK( (uint8_t)interleaved[1] == 0xFF );
	CHECK( (uint8_t)interleaved[2] == 0x7F );
	CHECK( (uint8_t)interleaved[3] == 0x01 );
	CHECK( (uint8_t)interleaved[4] == 0x00 );
	CHECK( (uint8_t)interleaved[5] == 0x80 );
	CHECK( (uint8_t)interleaved[6] == 0x00 );
	CHECK( (uint8_t)interleaved[7] == 0x00 );
	CHECK( (uint8_t)interleaved[8] == 0x00 );

	Buffer dst( numFramesPerChannel, numChannels );
	dst.zero();
	dsp::deinterleaveInt24ToFloat( interleaved.data(), dst.getData(), numFramesPerChannel, numChannels, numCopyFrames );

	for( size_t ch = 0; ch < numChannels; ch++ ) {
		for( size_t i = 0; i < numCopyFrames; i++ ) {
			float expected = std::max( -1.0f, std::min( 1.0f, src.getChannel( ch )[i] ) );
			CHECK( dst.getChannel( ch )[i] == Approx( expected ).margin( 1e-6 ) );
		}
		for( size_t i = numCopyFrames; i < numFramesPerChannel; i++ )
			CHECK( dst.getChannel( ch )[i] == 0.0f );
	}

	// Independent decode check of min signed 24-bit (00 00 80) on ch 1, frame 0
	const char rawStereo[6] = { 0x00, 0x00, 0x00, 0x00, 0x00, (char)0x80 };
	Buffer stereoDst( 1, 2 );
	dsp::deinterleaveInt24ToFloat( rawStereo, stereoDst.getData(), 1, 2, 1 );
	CHECK( stereoDst.getChannel( 0 )[0] == 0.0f );
	CHECK( stereoDst.getChannel( 1 )[0] == Approx( -8388608.0f / 8388607.0f ).margin( 1e-6 ) );
}

} // "audio/Buffer"
