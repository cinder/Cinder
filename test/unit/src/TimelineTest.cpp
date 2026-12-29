#include "cinder/Timeline.h"

#include "catch.hpp"

using namespace ci;

TEST_CASE( "Looping a nested timeline", "[Timeline]" )
{
	auto parent = Timeline::create();
	auto child = Timeline::create();
	child->setLoop();
	child->setDefaultAutoRemove( false );
	Anim<float> value( 0.0f );

	SECTION( "The next loop starts with the first tween" ) {
		int reverseStarts = 0;
		child->appendTo( &value, 0.0f, 1.0f, 1.0f );
		child->appendTo( &value, 1.0f, 0.0f, 1.0f ).reverseStartFn( [&] { ++reverseStarts; } );
		parent->add( child );

		parent->stepTo( 1.75f );
		CHECK( value() == Approx( 0.25f ) );
		parent->stepTo( 2.0f );
		CHECK( value() == Approx( 0.0f ) );
		CHECK( reverseStarts == 0 );
	}

	SECTION( "Stepping past the boundary preserves the elapsed time with implicit starts" ) {
		child->appendTo( &value, 1.0f, 1.0f );
		child->appendTo( &value, 0.0f, 1.0f );
		parent->add( child );

		parent->stepTo( 1.75f );
		parent->stepTo( 2.125f );
		CHECK( value() == Approx( 0.125f ) );
		parent->stepTo( 2.25f );
		CHECK( value() == Approx( 0.25f ) );
	}

	SECTION( "Ping-pong playback still reverses at the end" ) {
		int reverseFinishes = 0;
		child->setPingPong();
		child->appendTo( &value, 1.0f, 1.0f ).reverseFinishFn( [&] { ++reverseFinishes; } );
		parent->add( child );

		parent->stepTo( 1.0f );
		parent->stepTo( 1.25f );
		CHECK( value() == Approx( 0.75f ) );
		CHECK( reverseFinishes == 1 );
	}
}
