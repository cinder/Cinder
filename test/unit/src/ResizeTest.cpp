#include "catch.hpp"
#include "cinder/Surface.h"
#include "cinder/ip/Resize.h"

using namespace cinder;

TEST_CASE( "Resize preserves independent color channels", "[ip]" )
{
	for( int height : { 1, 2, 7 } ) {
		for( bool alpha : { false, true } ) {
			CAPTURE( height );
			CAPTURE( alpha );
			Surface8u source( 2, height, alpha );
			for( int y = 0; y < height; ++y )
				for( int x = 0; x < 2; ++x )
					source.setPixel( ivec2( x, y ), ColorA8u( 20, 80, 160, 200 ) );

			auto result = ip::resizeCopy( source, source.getBounds(), ivec2( 4, height * 2 ) );
			for( int y = 0; y < result.getHeight(); ++y ) {
				for( int x = 0; x < result.getWidth(); ++x ) {
					auto pixel = result.getPixel( ivec2( x, y ) );
					REQUIRE( pixel.r == 20 );
					REQUIRE( pixel.g == 80 );
					REQUIRE( pixel.b == 160 );
					if( alpha )
						REQUIRE( pixel.a == 200 );
				}
			}
		}
	}
}

TEST_CASE( "Resize preserves floating point color channels", "[ip]" )
{
	Surface32f source( 2, 1, true );
	for( int x = 0; x < 2; ++x )
		source.setPixel( ivec2( x, 0 ), ColorA( 0.125f, 0.25f, 0.5f, 0.75f ) );

	auto result = ip::resizeCopy( source, source.getBounds(), ivec2( 4, 2 ) );
	for( int y = 0; y < result.getHeight(); ++y ) {
		for( int x = 0; x < result.getWidth(); ++x ) {
			auto pixel = result.getPixel( ivec2( x, y ) );
			REQUIRE( pixel.r == Approx( 0.125f ) );
			REQUIRE( pixel.g == Approx( 0.25f ) );
			REQUIRE( pixel.b == Approx( 0.5f ) );
			REQUIRE( pixel.a == Approx( 0.75f ) );
		}
	}
}

TEST_CASE( "Resize handles weight table rounding at power-of-two boundaries", "[ip]" )
{
	// GitHub #2406: 63 -> 195 crosses the 32.0f binade at dstY = 97 (cen = 31.4999981f)
	{
		Surface8u source( 72, 63, false );
		for( int y = 0; y < source.getHeight(); ++y ) {
			uint8_t v = static_cast<uint8_t>( y * 4 );
			for( int x = 0; x < source.getWidth(); ++x )
				source.setPixel( ivec2( x, y ), ColorA8u( v, 80, 160, 255 ) );
		}

		auto result = ip::resizeCopy( source, source.getBounds(), ivec2( 224, 195 ) );
		REQUIRE( result.getWidth() == 224 );
		REQUIRE( result.getHeight() == 195 );
		auto p = result.getPixel( ivec2( 0, 97 ) );
		REQUIRE( p.r == 31 * 4 );
		REQUIRE( p.g == 80 );
		REQUIRE( p.b == 160 );
	}

	// Deterministic sanitizer-free X-axis spill test: col 97 previously spilled into col 98's slot
	{
		Surface32f source( 63, 72, false );
		for( int y = 0; y < source.getHeight(); ++y )
			for( int x = 0; x < source.getWidth(); ++x )
				source.setPixel( ivec2( x, y ), ColorA( 0.25f, 0.5f, 0.75f, 1.0f ) );

		auto result = ip::resizeCopy( source, source.getBounds(), ivec2( 195, 224 ), FilterGaussian( 1.0f ) );
		for( int x = 0; x < result.getWidth(); ++x ) {
			auto p = result.getPixel( ivec2( x, 0 ) );
			REQUIRE( p.r == Approx( 0.25f ).margin( 1e-4f ) );
			REQUIRE( p.g == Approx( 0.5f ).margin( 1e-4f ) );
			REQUIRE( p.b == Approx( 0.75f ).margin( 1e-4f ) );
		}
	}
}

TEST_CASE( "Resize handles subpixel clipped source area safely", "[ip]" )
{
	Surface8u src( 1, 1, false );
	src.setPixel( ivec2( 0, 0 ), ColorA8u( 42, 84, 126, 255 ) );
	Surface8u dst( 100, 100, false );
	ip::resize( src, src.getBounds(), &dst, Area( -50, 0, 50, 100 ) );
	for( int x = 0; x < 50; ++x ) {
		auto p = dst.getPixel( ivec2( x, 0 ) );
		REQUIRE( p.r == 42 );
		REQUIRE( p.g == 84 );
		REQUIRE( p.b == 126 );
	}
}
