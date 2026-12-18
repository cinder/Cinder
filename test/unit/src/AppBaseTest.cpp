#include "cinder/app/AppBase.h"

#include "catch.hpp"

using namespace ci::app;

TEST_CASE( "AppBase::setExitCode", "[app]" )
{
	// Default exit code is 0.
	REQUIRE( AppBase::getExitCode() == 0 );

	AppBase::setExitCode( 42 );
	REQUIRE( AppBase::getExitCode() == 42 );

	AppBase::setExitCode( -1 );
	REQUIRE( AppBase::getExitCode() == -1 );

	AppBase::setExitCode( 0 );
	REQUIRE( AppBase::getExitCode() == 0 );
}
