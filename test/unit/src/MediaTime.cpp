#include "catch.hpp"

#include "cinder/Cinder.h"
#include "cinder/app/App.h"
#include "cinder/MediaTime.h"

#include <limits>

using namespace std;
using namespace ci;

TEST_CASE( "MediaTime" )
{
	SECTION( "Comparison" )
	{
		MediaTime oneOverOne( 1, 1 );
		MediaTime twoOverTwo( 2, 2 );
		MediaTime oneOverTwo( 1, 2 );
		MediaTime twoOverOne( 2, 1 );
		MediaTime oneOverTwoEpoch1( 1, 2, 1 );
		
		// >
		REQUIRE( oneOverOne > oneOverTwo );
		REQUIRE( twoOverOne > oneOverOne );
		REQUIRE( twoOverOne > oneOverTwo );
		REQUIRE( oneOverTwoEpoch1 > twoOverOne );
		
		// <
		REQUIRE( oneOverTwo < oneOverOne );
		REQUIRE( oneOverOne < twoOverOne );
		REQUIRE( oneOverTwo < twoOverOne );
		REQUIRE( oneOverTwo < oneOverTwoEpoch1 );

		// >=
		REQUIRE( oneOverOne >= oneOverTwo );
		REQUIRE( twoOverOne >= oneOverOne );
		REQUIRE( twoOverOne >= oneOverTwo );
		REQUIRE( oneOverTwoEpoch1 >= twoOverOne );
		REQUIRE( oneOverTwo >= oneOverTwo );
		REQUIRE( oneOverTwoEpoch1 >= oneOverTwoEpoch1 );
		REQUIRE( oneOverOne >= twoOverTwo );

		// <=
		REQUIRE( oneOverTwo <= oneOverOne );
		REQUIRE( oneOverOne <= twoOverOne );
		REQUIRE( oneOverTwo <= twoOverOne );
		REQUIRE( oneOverTwo <= oneOverTwoEpoch1 );
		REQUIRE( oneOverTwo <= oneOverTwo );
		REQUIRE( oneOverTwoEpoch1 <= oneOverTwoEpoch1 );
		REQUIRE( twoOverTwo <= oneOverOne );

		// ==
		REQUIRE( oneOverOne == oneOverOne );
		REQUIRE( oneOverOne == twoOverTwo );		

		// !=
		REQUIRE( oneOverOne != oneOverTwo );
		REQUIRE( oneOverTwo != oneOverTwoEpoch1 );		
	}

	SECTION( "Operations" )
	{
		MediaTime zero( 0 );
		MediaTime oneOverOne( 1, 1 );
		MediaTime twoOverTwo( 2, 2 );
		MediaTime oneOverTwo( 1, 2 );
		MediaTime twoOverOne( 2, 1 );
		MediaTime oneOverOneEpoch1( 1, 1, 1 );
		MediaTime oneOverTwoEpoch1( 1, 2, 1 );
		MediaTime oneEpoch1( 1, 1, 1 );
		MediaTime oneOverFour( 1, 4 );
		MediaTime oneOverFourEpoch1( 1, 4, 1 );
		MediaTime oneOverTwoBigBase( 500000, 1000000 );
		MediaTime oneOverFourBigBase( 500000, 2000000 );
		
		// -
		REQUIRE( oneOverOne - zero == oneOverOne );
		REQUIRE( oneOverOne - oneOverOne == zero );
		REQUIRE( twoOverTwo - oneOverOne == zero );
		REQUIRE( twoOverOne - oneOverOne == oneOverOne );
		REQUIRE( oneOverOne - twoOverOne == -oneOverOne ); // negative
		
		// +
		REQUIRE( zero + zero == zero );
		REQUIRE( zero + oneOverOne == oneOverOne );
		REQUIRE( oneOverOne + oneOverOne == twoOverOne );
		REQUIRE( oneOverTwoEpoch1 + oneOverTwoEpoch1 == oneEpoch1 );

		// *
		REQUIRE( oneOverOne * oneOverOne == oneOverOne );
		REQUIRE( oneOverOne * oneOverTwo == oneOverTwo );
		REQUIRE( oneOverTwo * oneOverTwo == oneOverFour );
		REQUIRE( oneOverTwoEpoch1 * oneOverTwoEpoch1 == oneOverFourEpoch1 );
		REQUIRE( oneOverTwo * oneOverTwoEpoch1 == oneOverFourEpoch1 ); // max epochs
		REQUIRE( oneOverFour * 2 == oneOverTwo );
		REQUIRE( 2 * oneOverFour == oneOverTwo );
		REQUIRE( 2 * oneOverFourEpoch1 == oneOverTwoEpoch1 );
		REQUIRE( (2.5 * oneOverFourEpoch1).getSeconds() == Approx( 0.625f ) );
		REQUIRE( (2.5 * oneOverFourEpoch1).getSeconds() == Approx( 0.625f ) );
		REQUIRE( (oneOverTwoBigBase * oneOverFourBigBase).getSeconds() == Approx( 0.125f ) );
		REQUIRE( (oneOverTwoBigBase * oneOverFourBigBase).base == MediaTime::DEFAULT_TIME_BASE );

		// /
		REQUIRE( oneOverOne / oneOverOne == oneOverOne );
		REQUIRE( oneOverTwo / oneOverTwo == oneOverOne );
		REQUIRE( oneOverOne / oneOverTwo == twoOverOne );
		REQUIRE( oneOverOne / 2 == oneOverTwo );
		REQUIRE( oneOverOneEpoch1 / 2 == oneOverTwoEpoch1 );
		REQUIRE( (oneOverTwoBigBase / oneOverFourBigBase).getSeconds() == Approx( 2.0f ) );
		REQUIRE( (oneOverTwoBigBase / oneOverFourBigBase).base == MediaTime::DEFAULT_TIME_BASE );
		
		// unary -
		REQUIRE( -oneOverOne == MediaTime( -1, 1 ) );

		// -=
		{
			auto oneOverOneTemp = oneOverOne;
			oneOverOneTemp -= oneOverOne;
			REQUIRE( oneOverOneTemp == zero );
		}

		// +=
		{
			auto oneOverOneTemp = oneOverOne;
			oneOverOneTemp += oneOverOne;
			REQUIRE( oneOverOneTemp == twoOverOne );
		}

		// *=
		{
			auto oneOverTwoTemp = oneOverTwo;
			oneOverTwoTemp *= oneOverTwo;
			REQUIRE( oneOverTwoTemp == oneOverFour );
		}

		// /=
		{
			auto oneOverTwoTemp = oneOverTwo;
			oneOverTwoTemp /= twoOverOne;
			REQUIRE( oneOverTwoTemp == oneOverFour );
		}
		
		// suffix
		{
			REQUIRE( MediaTime( 2 ) == 2_sec );
			REQUIRE( MediaTime( 0 ) == 0_sec );
			REQUIRE( (2.5_sec).getSeconds() == Approx(2.5) );
		}
		
		// simplify
		{
			auto twoOverTwo = MediaTime( 2, 2 );
			auto twoOverTwoSimplified = twoOverTwo; twoOverTwoSimplified.simplify();
			REQUIRE( twoOverTwoSimplified == MediaTime( 1 ) );
		}

		// "as" convenience
		{
			auto oneOverTwo = MediaTime( 1, 2 );
			REQUIRE( oneOverTwo.asBase( 4 ) == oneOverTwo );
			REQUIRE( oneOverTwo.asBase( 4 ).base == 4 );
			REQUIRE( oneOverTwo.asEpoch( 1 ) != oneOverTwo );
			REQUIRE( oneOverTwo.asEpoch( 1 ) == MediaTime( 1, 2, 1 ) );
			REQUIRE( oneOverTwo.asEpoch( 1 ).epoch == 1 );
			REQUIRE( oneOverTwo.asEpoch( 1 ) != oneOverTwo );
			REQUIRE( oneOverTwo.asEpoch( 1 ) == MediaTime( 1, 2, 1 ) );
			REQUIRE( oneOverTwo.as( 4, 1 ) != oneOverTwo );
			REQUIRE( oneOverTwo.as( 4, 1 ).base == 4 );
			REQUIRE( oneOverTwo.as( 4, 1 ).epoch == 1 );
		}
	}

	SECTION( "Negative Base Normalization" )
	{
		MediaTime zero( 0 );

		MediaTime negBase( 1, -2 );
		REQUIRE( negBase.getBase() == 2 );
		REQUIRE( negBase.getValue() == -1 );
		REQUIRE( negBase < zero );
		REQUIRE( ! ( negBase > zero ) );
		REQUIRE( negBase <= zero );
		REQUIRE( ! ( negBase >= zero ) );

		MediaTime bothNeg( -3, -4 );
		REQUIRE( bothNeg.getBase() == 4 );
		REQUIRE( bothNeg.getValue() == 3 );
		REQUIRE( bothNeg > zero );

		MediaTime zeroNegBase( 0, -2 );
		REQUIRE( zeroNegBase.getBase() == 2 );
		REQUIRE( zeroNegBase.getValue() == 0 );
		REQUIRE( zeroNegBase == zero );
	}

	SECTION( "Negative Division" )
	{
		MediaTime zero( 0 );
		MediaTime oneOverOne( 1, 1 );
		MediaTime oneOverTwo( 1, 2 );
		MediaTime twoOverOne( 2, 1 );
		MediaTime oneOverTwoBigBase( 500000, 1000000 );
		MediaTime oneOverFourBigBase( 500000, 2000000 );

		auto divSmallNeg = oneOverTwo / MediaTime( -1, 2 );
		REQUIRE( divSmallNeg.getBase() > 0 );
		REQUIRE( divSmallNeg == MediaTime( -1, 1 ) );
		REQUIRE( divSmallNeg < zero );
		REQUIRE( ! ( divSmallNeg > zero ) );
		REQUIRE( divSmallNeg <= zero );
		REQUIRE( ! ( divSmallNeg >= zero ) );

		auto divNegByNeg = MediaTime( -1, 2 ) / MediaTime( -1, 4 );
		REQUIRE( divNegByNeg.getBase() > 0 );
		REQUIRE( divNegByNeg == twoOverOne );
		REQUIRE( divNegByNeg > zero );

		auto divByNegInt = oneOverTwo / -2;
		REQUIRE( divByNegInt.getBase() > 0 );
		REQUIRE( divByNegInt == MediaTime( -1, 4 ) );
		REQUIRE( divByNegInt < zero );

		auto negDivTemp = oneOverTwo;
		negDivTemp /= MediaTime( -1, 2 );
		REQUIRE( negDivTemp.getBase() > 0 );
		REQUIRE( negDivTemp == MediaTime( -1, 1 ) );
		REQUIRE( negDivTemp < zero );

		auto divBigNeg = oneOverTwoBigBase / ( -oneOverFourBigBase );
		REQUIRE( divBigNeg.getBase() == MediaTime::DEFAULT_TIME_BASE );
		REQUIRE( divBigNeg.getSeconds() == Approx( -2.0 ) );
		REQUIRE( divBigNeg < zero );

		auto divBeyondDefaultNeg = oneOverOne / MediaTime( -2000000, 1 );
		REQUIRE( divBeyondDefaultNeg.getBase() == MediaTime::DEFAULT_TIME_BASE );
		REQUIRE( divBeyondDefaultNeg <= zero );

		auto divWrapNeg = MediaTime( 1, 1000 ) / MediaTime( -3000000, 1 );
		REQUIRE( divWrapNeg.getBase() == MediaTime::DEFAULT_TIME_BASE );
		REQUIRE( divWrapNeg <= zero );
		REQUIRE( ! ( divWrapNeg > zero ) );

		auto divExactNegBound = oneOverOne / MediaTime( -MediaTime::DEFAULT_TIME_BASE, 1 );
		REQUIRE( divExactNegBound.getBase() == MediaTime::DEFAULT_TIME_BASE );
		REQUIRE( divExactNegBound.getValue() == -1 );
		REQUIRE( divExactNegBound < zero );

		auto divMinInt64 = MediaTime( 1, 1000 ) / MediaTime( numeric_limits<int64_t>::min(), 1 );
		REQUIRE( divMinInt64.getBase() == MediaTime::DEFAULT_TIME_BASE );
		REQUIRE( divMinInt64 == zero );

		auto divMaxInt64 = MediaTime( 1, 1000 ) / MediaTime( numeric_limits<int64_t>::max(), 1 );
		REQUIRE( divMaxInt64.getBase() == MediaTime::DEFAULT_TIME_BASE );
		REQUIRE( divMaxInt64 == zero );
	}

	SECTION( "Simplify Negative Values" )
	{
		MediaTime zero( 0 );

		struct SimplifyCase {
			int64_t value;
			int32_t base;
			int64_t expectedValue;
			int32_t expectedBase;
		};
		const SimplifyCase negCases[] = {
			{ -1, 2, -1, 2 },
			{ -2, 4, -1, 2 },
			{ -6, 4, -3, 2 },
			{ -4, 6, -2, 3 },
			{ -3, 6, -1, 2 },
		};
		for( const auto &tc : negCases ) {
			MediaTime orig( tc.value, tc.base, 2 );
			MediaTime mt = orig;
			mt.simplify();
			REQUIRE( mt.getBase() > 0 );
			REQUIRE( mt.getValue() == tc.expectedValue );
			REQUIRE( mt.getBase() == tc.expectedBase );
			REQUIRE( mt.getEpoch() == 2 );
			REQUIRE( mt == orig );
			REQUIRE( mt < MediaTime( 0, 1, 2 ) );
			REQUIRE( ! ( mt > MediaTime( 0, 1, 2 ) ) );
			REQUIRE( mt <= MediaTime( 0, 1, 2 ) );
			REQUIRE( ! ( mt >= MediaTime( 0, 1, 2 ) ) );

			mt.simplify();
			REQUIRE( mt.getBase() > 0 );
			REQUIRE( mt.getValue() == tc.expectedValue );
			REQUIRE( mt.getBase() == tc.expectedBase );

			auto sum = mt + MediaTime( 1, 3, 2 );
			REQUIRE( sum.getBase() > 0 );
			REQUIRE( sum == MediaTime( tc.expectedValue * 3 + tc.expectedBase, tc.expectedBase * 3, 2 ) );

			auto diff = mt - MediaTime( 1, 3, 2 );
			REQUIRE( diff.getBase() > 0 );
			REQUIRE( diff == MediaTime( tc.expectedValue * 3 - tc.expectedBase, tc.expectedBase * 3, 2 ) );
		}

		MediaTime minEven( numeric_limits<int64_t>::min(), 2 );
		minEven.simplify();
		REQUIRE( minEven.getBase() == 1 );
		REQUIRE( minEven.getValue() == numeric_limits<int64_t>::min() / 2 );
		REQUIRE( minEven < zero );
	}

	SECTION( "Simplify INT64_MIN Coprime" )
	{
		MediaTime minCoprime( numeric_limits<int64_t>::min(), 5 );
		minCoprime.simplify();
		REQUIRE( minCoprime.getBase() == 5 );
		REQUIRE( minCoprime.getValue() == numeric_limits<int64_t>::min() );
		minCoprime.simplify();
		REQUIRE( minCoprime.getBase() == 5 );
		REQUIRE( minCoprime.getValue() == numeric_limits<int64_t>::min() );
	}
}
