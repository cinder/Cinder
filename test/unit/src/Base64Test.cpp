
#include "catch.hpp"
#include "cinder/Base64.h"
#include "cinder/app/App.h"

using namespace cinder;
using namespace std;

std::string toString( Buffer b )
{
	return string( static_cast<const char *>( b.getData() ), b.getSize() );
}

TEST_CASE("Base64")
{
	SECTION("Carnal Redux")
	{
		REQUIRE( toBase64( "any carnal pleasure." ) == "YW55IGNhcm5hbCBwbGVhc3VyZS4=" );
		REQUIRE( toBase64( "any carnal pleasure" ) == "YW55IGNhcm5hbCBwbGVhc3VyZQ==" );
		REQUIRE( toBase64( "any carnal pleasur" ) == "YW55IGNhcm5hbCBwbGVhc3Vy" );
		REQUIRE( toBase64( "any carnal pleasu" ) == "YW55IGNhcm5hbCBwbGVhc3U=" );
		REQUIRE( toBase64( "any carnal pleas" ) == "YW55IGNhcm5hbCBwbGVhcw==" );
		REQUIRE( toBase64( "any" ) == "YW55" );
		REQUIRE( toBase64( "an" ) == "YW4=" );
		REQUIRE( toBase64( "a" ) == "YQ==" );
		REQUIRE( toBase64( "" ) == "" );
		REQUIRE( "" == toString( fromBase64( "" ) ) );
		REQUIRE( "a" == toString( fromBase64( "YQ==" ) ) );
		REQUIRE( "an" == toString( fromBase64( "YW4=" ) ) );
		REQUIRE( "any" == toString( fromBase64( "YW55" ) ) );
	}
	SECTION("Round trip to/from base64 yields the input.")
	{
		for( int a = 0; a < 1000; ++a ) {
			std::string test;
			for( int t = 0; t < a; ++t )
				test += 'A' + ( t % 26 );

			for( int i = 0; i < 100; ++i ) { // test word wraps
				std::string base64 = toBase64( test, i );
				Buffer b = fromBase64( base64 );
				REQUIRE( toString( b ) == test );
			}
		}
	}
	SECTION("Invalid and out-of-range characters are ignored")
	{
		Buffer brace = fromBase64( "{{{{" );
		REQUIRE( brace.getSize() == 0 );
		REQUIRE( brace.getSize() <= brace.getAllocatedSize() );
		REQUIRE( toString( brace ) == "" );

		Buffer highBytes = fromBase64( std::string( 4, static_cast<char>( 0x80 ) ) );
		REQUIRE( highBytes.getSize() == 0 );
		REQUIRE( highBytes.getSize() <= highBytes.getAllocatedSize() );
		REQUIRE( toString( highBytes ) == "" );

		for( int c = 0; c < 256; ++c ) {
			const bool isBase64 = ( c >= 'A' && c <= 'Z' )
				|| ( c >= 'a' && c <= 'z' )
				|| ( c >= '0' && c <= '9' )
				|| c == '+' || c == '/';
			if( isBase64 )
				continue;

			std::string invalid( 4, static_cast<char>( c ) );
			Buffer b = fromBase64( invalid );
			INFO( "byte value: " << c );
			REQUIRE( b.getSize() == 0 );
			REQUIRE( b.getSize() <= b.getAllocatedSize() );
		}

		REQUIRE( toString( fromBase64( "{Y{Q{={=" ) ) == "a" );
		std::string mixedHigh = std::string( 1, static_cast<char>( 0x80 ) ) + "Y"
			+ std::string( 1, static_cast<char>( 0xff ) ) + "W"
			+ std::string( 1, static_cast<char>( 0x7b ) ) + "55";
		REQUIRE( toString( fromBase64( mixedHigh ) ) == "any" );
	}
	SECTION("Unpadded and non-multiple-of-4 inputs decode within bounds")
	{
		struct Case {
			const char *encoded;
			std::string expected;
		};
		const Case cases[] = {
			{ "A", "" },
			{ "QQ", "A" },
			{ "QUI", "AB" },
			{ "QUJD", "ABC" },
			{ "AAAAA", std::string( 3, '\0' ) },
			{ "QUJDRA", "ABCD" },
			{ "QUJDREV", "ABCDE" },
		};

		for( const auto &tc : cases ) {
			Buffer b = fromBase64( std::string( tc.encoded ) );
			INFO( "encoded: " << tc.encoded );
			REQUIRE( b.getSize() <= b.getAllocatedSize() );
			REQUIRE( b.getSize() == tc.expected.size() );
			REQUIRE( toString( b ) == tc.expected );
		}

		// Strip '=' padding across lengths 0..32 with full 0x00..0xFF byte values
		for( size_t len = 0; len <= 32; ++len ) {
			std::string payload;
			payload.reserve( len );
			for( size_t i = 0; i < len; ++i )
				payload.push_back( static_cast<char>( ( i * 37 + 13 ) & 0xff ) );

			std::string encoded = toBase64( payload );
			while( ! encoded.empty() && encoded.back() == '=' )
				encoded.pop_back();

			Buffer b = fromBase64( encoded );
			REQUIRE( b.getSize() <= b.getAllocatedSize() );
			REQUIRE( toString( b ) == payload );
		}
	}
	SECTION("Binary, padded, and line-wrapped inputs")
	{
		std::string allBytes;
		allBytes.reserve( 256 );
		for( int i = 0; i < 256; ++i )
			allBytes.push_back( static_cast<char>( i ) );

		const int wraps[] = { 0, 4, 16, 64, 76 };
		for( int wrap : wraps ) {
			std::string encoded = toBase64( allBytes, wrap );
			Buffer b = fromBase64( encoded );
			REQUIRE( b.getSize() <= b.getAllocatedSize() );
			REQUIRE( toString( b ) == allBytes );
		}

		REQUIRE( toString( fromBase64( "YW55\nIGNh\ncm5h\nbCBw\nbGVh\nc3Vy\nZQ==" ) ) == "any carnal pleasure" );
		REQUIRE( toString( fromBase64( "YW55\r\nIGNh\r\ncm5h\r\nbCBw\r\nbGVh\r\nc3Vy\r\nZQ==" ) ) == "any carnal pleasure" );
	}
	SECTION("Empty and null inputs")
	{
		Buffer emptyStr = fromBase64( "" );
		REQUIRE( emptyStr.getSize() == 0 );
		REQUIRE( emptyStr.getSize() <= emptyStr.getAllocatedSize() );

		Buffer nullZero = fromBase64( static_cast<const void *>( nullptr ), 0 );
		REQUIRE( nullZero.getSize() == 0 );
		REQUIRE( nullZero.getSize() <= nullZero.getAllocatedSize() );

		Buffer nullNonZero = fromBase64( static_cast<const void *>( nullptr ), 8 );
		REQUIRE( nullNonZero.getSize() == 0 );
		REQUIRE( nullNonZero.getSize() <= nullNonZero.getAllocatedSize() );

		Buffer emptyBufInput;
		Buffer emptyBufOut = fromBase64( emptyBufInput );
		REQUIRE( emptyBufOut.getSize() == 0 );
		REQUIRE( emptyBufOut.getSize() <= emptyBufOut.getAllocatedSize() );
	}
}
