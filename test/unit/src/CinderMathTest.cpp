#include "cinder/app/App.h"
#include "cinder/Area.h"
#include "cinder/CinderMath.h"

#include "catch.hpp"

#include <cmath>
#include <cstdint>
#include <limits>

using namespace ci;
using namespace ci::app;
using namespace std;

// Helper to verify polynomial roots
template<typename T>
void verifyQuadraticRoots( T c0, T c1, T c2, T result[], int numRoots, T epsilon = T( 1e-10 ) )
{
	for( int i = 0; i < numRoots; ++i ) {
		T x = result[i];
		T value = c0 + c1 * x + c2 * x * x;
		REQUIRE( std::abs( value ) < epsilon );
	}
	// Verify sorted order
	for( int i = 1; i < numRoots; ++i ) {
		REQUIRE( result[i - 1] <= result[i] );
	}
}

template<typename T>
void verifyCubicRoots( T c0, T c1, T c2, T c3, T result[], int numRoots, T epsilon = T( 1e-10 ) )
{
	for( int i = 0; i < numRoots; ++i ) {
		T x = result[i];
		T value = c0 + c1 * x + c2 * x * x + c3 * x * x * x;
		REQUIRE( std::abs( value ) < epsilon );
	}
	// Verify sorted order
	for( int i = 1; i < numRoots; ++i ) {
		REQUIRE( result[i - 1] <= result[i] );
	}
}

TEST_CASE( "CinderMath" )
{
	SECTION( "solveQuadraticStable: Two distinct roots" )
	{
		// x² - 5 = 0  =>  x = ±√5
		double result[2];
		int numRoots = solveQuadraticStable( -5.0, 0.0, 1.0, result );
		REQUIRE( numRoots == 2 );
		REQUIRE( std::abs( result[0] - ( -std::sqrt( 5.0 ) ) ) < 1e-12 );
		REQUIRE( std::abs( result[1] - std::sqrt( 5.0 ) ) < 1e-12 );
		verifyQuadraticRoots( -5.0, 0.0, 1.0, result, numRoots );
	}

	SECTION( "solveQuadraticStable: No real roots" )
	{
		// x² + 5 = 0  =>  no real roots
		double result[2];
		int numRoots = solveQuadraticStable( 5.0, 0.0, 1.0, result );
		REQUIRE( numRoots == 0 );
	}

	SECTION( "solveQuadraticStable: Linear equation (c2 = 0)" )
	{
		// 5 + x = 0  =>  x = -5
		double result[2];
		int numRoots = solveQuadraticStable( 5.0, 1.0, 0.0, result );
		REQUIRE( numRoots == 1 );
		REQUIRE( std::abs( result[0] - ( -5.0 ) ) < 1e-12 );
	}

	SECTION( "solveQuadraticStable: Double root" )
	{
		// x² + 2x + 1 = 0  =>  (x+1)² = 0  =>  x = -1
		double result[2];
		int numRoots = solveQuadraticStable( 1.0, 2.0, 1.0, result );
		REQUIRE( numRoots == 1 );
		REQUIRE( std::abs( result[0] - ( -1.0 ) ) < 1e-12 );
	}

	SECTION( "solveQuadraticStable: Cancellation-prone case" )
	{
		// This tests the numerical stability - a case where classic formula fails
		// x² - 10000.0001x + 1 = 0
		// Roots are approximately 0.0001 and 10000
		double result[2];
		int numRoots = solveQuadraticStable( 1.0, -10000.0001, 1.0, result );
		REQUIRE( numRoots == 2 );
		// Explicitly verify both roots - the small one and the large one
		REQUIRE( std::abs( result[0] - 0.0001 ) < 1e-8 );  // small root ~0.0001
		REQUIRE( std::abs( result[1] - 10000.0 ) < 1e-4 ); // large root ~10000
		verifyQuadraticRoots( 1.0, -10000.0001, 1.0, result, numRoots, 1e-6 );
	}

	SECTION( "solveQuadraticStable: Pure constant (no roots)" )
	{
		// 5 + 0*x + 0*x² = 5 = 0  =>  no solution
		double result[2];
		int numRoots = solveQuadraticStable( 5.0, 0.0, 0.0, result );
		REQUIRE( numRoots == 0 );
	}

	SECTION( "solveQuadraticStable: Pure x² (double root at zero)" )
	{
		// 0 + 0*x + x² = x² = 0  =>  x = 0 (double root)
		double result[2];
		int numRoots = solveQuadraticStable( 0.0, 0.0, 1.0, result );
		REQUIRE( numRoots == 1 );
		REQUIRE( std::abs( result[0] ) < 1e-12 );
	}

	SECTION( "solveQuadraticStable: Extreme large coefficients" )
	{
		// 1e20*x² - 1e20 = 0  =>  x² = 1  =>  x = ±1
		double result[2];
		int numRoots = solveQuadraticStable( -1e20, 0.0, 1e20, result );
		REQUIRE( numRoots == 2 );
		REQUIRE( std::abs( result[0] - ( -1.0 ) ) < 1e-10 );
		REQUIRE( std::abs( result[1] - 1.0 ) < 1e-10 );

		// Non-finite coefficients return 0 roots cleanly
		double nan = std::numeric_limits<double>::quiet_NaN();
		REQUIRE( solveQuadraticStable( nan, 0.0, 1.0, result ) == 0 );
	}

	SECTION( "solveQuadraticStable: Small but valid coefficients" )
	{
		// 1e-10*x² - 1e-10 = 0  =>  x² = 1  =>  x = ±1
		double result[2];
		int numRoots = solveQuadraticStable( -1e-10, 0.0, 1e-10, result );
		REQUIRE( numRoots == 2 );
		REQUIRE( std::abs( result[0] - ( -1.0 ) ) < 1e-8 );
		REQUIRE( std::abs( result[1] - 1.0 ) < 1e-8 );

		// Scale-invariant below 1e-12: 1e-30*x² - 1e-30 = 0  =>  x = ±1
		numRoots = solveQuadraticStable( -1e-30, 0.0, 1e-30, result );
		REQUIRE( numRoots == 2 );
		REQUIRE( std::abs( result[0] - ( -1.0 ) ) < 1e-12 );
		REQUIRE( std::abs( result[1] - 1.0 ) < 1e-12 );

		// Extreme large scale without discriminant overflow: 1e200*x² - 1e200 = 0  =>  x = ±1
		numRoots = solveQuadraticStable( -1e200, 0.0, 1e200, result );
		REQUIRE( numRoots == 2 );
		REQUIRE( std::abs( result[0] - ( -1.0 ) ) < 1e-12 );
		REQUIRE( std::abs( result[1] - 1.0 ) < 1e-12 );

		// Tiny leading coefficient degenerating to linear root -1
		numRoots = solveQuadraticStable( 1.0, 1.0, 1e-320, result );
		REQUIRE( numRoots == 1 );
		REQUIRE( std::abs( result[0] - ( -1.0 ) ) < 1e-12 );

		// Exact double root (7x - 3)^2 = 49x^2 - 42x + 9 must not lose root to scaling rounding
		numRoots = solveQuadraticStable( 9.0, -42.0, 49.0, result );
		REQUIRE( numRoots == 1 );
		REQUIRE( std::abs( result[0] - ( 3.0 / 7.0 ) ) < 1e-12 );

		// Extreme coefficient ratio 1e200*x^2 - 1e-200 = 0 => x = ±1e-200
		numRoots = solveQuadraticStable( -1e-200, 0.0, 1e200, result );
		REQUIRE( numRoots == 2 );
		REQUIRE( std::abs( result[0] - ( -1e-200 ) ) <= 1e-212 );
		REQUIRE( std::abs( result[1] - 1e-200 ) <= 1e-212 );

		// Underflow-prone uniform tiny scale: 1e-200*x^2 - 1e-200 = 0 => ±1, and +1e-200 => 0 roots
		numRoots = solveQuadraticStable( -1e-200, 0.0, 1e-200, result );
		REQUIRE( numRoots == 2 );
		REQUIRE( std::abs( result[0] - ( -1.0 ) ) < 1e-12 );
		REQUIRE( std::abs( result[1] - 1.0 ) < 1e-12 );
		REQUIRE( solveQuadraticStable( 1e-200, 0.0, 1e-200, result ) == 0 );

		// Huge leading coefficient where 4*a would overflow before multiplying by c: 1e308*x^2 - 1e-100 = 0 => ±1e-204
		numRoots = solveQuadraticStable( -1e-100, 0.0, 1e308, result );
		REQUIRE( numRoots == 2 );
		REQUIRE( std::abs( result[0] - ( -1e-204 ) ) <= 1e-216 );
		REQUIRE( std::abs( result[1] - 1e-204 ) <= 1e-216 );

		// Mixed small scales where a*c underflows: 1e-150*x^2 - 1e-200 = 0 => ±1e-25
		numRoots = solveQuadraticStable( -1e-200, 0.0, 1e-150, result );
		REQUIRE( numRoots == 2 );
		REQUIRE( std::abs( result[0] - ( -1e-25 ) ) <= 1e-37 );
		REQUIRE( std::abs( result[1] - 1e-25 ) <= 1e-37 );

		// Catastrophic cancellation in rescaled discriminant: exact discriminant < 0 must return 0 roots
		double ca = std::ldexp( std::nextafter( 1.0, 2.0 ), 600 );
		double cb = std::ldexp( 2.0, 600 );
		double cc = std::ldexp( std::nextafter( 1.0, 0.0 ), 600 );
		REQUIRE( solveQuadraticStable( cc, cb, ca, result ) == 0 );

		// Cancellation underflow when products are normal (~2^-1000) but exact discriminant is 2^-1104
		double s = std::ldexp( 1.0, -500 );
		double e = std::ldexp( 1.0, -52 );
		numRoots = solveQuadraticStable( ( 1.0 - e ) * s, 2.0 * s, ( 1.0 + e ) * s, result );
		REQUIRE( numRoots == 2 );
		REQUIRE( result[0] == Approx( -1.0 ).margin( 1e-15 ) );
		REQUIRE( result[1] == Approx( -( 1.0 - e ) / ( 1.0 + e ) ).margin( 1e-15 ) );
		REQUIRE( result[0] < result[1] );

		// Dominant |a*c| with tiny b and subnormal c must not trigger down-scaling that erases c
		double expected = std::ldexp( 1.0, -1048 );
		numRoots = solveQuadraticStable( -std::ldexp( 1.0, -1073 ), std::ldexp( 1.0, -499 ), std::ldexp( 1.0, 1023 ), result );
		REQUIRE( numRoots == 2 );
		REQUIRE( std::abs( result[0] - ( -expected ) ) <= expected * 1e-12 );
		REQUIRE( std::abs( result[1] - expected ) <= expected * 1e-12 );

		// Overflow recovery must preserve full precision of the Vieta root without pre-rounding c to subnormal
		numRoots = solveQuadraticStable( std::ldexp( 3.0, -475 ), std::ldexp( 5.0, 598 ), 1.0, result );
		REQUIRE( numRoots == 2 );
		REQUIRE( result[0] == Approx( -std::ldexp( 5.0, 598 ) ).margin( 1.0 ) );
		REQUIRE( result[1] == -std::ldexp( 1.0, -1074 ) );
	}

	SECTION( "solveQuadraticStable: c0 = 0 (root at zero)" )
	{
		// 0 + 3x + x² = x(3 + x) = 0  =>  x = 0, -3
		double result[2];
		int numRoots = solveQuadraticStable( 0.0, 3.0, 1.0, result );
		REQUIRE( numRoots == 2 );
		REQUIRE( std::abs( result[0] - ( -3.0 ) ) < 1e-12 );
		REQUIRE( std::abs( result[1] - 0.0 ) < 1e-12 );
	}

	SECTION( "solveQuadraticStable: Float precision" )
	{
		float result[2];
		int numRoots = solveQuadraticStable( -4.0f, 0.0f, 1.0f, result );
		REQUIRE( numRoots == 2 );
		REQUIRE( std::abs( result[0] - ( -2.0f ) ) < 1e-6f );
		REQUIRE( std::abs( result[1] - 2.0f ) < 1e-6f );
	}

	SECTION( "solveCubicStable: One real root" )
	{
		// x³ - 5 = 0  =>  x = ∛5
		double result[3];
		int numRoots = solveCubicStable( -5.0, 0.0, 0.0, 1.0, result );
		REQUIRE( numRoots == 1 );
		REQUIRE( std::abs( result[0] - std::cbrt( 5.0 ) ) < 1e-10 );
		verifyCubicRoots( -5.0, 0.0, 0.0, 1.0, result, numRoots );
	}

	SECTION( "solveCubicStable: Three distinct roots" )
	{
		// x³ - x = 0  =>  x(x²-1) = 0  =>  x = -1, 0, 1
		double result[3];
		int numRoots = solveCubicStable( 0.0, -1.0, 0.0, 1.0, result );
		REQUIRE( numRoots == 3 );
		REQUIRE( std::abs( result[0] - ( -1.0 ) ) < 1e-10 );
		REQUIRE( std::abs( result[1] - 0.0 ) < 1e-10 );
		REQUIRE( std::abs( result[2] - 1.0 ) < 1e-10 );
		verifyCubicRoots( 0.0, -1.0, 0.0, 1.0, result, numRoots );
	}

	SECTION( "solveCubicStable: Two roots (one repeated)" )
	{
		// x³ - 3x - 2 = 0  =>  (x+1)²(x-2) = 0  =>  x = -1 (double), 2
		double result[3];
		int numRoots = solveCubicStable( -2.0, -3.0, 0.0, 1.0, result );
		REQUIRE( numRoots == 2 );
		// Explicitly verify both roots
		REQUIRE( std::abs( result[0] - ( -1.0 ) ) < 1e-10 );  // repeated root
		REQUIRE( std::abs( result[1] - 2.0 ) < 1e-10 );       // distinct root
		verifyCubicRoots( -2.0, -3.0, 0.0, 1.0, result, numRoots );
	}

	SECTION( "solveCubicStable: Triple root" )
	{
		// (x-1)³ = x³ - 3x² + 3x - 1 = 0  =>  x = 1 (triple)
		double result[3];
		int numRoots = solveCubicStable( -1.0, 3.0, -3.0, 1.0, result );
		// Triple root might be reported as 1, 2, or 3 roots depending on implementation
		REQUIRE( numRoots >= 1 );
		// All reported roots should be near 1
		for( int i = 0; i < numRoots; ++i ) {
			REQUIRE( std::abs( result[i] - 1.0 ) < 1e-6 );
		}
		verifyCubicRoots( -1.0, 3.0, -3.0, 1.0, result, numRoots, 1e-6 );
	}

	SECTION( "solveCubicStable: Negative leading coefficient" )
	{
		// -x³ + x = 0  =>  -x(x²-1) = 0  =>  x = -1, 0, 1
		double result[3];
		int numRoots = solveCubicStable( 0.0, 1.0, 0.0, -1.0, result );
		REQUIRE( numRoots == 3 );
		REQUIRE( std::abs( result[0] - ( -1.0 ) ) < 1e-10 );
		REQUIRE( std::abs( result[1] - 0.0 ) < 1e-10 );
		REQUIRE( std::abs( result[2] - 1.0 ) < 1e-10 );
	}

	SECTION( "solveCubicStable: Small leading coefficient (still cubic)" )
	{
		// 0.001*x³ - x = 0  =>  x(0.001*x² - 1) = 0  =>  x = 0, ±√1000 ≈ ±31.62
		double result[3];
		int numRoots = solveCubicStable( 0.0, -1.0, 0.0, 0.001, result );
		REQUIRE( numRoots == 3 );
		REQUIRE( std::abs( result[0] - ( -std::sqrt( 1000.0 ) ) ) < 1e-8 );
		REQUIRE( std::abs( result[1] - 0.0 ) < 1e-10 );
		REQUIRE( std::abs( result[2] - std::sqrt( 1000.0 ) ) < 1e-8 );
	}

	SECTION( "solveCubicStable: Degenerates to linear" )
	{
		// 0*x³ + 0*x² + 2x - 6 = 0  =>  x = 3
		double result[3];
		int numRoots = solveCubicStable( -6.0, 2.0, 0.0, 0.0, result );
		REQUIRE( numRoots == 1 );
		REQUIRE( std::abs( result[0] - 3.0 ) < 1e-10 );
	}

	SECTION( "solveCubicStable: Degenerates to constant (no roots)" )
	{
		// 0*x³ + 0*x² + 0*x + 5 = 5 = 0  =>  no solution
		double result[3];
		int numRoots = solveCubicStable( 5.0, 0.0, 0.0, 0.0, result );
		REQUIRE( numRoots == 0 );
	}

	SECTION( "solveCubicStable: Degenerates to quadratic" )
	{
		// 0*x³ + x² - 4 = 0  =>  x = ±2
		double result[3];
		int numRoots = solveCubicStable( -4.0, 0.0, 1.0, 0.0, result );
		REQUIRE( numRoots == 2 );
		REQUIRE( std::abs( result[0] - ( -2.0 ) ) < 1e-10 );
		REQUIRE( std::abs( result[1] - 2.0 ) < 1e-10 );
	}

	SECTION( "solveCubicStable: Complex case from kurbo tests" )
	{
		// -5 - x + x³ = 0
		double result[3];
		int numRoots = solveCubicStable( -5.0, -1.0, 0.0, 1.0, result );
		REQUIRE( numRoots == 1 );
		REQUIRE( std::abs( result[0] - 1.90416085913492 ) < 1e-10 );
		verifyCubicRoots( -5.0, -1.0, 0.0, 1.0, result, numRoots );
	}

	SECTION( "solveCubicStable: Nearly-quadratic cubic (intermediate discriminant overflow)" )
	{
		// 1e-160 * x³ + x² - 4 = 0  =>  intermediate Blinn coefficients overflow; falls back cleanly to quadratic (±2) without NaNs
		double result[3];
		int numRoots = solveCubicStable( -4.0, 0.0, 1.0, 1e-160, result );
		REQUIRE( numRoots == 2 );
		for( int i = 0; i < numRoots; ++i ) {
			REQUIRE( std::isfinite( result[i] ) );
		}
		REQUIRE( result[0] == Approx( -2.0 ).margin( 1e-10 ) );
		REQUIRE( result[1] == Approx( 2.0 ).margin( 1e-10 ) );

		// 1e-100 * x³ + x² - 4 = 0  =>  falls back cleanly to quadratic (±2) without NaNs
		int numRoots2 = solveCubicStable( -4.0, 0.0, 1.0, 1e-100, result );
		REQUIRE( numRoots2 == 2 );
		for( int i = 0; i < numRoots2; ++i ) {
			REQUIRE( std::isfinite( result[i] ) );
		}
		REQUIRE( result[0] == Approx( -2.0 ).margin( 1e-10 ) );
		REQUIRE( result[1] == Approx( 2.0 ).margin( 1e-10 ) );

		// Float precision nearly-quadratic overflow: 1e-15f * x³ + x² - 4 = 0
		float fResult[3];
		int fNumRoots = solveCubicStable( -4.0f, 0.0f, 1.0f, 1e-15f, fResult );
		REQUIRE( fNumRoots == 2 );
		for( int i = 0; i < fNumRoots; ++i ) {
			REQUIRE( std::isfinite( fResult[i] ) );
		}
		REQUIRE( fResult[0] == Approx( -2.0f ).margin( 1e-5f ) );
		REQUIRE( fResult[1] == Approx( 2.0f ).margin( 1e-5f ) );

		// x³ - 3e110*x + c0 = 0 (c0 = 0, 1, 1e150)  =>  only d overflows to +Inf while |cos(3*th)| < 1;
		// three-root branch computes th via acos(cos3Th) and preserves ±sqrt(3e110) and ~0 as HEAD did
		for( double c0Sym : { 0.0, 1.0, 1e150 } ) {
			int numRootsLargeSym = solveCubicStable( c0Sym, -3e110, 0.0, 1.0, result );
			REQUIRE( numRootsLargeSym == 3 );
			REQUIRE( result[0] == Approx( -std::sqrt( 3e110 ) ).epsilon( 1e-12 ) );
			REQUIRE( std::abs( result[1] ) < 1e-12 * std::sqrt( 3e110 ) );
			REQUIRE( result[2] == Approx( std::sqrt( 3e110 ) ).epsilon( 1e-12 ) );
		}

		// Near-endpoint cosine with d == +Inf: x³ - 1.0666119479619872e103*x + 1.3407807929942582e154 = 0
		int numRootsNearEnd = solveCubicStable( 1.3407807929942582e154, -1.0666119479619872e103, 0.0, 1.0, result );
		REQUIRE( numRootsNearEnd == 3 );
		for( int i = 0; i < numRootsNearEnd; ++i ) {
			REQUIRE( std::isfinite( result[i] ) );
		}

		// d2 and d both overflow while d0 < 0 and de == 0: x³ - 3e155*x = 0  =>  ±sqrt(3e155), ~0
		int numRootsD2Overflow = solveCubicStable( 0.0, -3e155, 0.0, 1.0, result );
		REQUIRE( numRootsD2Overflow == 3 );
		REQUIRE( result[0] == Approx( -std::sqrt( 3e155 ) ).epsilon( 1e-12 ) );
		REQUIRE( std::abs( result[1] ) < 1e-12 * std::sqrt( 3e155 ) );
		REQUIRE( result[2] == Approx( std::sqrt( 3e155 ) ).epsilon( 1e-12 ) );

		// Non-finite coefficients return 0 roots cleanly
		double nan = std::numeric_limits<double>::quiet_NaN();
		REQUIRE( solveCubicStable( nan, 0.0, 1.0, 1.0, result ) == 0 );
	}

	SECTION( "solveCubicStable: Near-triple-root with slightly positive d0 returns 1 finite real root" )
	{
		// Exact power-of-2 perturbation of (x - 1)³:
		// d0 = +2^-50 > 0 while d = 4*d0*d2 - d1² rounds to 0.0.
		// Because d0 > 0, the depressed cubic is strictly increasing and has exactly 1 real root (x = 1).
		double eps = std::ldexp( 1.0, -50 );
		double result[3];
		int numRoots = solveCubicStable( -( 1.0 + 3.0 * eps ), 3.0 * ( 1.0 + eps ), -3.0, 1.0, result );
		REQUIRE( numRoots == 1 );
		REQUIRE( std::isfinite( result[0] ) );
		REQUIRE( result[0] == Approx( 1.0 ).margin( 1e-4 ) );
	}

	SECTION( "solveItp: Simple cubic" )
	{
		// Find root of x³ - x - 2 = 0 in [1, 2]
		auto f = []( double x ) { return x * x * x - x - 2.0; };
		double ya = f( 1.0 );  // -2
		double yb = f( 2.0 );  // 4
		REQUIRE( ya < 0 );
		REQUIRE( yb > 0 );

		double root = solveItp( f, 1.0, 2.0, 1e-12, 0, 0.2, ya, yb );
		REQUIRE( std::abs( f( root ) ) < 1e-10 );
	}

	SECTION( "solveItp: Linear function" )
	{
		// Find root of 2x - 1 = 0 in [0, 1]  =>  x = 0.5
		auto f = []( double x ) { return 2.0 * x - 1.0; };
		double root = solveItp( f, 0.0, 1.0, 1e-12, 0, 0.2, f( 0.0 ), f( 1.0 ) );
		REQUIRE( std::abs( root - 0.5 ) < 1e-10 );
	}

	SECTION( "solveItp: Trigonometric function" )
	{
		// Find root of -cos(x) in [1, 2]  =>  x = π/2
		// ITP requires ya < 0 and yb > 0
		auto f = []( double x ) { return -std::cos( x ); };
		// -cos(1) < 0, -cos(2) > 0, so we have a proper bracket
		REQUIRE( f( 1.0 ) < 0 );
		REQUIRE( f( 2.0 ) > 0 );
		double root = solveItp( f, 1.0, 2.0, 1e-12, 1, 0.2, f( 1.0 ), f( 2.0 ) );
		REQUIRE( std::abs( root - ( M_PI / 2.0 ) ) < 1e-10 );
	}

	SECTION( "solveItp: Float precision" )
	{
		auto f = []( float x ) { return x * x - 2.0f; };
		float root = solveItp( f, 1.0f, 2.0f, 1e-6f, 0, 0.2f, f( 1.0f ), f( 2.0f ) );
		REQUIRE( std::abs( root - std::sqrt( 2.0f ) ) < 1e-5f );
	}

	SECTION( "solveItp: Root at left endpoint (ya = 0)" )
	{
		// f(x) = x - 1, root at x = 1, bracket [1, 2]
		auto f = []( double x ) { return x - 1.0; };
		double ya = f( 1.0 );  // = 0 exactly
		double yb = f( 2.0 );  // = 1
		REQUIRE( ya == 0.0 );
		REQUIRE( yb > 0.0 );
		// When ya = 0, the root is at a, but ITP expects ya < 0
		// Test with a slight offset to verify behavior near endpoint
		double root = solveItp( f, 0.999, 2.0, 1e-12, 0, 0.2, f( 0.999 ), f( 2.0 ) );
		REQUIRE( std::abs( root - 1.0 ) < 1e-10 );
	}

	SECTION( "solveItp: Root at right endpoint (yb = 0)" )
	{
		// f(x) = x - 2, root at x = 2, bracket [1, 2]
		auto f = []( double x ) { return x - 2.0; };
		double ya = f( 1.0 );  // = -1
		double yb = f( 2.0 );  // = 0 exactly
		REQUIRE( ya < 0.0 );
		REQUIRE( yb == 0.0 );
		// When yb = 0, the root is at b, but ITP expects yb > 0
		// Test with a slight offset to verify behavior near endpoint
		double root = solveItp( f, 1.0, 2.001, 1e-12, 0, 0.2, f( 1.0 ), f( 2.001 ) );
		REQUIRE( std::abs( root - 2.0 ) < 1e-10 );
	}

	SECTION( "solveItp: Very tight bracket" )
	{
		// Root of x at 0, bracket [-1e-10, 1e-10]
		auto f = []( double x ) { return x; };
		double a = -1e-10;
		double b = 1e-10;
		double root = solveItp( f, a, b, 1e-15, 0, 0.2, f( a ), f( b ) );
		REQUIRE( std::abs( root ) < 1e-10 );
	}

	SECTION( "solveItp: Wide bracket with root near boundary" )
	{
		// f(x) = x - 0.001, root at 0.001, bracket [0, 1000]
		auto f = []( double x ) { return x - 0.001; };
		double root = solveItp( f, 0.0, 1000.0, 1e-12, 1, 0.2 / 1000.0, f( 0.0 ), f( 1000.0 ) );
		REQUIRE( std::abs( root - 0.001 ) < 1e-10 );
	}

	SECTION( "solveItp: Root found exactly during iteration" )
	{
		// f(x) = x, root at 0 - ITP may find it exactly during bisection
		auto f = []( double x ) { return x; };
		double root = solveItp( f, -1.0, 1.0, 1e-15, 0, 0.2, f( -1.0 ), f( 1.0 ) );
		REQUIRE( std::abs( root ) < 1e-14 );
	}

	SECTION( "solveItp: Large nmax (>= 64) and unattainable epsilon do not UB or hang" )
	{
		// Regression from kurbo PR #609: epsilon far below double ULP previously caused
		// 1ull << nmax shift UB and an infinite loop.
		int calls = 0;
		auto fCubic = [&]( double x ) {
			++calls;
			return x * x * x - x - 2.0;
		};
		double root1 = solveItp( fCubic, 1.0, 2.0, 1e-30, 1, 0.2, fCubic( 1.0 ), fCubic( 2.0 ) );
		REQUIRE( std::isfinite( root1 ) );
		REQUIRE( std::abs( root1 * root1 * root1 - root1 - 2.0 ) < 1e-12 );
		REQUIRE( calls < 100 );

		// Explicit nmax >= 64 via n0 = 20 (n1_2 ~ 49 => nmax = 69 >= 64)
		calls = 0;
		double root2 = solveItp( fCubic, 1.0, 2.0, 1e-15, 20, 0.2, fCubic( 1.0 ), fCubic( 2.0 ) );
		REQUIRE( std::isfinite( root2 ) );
		REQUIRE( std::abs( root2 * root2 * root2 - root2 - 2.0 ) < 1e-12 );
		REQUIRE( calls < 100 );

		// Zero, negative, and NaN epsilon values clamped safely (kurbo test_solve_itp_tiny_epsilon)
		for( double eps : { 1e-24, 0.0, -1.0, std::numeric_limits<double>::quiet_NaN() } ) {
			calls = 0;
			double root = solveItp( fCubic, 1.0, 2.0, eps, 1, 0.2, fCubic( 1.0 ), fCubic( 2.0 ) );
			REQUIRE( std::isfinite( root ) );
			REQUIRE( std::abs( root * root * root - root - 2.0 ) < 1e-12 );
			REQUIRE( calls < 100 );
		}

		// Subnormal bracket (kurbo test_solve_itp_subnormal): epsilon floor must allow subnormal precision
		{
			double bSub = 1e-308;
			double epsSub = 1e-320;
			auto fSub = [&]( double x ) { return x / bSub - 0.25; };
			double rootSub = solveItp( fSub, 0.0, bSub, epsSub, 1, 0.2 / bSub, fSub( 0.0 ), fSub( bSub ) );
			REQUIRE( std::abs( rootSub - 0.25 * bSub ) <= epsSub );
		}

		// Odd subnormal multiples: midpoint must sum before halving when finite so [5q, 9q] hits 7q within 2q of 8.5q
		{
			const double q = std::numeric_limits<double>::denorm_min();
			auto fSubOdd = [&]( double x ) { return x / q - 8.5; };
			double rootSubOdd = solveItp( fSubOdd, 5.0 * q, 9.0 * q, 2.0 * q, 1, 0.2, fSubOdd( 5.0 * q ), fSubOdd( 9.0 * q ) );
			REQUIRE( std::abs( rootSubOdd - 8.5 * q ) <= 2.0 * q );
		}

		// Large magnitude bracket where epsilon < ULP(a) (1e-12 < ULP(1e6) ~ 1.16e-10)
		calls = 0;
		auto fLarge = [&]( double x ) {
			++calls;
			return ( x - 1e6 ) - 0.5;
		};
		double root4 = solveItp( fLarge, 1e6, 1e6 + 1.0, 1e-12, 1, 0.2, fLarge( 1e6 ), fLarge( 1e6 + 1.0 ) );
		REQUIRE( std::isfinite( root4 ) );
		REQUIRE( std::abs( root4 - ( 1e6 + 0.5 ) ) < 1e-8 );
		REQUIRE( calls < 100 );

		// Extreme [-DBL_MAX, DBL_MAX] bracket where scaledEpsilon overflows to +Inf:
		// must fall back to bisection and converge within the O(log2(1/eps)) callback bound.
		calls = 0;
		const double big = std::numeric_limits<double>::max();
		const double scale = std::ldexp( 1.0, 52 );
		auto fExtreme = [&]( double x ) {
			++calls;
			return ( std::max( x, 0.0 ) / big ) * scale - 1.0;
		};
		double root5 = solveItp( fExtreme, -big, big, 0.0, 1, 0.2, fExtreme( -big ), fExtreme( big ) );
		REQUIRE( std::isfinite( root5 ) );
		REQUIRE( calls < 100 );
	}

	// Note: solveItp requires ya < 0 and yb > 0 as a precondition.
	// Passing ya = 0 or yb = 0 is undefined behavior per the API contract.
	// Callers should check endpoints before calling solveItp.

	SECTION( "evalQuadraticBezier: Endpoints" )
	{
		vec2 p[3] = { vec2( 0, 0 ), vec2( 1, 2 ), vec2( 2, 0 ) };
		vec2 p0 = evalQuadraticBezier( p, 0.0f );
		vec2 p1 = evalQuadraticBezier( p, 1.0f );
		REQUIRE( glm::length( p0 - p[0] ) < 1e-6f );
		REQUIRE( glm::length( p1 - p[2] ) < 1e-6f );
	}

	SECTION( "evalQuadraticBezier: Midpoint" )
	{
		// Symmetric quadratic: midpoint is at (1, 1) since control point is at (1, 2)
		vec2 p[3] = { vec2( 0, 0 ), vec2( 1, 2 ), vec2( 2, 0 ) };
		vec2 mid = evalQuadraticBezier( p, 0.5f );
		// At t=0.5: 0.25*(0,0) + 0.5*(1,2) + 0.25*(2,0) = (0, 0) + (0.5, 1) + (0.5, 0) = (1, 1)
		REQUIRE( std::abs( mid.x - 1.0f ) < 1e-6f );
		REQUIRE( std::abs( mid.y - 1.0f ) < 1e-6f );
	}

	SECTION( "evalQuadraticBezier: Double precision" )
	{
		dvec2 p[3] = { dvec2( 0, 0 ), dvec2( 1, 2 ), dvec2( 2, 0 ) };
		dvec2 mid = evalQuadraticBezier( p, 0.5 );
		REQUIRE( std::abs( mid.x - 1.0 ) < 1e-12 );
		REQUIRE( std::abs( mid.y - 1.0 ) < 1e-12 );
	}

	SECTION( "evalQuadraticBezierDeriv: Endpoints" )
	{
		vec2 p[3] = { vec2( 0, 0 ), vec2( 1, 2 ), vec2( 2, 0 ) };
		// Derivative at t=0: 2*(p1-p0) = 2*(1,2) = (2, 4)
		vec2 d0 = evalQuadraticBezierDeriv( p, 0.0f );
		REQUIRE( std::abs( d0.x - 2.0f ) < 1e-6f );
		REQUIRE( std::abs( d0.y - 4.0f ) < 1e-6f );
		// Derivative at t=1: 2*(p2-p1) = 2*(1,-2) = (2, -4)
		vec2 d1 = evalQuadraticBezierDeriv( p, 1.0f );
		REQUIRE( std::abs( d1.x - 2.0f ) < 1e-6f );
		REQUIRE( std::abs( d1.y - (-4.0f) ) < 1e-6f );
	}

	SECTION( "evalQuadraticBezierDeriv: Midpoint" )
	{
		vec2 p[3] = { vec2( 0, 0 ), vec2( 1, 2 ), vec2( 2, 0 ) };
		// At t=0.5: 2*(0.5*(p1-p0) + 0.5*(p2-p1)) = 2*0.5*((1,2)+(1,-2)) = (2, 0)
		vec2 dmid = evalQuadraticBezierDeriv( p, 0.5f );
		REQUIRE( std::abs( dmid.x - 2.0f ) < 1e-6f );
		REQUIRE( std::abs( dmid.y ) < 1e-6f );
	}

	SECTION( "evalCubicBezier: Endpoints" )
	{
		vec2 p[4] = { vec2( 0, 0 ), vec2( 1, 2 ), vec2( 3, 2 ), vec2( 4, 0 ) };
		vec2 p0 = evalCubicBezier( p, 0.0f );
		vec2 p1 = evalCubicBezier( p, 1.0f );
		REQUIRE( glm::length( p0 - p[0] ) < 1e-6f );
		REQUIRE( glm::length( p1 - p[3] ) < 1e-6f );
	}

	SECTION( "evalCubicBezier: Midpoint" )
	{
		// Symmetric S-curve
		vec2 p[4] = { vec2( 0, 0 ), vec2( 0, 1 ), vec2( 1, 1 ), vec2( 1, 0 ) };
		vec2 mid = evalCubicBezier( p, 0.5f );
		// At t=0.5 for this symmetric curve, mid.x = 0.5, mid.y = 0.75
		// B(0.5) = 0.125*(0,0) + 0.375*(0,1) + 0.375*(1,1) + 0.125*(1,0)
		//        = (0,0) + (0, 0.375) + (0.375, 0.375) + (0.125, 0) = (0.5, 0.75)
		REQUIRE( std::abs( mid.x - 0.5f ) < 1e-6f );
		REQUIRE( std::abs( mid.y - 0.75f ) < 1e-6f );
	}

	SECTION( "evalCubicBezier: Double precision" )
	{
		dvec2 p[4] = { dvec2( 0, 0 ), dvec2( 0, 1 ), dvec2( 1, 1 ), dvec2( 1, 0 ) };
		dvec2 mid = evalCubicBezier( p, 0.5 );
		REQUIRE( std::abs( mid.x - 0.5 ) < 1e-12 );
		REQUIRE( std::abs( mid.y - 0.75 ) < 1e-12 );
	}

	SECTION( "evalCubicBezierDeriv: Endpoints" )
	{
		vec2 p[4] = { vec2( 0, 0 ), vec2( 1, 2 ), vec2( 3, 2 ), vec2( 4, 0 ) };
		// Derivative at t=0: 3*(p1-p0) = 3*(1,2) = (3, 6)
		vec2 d0 = evalCubicBezierDeriv( p, 0.0f );
		REQUIRE( std::abs( d0.x - 3.0f ) < 1e-6f );
		REQUIRE( std::abs( d0.y - 6.0f ) < 1e-6f );
		// Derivative at t=1: 3*(p3-p2) = 3*(1,-2) = (3, -6)
		vec2 d1 = evalCubicBezierDeriv( p, 1.0f );
		REQUIRE( std::abs( d1.x - 3.0f ) < 1e-6f );
		REQUIRE( std::abs( d1.y - (-6.0f) ) < 1e-6f );
	}

	SECTION( "evalCubicBezierDeriv: Line segment" )
	{
		// Cubic representing a straight line: constant derivative
		vec2 p[4] = { vec2( 0, 0 ), vec2( 1, 1 ), vec2( 2, 2 ), vec2( 3, 3 ) };
		vec2 d0 = evalCubicBezierDeriv( p, 0.0f );
		vec2 d5 = evalCubicBezierDeriv( p, 0.5f );
		vec2 d1 = evalCubicBezierDeriv( p, 1.0f );
		// For a line, derivative is constant: 3*(1,1) = (3, 3)
		REQUIRE( glm::length( d0 - vec2( 3, 3 ) ) < 1e-6f );
		REQUIRE( glm::length( d5 - vec2( 3, 3 ) ) < 1e-6f );
		REQUIRE( glm::length( d1 - vec2( 3, 3 ) ) < 1e-6f );
	}

	SECTION( "evalCubicBezierDeriv: Double precision" )
	{
		dvec2 p[4] = { dvec2( 0, 0 ), dvec2( 1, 2 ), dvec2( 3, 2 ), dvec2( 4, 0 ) };
		dvec2 d0 = evalCubicBezierDeriv( p, 0.0 );
		REQUIRE( std::abs( d0.x - 3.0 ) < 1e-12 );
		REQUIRE( std::abs( d0.y - 6.0 ) < 1e-12 );
	}

	SECTION( "calcCubicBezierArcLength: Straight line" )
	{
		// A cubic that is actually a straight line from (0,0) to (3,4)
		// Arc length should be exactly 5 (3-4-5 triangle)
		vec2 p[4] = { vec2( 0, 0 ), vec2( 1, 4.0f / 3.0f ), vec2( 2, 8.0f / 3.0f ), vec2( 3, 4 ) };
		float len = calcCubicBezierArcLength( p );
		REQUIRE( std::abs( len - 5.0f ) < 0.001f );
	}

	SECTION( "calcQuadraticBezierArcLength: Straight line" )
	{
		// A quadratic that is actually a straight line from (0,0) to (3,4)
		vec2 q[3] = { vec2( 0, 0 ), vec2( 1.5f, 2 ), vec2( 3, 4 ) };
		float len = calcQuadraticBezierArcLength( q );
		REQUIRE( std::abs( len - 5.0f ) < 0.001f );
	}

	SECTION( "calcCubicBezierTimeForDistance: Straight line" )
	{
		// For a straight line, t should be linear with arc length
		vec2 p[4] = { vec2( 0, 0 ), vec2( 1, 4.0f / 3.0f ), vec2( 2, 8.0f / 3.0f ), vec2( 3, 4 ) };
		float t_half = calcCubicBezierTimeForDistance( p, 2.5f );
		REQUIRE( std::abs( t_half - 0.5f ) < 0.001f );
	}

	SECTION( "calcQuadraticBezierTimeForDistance: Straight line" )
	{
		vec2 q[3] = { vec2( 0, 0 ), vec2( 1.5f, 2 ), vec2( 3, 4 ) };
		float t_half = calcQuadraticBezierTimeForDistance( q, 2.5f );
		REQUIRE( std::abs( t_half - 0.5f ) < 0.001f );
	}

	SECTION( "getClosestPointQuadraticT: Point on curve" )
	{
		vec2 q[3] = { vec2( 0, 0 ), vec2( 1, 2 ), vec2( 2, 0 ) };
		float distSq = -1.0f;
		float t = getClosestPointQuadraticT( q, vec2( 1, 1 ), &distSq );
		REQUIRE( std::abs( t - 0.5f ) < 1e-4f );
		REQUIRE( distSq < 1e-6f );
	}

	SECTION( "getClosestPointQuadraticT: Double precision" )
	{
		dvec2 q[3] = { dvec2( 0, 0 ), dvec2( 1, 2 ), dvec2( 2, 0 ) };
		double distSq = -1.0;
		double t = getClosestPointQuadraticT( q, dvec2( 1, 1 ), &distSq );
		REQUIRE( std::abs( t - 0.5 ) < 1e-10 );
		REQUIRE( distSq < 1e-12 );
	}

	SECTION( "calcCubicBezierArcLength: Double precision" )
	{
		dvec2 p[4] = { dvec2( 0, 0 ), dvec2( 1, 4.0 / 3.0 ), dvec2( 2, 8.0 / 3.0 ), dvec2( 3, 4 ) };
		double len = calcCubicBezierArcLength( p );
		REQUIRE( std::abs( len - 5.0 ) < 0.001 );
	}

	SECTION( "calcQuadraticBezierArcLength: Double precision" )
	{
		dvec2 q[3] = { dvec2( 0, 0 ), dvec2( 1.5, 2 ), dvec2( 3, 4 ) };
		double len = calcQuadraticBezierArcLength( q );
		REQUIRE( std::abs( len - 5.0 ) < 0.001 );
	}

	SECTION( "calcCubicBezierTimeForDistance: Double precision" )
	{
		dvec2 p[4] = { dvec2( 0, 0 ), dvec2( 1, 4.0 / 3.0 ), dvec2( 2, 8.0 / 3.0 ), dvec2( 3, 4 ) };
		double t_half = calcCubicBezierTimeForDistance( p, 2.5 );
		REQUIRE( std::abs( t_half - 0.5 ) < 0.001 );
	}

	SECTION( "calcQuadraticBezierTimeForDistance: Double precision" )
	{
		dvec2 q[3] = { dvec2( 0, 0 ), dvec2( 1.5, 2 ), dvec2( 3, 4 ) };
		double t_half = calcQuadraticBezierTimeForDistance( q, 2.5 );
		REQUIRE( std::abs( t_half - 0.5 ) < 0.001 );
	}

	SECTION( "floatToHalf and halfToFloat: Known IEEE-754 values" )
	{
		REQUIRE( floatToHalf(  0.0f ).u == 0x0000 );
		REQUIRE( floatToHalf( -0.0f ).u == 0x8000 );
		REQUIRE( floatToHalf(  1.0f ).u == 0x3c00 );
		REQUIRE( floatToHalf( -1.0f ).u == 0xbc00 );
		REQUIRE( floatToHalf(  0.5f ).u == 0x3800 );
		REQUIRE( floatToHalf( -2.0f ).u == 0xc000 );
		REQUIRE( floatToHalf(  65504.0f ).u == 0x7bff ); // max finite half
		REQUIRE( floatToHalf(  65520.0f ).u == 0x7c00 ); // overflow to +Inf
		REQUIRE( floatToHalf( -65520.0f ).u == 0xfc00 ); // overflow to -Inf
		REQUIRE( floatToHalf(  std::ldexp( 1.0f, -14 ) ).u == 0x0400 ); // smallest normal
		REQUIRE( floatToHalf(  std::ldexp( 1.0f, -24 ) ).u == 0x0001 ); // smallest subnormal
		REQUIRE( floatToHalf( -std::ldexp( 1.0f, -24 ) ).u == 0x8001 );
		REQUIRE( floatToHalf(  std::numeric_limits<float>::infinity() ).u == 0x7c00 );
		REQUIRE( floatToHalf( -std::numeric_limits<float>::infinity() ).u == 0xfc00 );

		half_float qnan = floatToHalf( std::numeric_limits<float>::quiet_NaN() );
		REQUIRE( ( qnan.u & 0x7c00 ) == 0x7c00 );
		REQUIRE( ( qnan.u & 0x03ff ) != 0 );

		REQUIRE( halfToFloat( half_float{ 0x0000 } ) == 0.0f );
		REQUIRE( ! std::signbit( halfToFloat( half_float{ 0x0000 } ) ) );
		REQUIRE( halfToFloat( half_float{ 0x8000 } ) == 0.0f );
		REQUIRE( std::signbit( halfToFloat( half_float{ 0x8000 } ) ) );
		REQUIRE( halfToFloat( half_float{ 0x3c00 } ) == 1.0f );
		REQUIRE( halfToFloat( half_float{ 0xc000 } ) == -2.0f );
		REQUIRE( halfToFloat( half_float{ 0x7bff } ) == 65504.0f );
		REQUIRE( halfToFloat( half_float{ 0x0400 } ) == std::ldexp( 1.0f, -14 ) );
		REQUIRE( halfToFloat( half_float{ 0x0001 } ) == std::ldexp( 1.0f, -24 ) );
		REQUIRE( std::isinf( halfToFloat( half_float{ 0x7c00 } ) ) );
		REQUIRE( std::isnan( halfToFloat( half_float{ 0x7e00 } ) ) );
	}

	SECTION( "floatToHalf and halfToFloat: Exhaustive 16-bit round-trip" )
	{
		int mismatches = 0;
		for( uint32_t bits = 0; bits <= 0xffffu; ++bits ) {
			half_float h{ static_cast<uint16_t>( bits ) };
			float f = halfToFloat( h );
			const bool isHalfNan = ( ( bits & 0x7c00u ) == 0x7c00u ) && ( ( bits & 0x03ffu ) != 0 );
			if( isHalfNan ) {
				if( ! std::isnan( f ) )
					++mismatches;
				half_float back = floatToHalf( f );
				if( ( back.u & 0x7c00u ) != 0x7c00u || ( back.u & 0x03ffu ) == 0 )
					++mismatches;
			}
			else {
				if( floatToHalf( f ).u != h.u )
					++mismatches;
			}
		}
		REQUIRE( mismatches == 0 );
	}
}

TEST_CASE( "Area" )
{
	SECTION( "intersects is symmetric and matches half-open pixel containment" )
	{
		Area a( 0, 0, 10, 10 );
		Area rightAdj( 10, 0, 20, 10 );
		Area bottomAdj( 0, 10, 10, 20 );
		Area cornerAdj( 10, 10, 20, 20 );
		Area overlap( 9, 9, 20, 20 );
		Area emptyInside( 5, 5, 5, 10 );
		Area emptyZero( 0, 0, 0, 0 );

		REQUIRE_FALSE( a.intersects( rightAdj ) );
		REQUIRE_FALSE( rightAdj.intersects( a ) );
		REQUIRE_FALSE( a.intersects( bottomAdj ) );
		REQUIRE_FALSE( bottomAdj.intersects( a ) );
		REQUIRE_FALSE( a.intersects( cornerAdj ) );
		REQUIRE_FALSE( cornerAdj.intersects( a ) );

		REQUIRE( a.intersects( overlap ) );
		REQUIRE( overlap.intersects( a ) );

		REQUIRE_FALSE( a.intersects( emptyInside ) );
		REQUIRE_FALSE( emptyInside.intersects( a ) );
		REQUIRE_FALSE( emptyZero.intersects( emptyZero ) );

		int mismatches = 0;
		for( int32_t ax1 = -1; ax1 <= 2; ++ax1 )
			for( int32_t ax2 = ax1; ax2 <= 2; ++ax2 )
				for( int32_t ay1 = -1; ay1 <= 2; ++ay1 )
					for( int32_t ay2 = ay1; ay2 <= 2; ++ay2 ) {
						Area p( ax1, ay1, ax2, ay2 );
						for( int32_t bx1 = -1; bx1 <= 2; ++bx1 )
							for( int32_t bx2 = bx1; bx2 <= 2; ++bx2 )
								for( int32_t by1 = -1; by1 <= 2; ++by1 )
									for( int32_t by2 = by1; by2 <= 2; ++by2 ) {
										Area q( bx1, by1, bx2, by2 );
										bool common = false;
										for( int32_t x = -1; x < 2 && ! common; ++x )
											for( int32_t y = -1; y < 2 && ! common; ++y )
												if( p.contains( ivec2( x, y ) ) && q.contains( ivec2( x, y ) ) )
													common = true;
										if( p.intersects( q ) != common || p.intersects( q ) != q.intersects( p ) )
											++mismatches;
									}
					}
		REQUIRE( mismatches == 0 );
	}

	SECTION( "proportionalFit handles zero-size inputs and avoids int32 overflow" )
	{
		Area dst( 10, 20, 110, 80 );
		REQUIRE( Area::proportionalFit( Area( 0, 0, 0, 0 ), dst, false, false ) == Area( 10, 20, 10, 20 ) );
		REQUIRE( Area::proportionalFit( Area( 0, 0, 0, 10 ), dst, true, false ) == Area( 60, 50, 60, 50 ) );
		REQUIRE( Area::proportionalFit( Area( 0, 0, 10, 0 ), dst, true, true ) == Area( 60, 50, 60, 50 ) );
		REQUIRE( Area::proportionalFit( Area( 0, 0, 100, 50 ), Area( 10, 20, 10, 80 ), true, true ) == Area( 10, 50, 10, 50 ) );

		// Wide & tall large areas that previously overflowed 32-bit multiplication
		REQUIRE( Area::proportionalFit( Area( 0, 0, 50000, 50000 ), Area( 0, 0, 50000, 40000 ), false, false ) == Area( 0, 0, 40000, 40000 ) );
		REQUIRE( Area::proportionalFit( Area( 0, 0, 40000, 60000 ), Area( 0, 0, 50000, 60000 ), false, false ) == Area( 0, 0, 40000, 60000 ) );
		REQUIRE( Area::proportionalFit( Area( 0, 0, 60000, 40000 ), Area( 0, 0, 60000, 30000 ), true, false ) == Area( 7500, 0, 52500, 30000 ) );
		REQUIRE( Area::proportionalFit( Area( 0, 0, 40000, 60000 ), Area( 0, 0, 30000, 60000 ), true, false ) == Area( 0, 7500, 30000, 52500 ) );
		REQUIRE( Area::proportionalFit( Area( 0, 0, 100, 50 ), dst, true, false ) == Area( 10, 25, 110, 75 ) );
	}
}
