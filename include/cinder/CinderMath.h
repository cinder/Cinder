/*
 Copyright (c) 2010, The Cinder Project
 All rights reserved.

 Portions Copyright (c) 2004, Laminar Research.
 Portions Copyright (c) 2018, Raph Levien (kurbo library, Apache-2.0 OR MIT).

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
#include "cinder/CinderGlm.h"

#include <cmath>
#include <climits>
#include <cfloat>
#include <limits>
#include <functional>
#include <vector>
#include <algorithm>
#if defined( CINDER_MSW )
	#undef min
	#undef max
#endif

namespace cinder {

template<typename T>
struct CI_API math
{
	static T	acos  (T x)		{return ::acos (double(x));}
	static T	asin  (T x)		{return ::asin (double(x));}
	static T	atan  (T x)		{return ::atan (double(x));}
	static T	atan2 (T y, T x)	{return ::atan2 (double(y), double(x));}
	static T	cos   (T x)		{return ::cos (double(x));}
	static T	sin   (T x)		{return ::sin (double(x));}
	static T	tan   (T x)		{return ::tan (double(x));}
	static T	cosh  (T x)		{return ::cosh (double(x));}
	static T	sinh  (T x)		{return ::sinh (double(x));}
	static T	tanh  (T x)		{return ::tanh (double(x));}
	static T	exp   (T x)		{return ::exp (double(x));}
	static T	log   (T x)		{return ::log (double(x));}
	static T	log10 (T x)		{return ::log10 (double(x));}
	static T	modf  (T x, T *iptr)
	{
		double ival;
		T rval( ::modf (double(x),&ival));
	*iptr = ival;
	return rval;
	}
	static T	pow   (T x, T y)	{return ::pow (double(x), double(y));}
	static T	sqrt  (T x)		{return ::sqrt (double(x));}
	static T	sqr   (T x)		{return x * x;}
#if defined( _MSC_VER )
	static T	cbrt( T x )		{ return ( x > 0 ) ? (::pow( x, 1.0 / 3.0 )) : (- ::pow( -x, 1.0 / 3.0 ) ); }
#else
	static T	cbrt( T x )		{ return ::cbrt( x ); }
#endif
	static T	ceil  (T x)		{return ::ceil (double(x));}
	static T	abs  (T x)		{return ::fabs (double(x));}
	static T	floor (T x)		{return ::floor (double(x));}
	static T	fmod  (T x, T y)	{return ::fmod (double(x), double(y));}
	static T	hypot (T x, T y)	{return ::hypot (double(x), double(y));}
	static T	signum (T x)		{return ( x >0.0 ) ? 1.0 : ( ( x < 0.0 ) ? -1.0 : 0.0 ); }
	static T	min(T x, T y)				{return ( x < y ) ? x : y; }
	static T	max(T x, T y)				{return ( x > y ) ? x : y; }
	static T	clamp(T x, T min=0, T max=1)	{return ( x < min ) ? min : ( ( x > max ) ? max : x );}
};


template<>
struct CI_API math<float>
{
	static float	acos  (float x)			{return ::acosf (x);}
	static float	asin  (float x)			{return ::asinf (x);}
	static float	atan  (float x)			{return ::atanf (x);}
	static float	atan2 (float y, float x)	{return ::atan2f (y, x);}
	static float	cos   (float x)			{return ::cosf (x);}
	static float	sin   (float x)			{return ::sinf (x);}
	static float	tan   (float x)			{return ::tanf (x);}
	static float	cosh  (float x)			{return ::coshf (x);}
	static float	sinh  (float x)			{return ::sinhf (x);}
	static float	tanh  (float x)			{return ::tanhf (x);}
	static float	exp   (float x)			{return ::expf (x);}
	static float	log   (float x)			{return ::logf (x);}
	static float	log10 (float x)			{return ::log10f (x);}
	static float	modf  (float x, float *y)	{return ::modff (x, y);}
	static float	pow   (float x, float y)	{return ::powf (x, y);}
	static float	sqrt  (float x)			{return ::sqrtf (x);}
	static float	sqr   (float x)			{return x * x;}
#if defined( _MSC_VER )
	static float	cbrt( float x )		{ return ( x > 0 ) ? (::powf( x, 1.0f / 3.0f )) : (- ::powf( -x, 1.0f / 3.0f ) ); }
#else
	static float	cbrt  (float x)			{ return ::cbrtf( x ); }	
#endif
	static float	ceil  (float x)			{return ::ceilf (x);}
	static float	abs   (float x)			{return ::fabsf (x);}
	static float	floor (float x)			{return ::floorf (x);}
	static float	fmod  (float x, float y)	{return ::fmodf (x, y);}
	#if !defined(_MSC_VER)
	static float	hypot (float x, float y)	{return ::hypotf (x, y);}
	#else
	static float hypot (float x, float y)	{return ::sqrtf(x*x + y*y);}
	#endif
	static float signum (float x)		{return ( x > 0.0f ) ? 1.0f : ( ( x < 0.0f ) ? -1.0f : 0.0f ); }
	static float min(float x, float y)					{return ( x < y ) ? x : y; }
	static float max(float x, float y)					{return ( x > y ) ? x : y; }
	static float clamp(float x, float min=0, float max=1)	{return ( x < min ) ? min : ( ( x > max ) ? max : x );}
};

#ifndef M_PI
#define M_PI           3.14159265358979323846
#endif

constexpr double EPSILON_VALUE = 4.37114e-05;
#define EPSILON EPSILON_VALUE

CI_API inline bool approxZero( float n, float epsilon = float(EPSILON_VALUE) )
{
	return std::abs( n ) < epsilon;
}

CI_API inline bool approxZero( double n, double epsilon = EPSILON_VALUE )
{
	return std::abs( n ) < epsilon;
}

CI_API inline float roundToZero( float n, float epsilon = float(EPSILON_VALUE) )
{
	return approxZero( n, epsilon ) ? 0.0f : n;
}

CI_API inline double roundToZero( double n, double epsilon = EPSILON_VALUE )
{
	return approxZero( n, epsilon ) ? 0.0 : n;
}

CI_API inline bool approxEqual( float a, float b, float epsilon = float(EPSILON_VALUE) )
{
	return std::abs( b - a ) < epsilon;
}

CI_API inline bool approxEqual( double a, double b, double epsilon = EPSILON_VALUE )
{
	return std::abs( b - a ) < epsilon;
}

CI_API inline bool approxEqualRelative( float a, float b, float maxRelDiff = float(EPSILON_VALUE) )
{
	// See: https://randomascii.wordpress.com/2012/02/25/comparing-floating-point-numbers-2012-edition/

	// Calculate the difference.
	const float diff = std::abs( a - b );

	// Find the largest.
	a = std::abs( a );
	b = std::abs( b );
	const float largest = ( b > a ) ? b : a;

	if( diff <= largest * maxRelDiff )
		return true;

	return false;
}

CI_API inline bool approxEqualRelative( double a, double b, double maxRelDiff = EPSILON_VALUE )
{
	// See: https://randomascii.wordpress.com/2012/02/25/comparing-floating-point-numbers-2012-edition/

	// Calculate the difference.
	const double diff = std::abs( a - b );

	// Find the largest.
	a = std::abs( a );
	b = std::abs( b );
	const double largest = ( b > a ) ? b : a;

	if( diff <= largest * maxRelDiff )
		return true;

	return false;
}

inline float toRadians( float x )
{
	return x * 0.017453292519943295769f; // ( x * PI / 180 )
}

inline double toRadians( double x )
{
	return x * 0.017453292519943295769; // ( x * PI / 180 )
}

inline float toDegrees( float x )
{
	return x * 57.295779513082321f; // ( x * 180 / PI )
}

inline double toDegrees( double x )
{
	return x * 57.295779513082321; // ( x * 180 / PI )
}

template<typename T, typename L>
T lerp( const T &a, const T &b, L factor )
{
	return a + ( b - a ) * factor;
}

template<typename T>
T lmap(T val, T inMin, T inMax, T outMin, T outMax)
{
	return outMin + ((outMax - outMin) * (val - inMin)) / (inMax - inMin);
}

template<typename T, typename L>
T bezierInterp( T a, T b, T c, T d, L t)
{
    L t1 = static_cast<L>(1.0) - t;
    return a*(t1*t1*t1) + b*(3*t*t1*t1) + c*(3*t*t*t1) + d*(t*t*t);
}

template<typename T, typename L>
T bezierInterpRef( const T &a, const T &b, const T &c, const T &d, L t)
{
    L t1 = static_cast<L>(1.0) - t;
    return a*(t1*t1*t1) + b*(3*t*t1*t1) + c*(3*t*t*t1) + d*(t*t*t);
}

template<typename T>
T constrain( T val, T minVal, T maxVal )
{
	if( val < minVal ) return minVal;
	else if( val > maxVal ) return maxVal;
	else return val;
}

//! Returns the fractional part of \a x, calculated as `x - floor( x )`
template<typename T>
T fract( T x )
{
	return x - math<T>::floor( x );
}

// Don Hatch's version of sin(x)/x, which is accurate for very small x.
// Returns 1 for x == 0.
template <class T>
T sinx_over_x( T x )
{
    if( x * x < 1.19209290E-07F )
	return T( 1 );
    else
	return math<T>::sin( x ) / x;
}

// There are faster techniques for this, but this is portable
inline uint32_t log2floor( uint32_t x )
{
    uint32_t result = 0;
    while( x >>= 1 )
        ++result;

    return result;
}

inline uint32_t log2ceil( uint32_t x )
{
	uint32_t isNotPowerOf2 = (x & (x - 1));
	return ( isNotPowerOf2 ) ? (log2floor( x ) + 1) : log2floor( x );
}

inline uint32_t nextPowerOf2( uint32_t x )
{
    x |= (x >> 1);
    x |= (x >> 2);
    x |= (x >> 4);
    x |= (x >> 8);
    x |= (x >> 16);
    return(x+1);
}

//! Returns true if \a x is a power of two, false otherwise.
inline bool isPowerOf2( size_t x )
{
	return ( x & ( x - 1 ) ) == 0;
}

template<typename T>
inline int solveLinear( T a, T b, T result[1] )
{
	if( a == 0 ) return (b == 0 ? -1 : 0 );
	result[0] = -b / a;
	return 1;
}

template<typename T>
inline int solveQuadratic( T a, T b, T c, T result[2] )
{
	if( a == 0 ) return solveLinear( b, c, result );

	T radical = b * b - 4 * a * c;
	if( radical < 0 ) return 0;

	if( radical == 0 ) {
		result[0] = -b / (2 * a);
		return 1;
	}

	T srad = math<T>::sqrt( radical );
	result[0] = ( -b - srad ) / (2 * a);
	result[1] = ( -b + srad ) / (2 * a);
	if( a < 0 ) std::swap( result[0], result[1] );
	return 2;
}

template<typename T,int ORDER>
T rombergIntegral( T a, T b, const std::function<T(T)> &SPEEDFN )
{
	static_assert(ORDER > 2, "ORDER must be greater than 2" );
	T rom[2][ORDER];
	T half = b - a;

	rom[0][0] = ((T)0.5) * half * ( SPEEDFN(a)+SPEEDFN(b) );
	for( int i0=2, iP0=1; i0 <= ORDER; i0++, iP0 *= 2, half *= (T)0.5) {
		// approximations via the trapezoid rule
		T sum = 0;
		for( int i1 = 1; i1 <= iP0; i1++ )
			sum += SPEEDFN(a + half*(i1-((T)0.5)));

		// Richardson extrapolation
		rom[1][0] = ((T)0.5)*(rom[0][0] + half*sum);
		for( int i2 = 1, iP2 = 4; i2 < i0; i2++, iP2 *= 4 )
			rom[1][i2] = (iP2*rom[1][i2-1] - rom[0][i2-1])/(iP2-1);
		for( int i1 = 0; i1 < i0; i1++ )
			rom[0][i1] = rom[1][i1];
	}

	return rom[0][ORDER-1];
}

template<typename T>
CI_API int solveCubic( T a, T b, T c, T d, T result[3] );

//! Returns the closest point to \a testPoint on the boundary of the ellipse defined by \a center, \a axisA and \a axisB. Algorithm due to David Eberly, http://www.geometrictools.com/Documentation/DistancePointEllipseEllipsoid.pdf
CI_API glm::vec2 getClosestPointEllipse( const glm::vec2& center, const glm::vec2& axisA, const glm::vec2& axisB, const glm::vec2& testPoint );

//! Returns the closest point to \a testPoint on the line defined by the 2 \a controlPoints.
template<typename T>
CI_API glm::tvec2<T, glm::defaultp> getClosestPointLinear( const glm::tvec2<T, glm::defaultp> *controlPoints, const glm::tvec2<T, glm::defaultp> &testPoint );
//! Returns the closest point to \a testPoint on the line defined by the control points \a p0 and \a p1.
template<typename T>
glm::tvec2<T, glm::defaultp>		getClosestPointLinear( const glm::tvec2<T, glm::defaultp> &p0, const glm::tvec2<T, glm::defaultp> &p1, const glm::tvec2<T, glm::defaultp> &testPoint )
{
	glm::tvec2<T, glm::defaultp> controlPoints[] = { p0, p1 };
	return getClosestPointLinear<T>( controlPoints, testPoint );
}

//! Returns the closest point to \a testPoint on the quadratic curve defined by the 3 \a controlPoints. Algorithm due to Olivier Besson, http://blog.gludion.com/2009/08/distance-to-quadratic-bezier-curve.html
template<typename T>
CI_API glm::tvec2<T, glm::defaultp> getClosestPointQuadratic( const glm::tvec2<T, glm::defaultp> *controlPoints, const glm::tvec2<T, glm::defaultp> &testPoint );
//! Returns the closest point to \a testPoint on the quadratic curve defined by the control points \a p0, \a p1 and \a p2. Algorithm due to Olivier Besson, http://blog.gludion.com/2009/08/distance-to-quadratic-bezier-curve.html
template<typename T>
	glm::tvec2<T, glm::defaultp>		getClosestPointQuadratic( const glm::tvec2<T, glm::defaultp> &p0, const glm::tvec2<T, glm::defaultp> &p1, const glm::tvec2<T, glm::defaultp> &p2, const glm::tvec2<T, glm::defaultp> &testPoint )
	{
		glm::tvec2<T, glm::defaultp> controlPoints[] = { p0, p1, p2 };
		return getClosestPointQuadratic<T>( controlPoints, testPoint );
	}

	// Forward declaration used by getClosestPointQuadraticT().
	template<typename T>
	inline int solveCubicStable( T c0, T c1, T c2, T c3, T result[3] );
	
	//! Returns the parameter t in [0,1] of the closest point on the quadratic curve defined by \a q to \a testPoint.
	//! Also returns the squared distance via \a outDistanceSq if non-null.
	template<typename T>
	inline T getClosestPointQuadraticT( const glm::tvec2<T> q[3], const glm::tvec2<T>& testPoint, T* outDistanceSq = nullptr )
{
	// Solve for critical points where dot(curve(t) - testPoint, curve'(t)) = 0
	// This is a cubic equation in t
	glm::tvec2<T> d0 = q[1] - q[0];
	glm::tvec2<T> d1 = q[0] + q[2] - T( 2 ) * q[1];
	glm::tvec2<T> d = q[0] - testPoint;

	T c0 = glm::dot( d, d0 );
	T c1 = T( 2 ) * glm::dot( d0, d0 ) + glm::dot( d, d1 );
	T c2 = T( 3 ) * glm::dot( d1, d0 );
	T c3 = glm::dot( d1, d1 );

	T roots[3];
	int nRoots = solveCubicStable( c0, c1, c2, c3, roots );

	T bestT = T( 0 );
	T bestDistSq = glm::dot( q[0] - testPoint, q[0] - testPoint );
	bool needEnds = ( nRoots == 0 );

	for( int i = 0; i < nRoots; ++i ) {
		T t = roots[i];
		if( t >= T( 0 ) && t <= T( 1 ) ) {
			T mt = T( 1 ) - t;
			glm::tvec2<T> pt = mt * mt * q[0] + T( 2 ) * mt * t * q[1] + t * t * q[2];
			T distSq = glm::dot( pt - testPoint, pt - testPoint );
			if( distSq < bestDistSq ) {
				bestDistSq = distSq;
				bestT = t;
			}
		}
		else {
			needEnds = true;
		}
	}

	if( needEnds ) {
		T distSq0 = glm::dot( q[0] - testPoint, q[0] - testPoint );
		if( distSq0 < bestDistSq ) {
			bestDistSq = distSq0;
			bestT = T( 0 );
		}

		T distSq1 = glm::dot( q[2] - testPoint, q[2] - testPoint );
		if( distSq1 < bestDistSq ) {
			bestDistSq = distSq1;
			bestT = T( 1 );
		}
	}

	if( outDistanceSq ) {
		*outDistanceSq = bestDistSq;
	}
	return bestT;
}

//! Returns the closest point to \a testPoint on the cubic curve defined by the 4 \a controlPoints. Algorithm due to Philip J. Schneider, https://github.com/erich666/GraphicsGems/blob/master/gems/NearestPoint.c
template<typename T>
CI_API glm::tvec2<T, glm::defaultp> getClosestPointCubic( const glm::tvec2<T, glm::defaultp> *controlPoints, const glm::tvec2<T, glm::defaultp> &testPoint );
//! Returns the closest point to \a testPoint on the cubic curve defined by the control points \a p0, \a p1, \a p2 and \a p3. Algorithm due to Philip J. Schneider, https://github.com/erich666/GraphicsGems/blob/master/gems/NearestPoint.c
template<typename T>
glm::tvec2<T, glm::defaultp>		getClosestPointCubic( const glm::tvec2<T, glm::defaultp> &p0, const glm::tvec2<T, glm::defaultp> &p1, const glm::tvec2<T, glm::defaultp> &p2, const glm::tvec2<T, glm::defaultp> &p3, const glm::tvec2<T, glm::defaultp> &testPoint )
{
	glm::tvec2<T, glm::defaultp> controlPoints[] = { p0, p1, p2, p3 };
	return getClosestPointCubic<T>( controlPoints, testPoint );
}

//! 2D cross product (returns scalar z-component of 3D cross product)
template<typename T>
inline T cross2d( const glm::tvec2<T>& a, const glm::tvec2<T>& b )
{
	return a.x * b.y - a.y * b.x;
}

//! Perpendicular vector (90 degree counter-clockwise rotation)
template<typename T>
inline glm::tvec2<T> perp( const glm::tvec2<T>& v )
{
	return glm::tvec2<T>( -v.y, v.x );
}

// Numerically Stable Polynomial Solvers
// Ported from kurbo (https://github.com/linebender/kurbo) by Raph Levien.
//
// These "Stable" variants complement the existing solveQuadratic() and solveCubic()
// functions with improved numerical stability for edge cases:
//
// solveQuadratic(a,b,c):  Solves ax² + bx + c = 0 using the classic quadratic formula.
//                         Simple and fast, but can suffer from catastrophic cancellation
//                         when -b and √(b²-4ac) are nearly equal.
//
// solveQuadraticStable(): Uses the "citardauq" formula which avoids cancellation by
//                         computing one root via the standard formula and the other via
//                         Vieta's formula (c/q). Uses copysign() to always add terms of
//                         the same sign in the discriminant.
//                         Reference: https://math.stackexchange.com/questions/866331
//                         See also: Press et al., "Numerical Recipes" §5.6
//
// solveCubicStable():     Uses Jim Blinn's method which is more numerically robust than
//                         Cardano's formula, especially for the "three real roots" case
//                         where it uses trigonometric identities instead of complex cube roots.
//                         Reference: https://momentsingraphics.de/CubicRoots.html
//                         Based on: Blinn, "How to Solve a Cubic Equation" (IEEE CG&A 2006-2007)
//
// Note: Coefficient order differs - stable versions use c0 + c1*x + c2*x² form
//       (constant term first), while the original uses ax² + bx + c form.

//! Solve quadratic c0 + c1*x + c2*x² = 0 using numerically stable "citardauq" formula.
//! Avoids catastrophic cancellation that can occur with the classic quadratic formula.
//! Returns number of real roots (0, 1, or 2). Results sorted in ascending order.
//! @see solveQuadratic() for the classic formula (faster but less stable)
template<typename T>
inline int solveQuadraticStable( T c0, T c1, T c2, T result[2] )
{
	if( ! std::isfinite( c0 ) || ! std::isfinite( c1 ) || ! std::isfinite( c2 ) ) {
		return 0;
	}

	if( c2 == T( 0 ) ) {
		if( c1 == T( 0 ) ) {
			return 0;
		}
		T root = -c0 / c1;
		if( ! std::isfinite( root ) ) {
			return 0;
		}
		result[0] = root;
		return 1;
	}

	if( c0 == T( 0 ) ) {
		if( c1 == T( 0 ) ) {
			result[0] = T( 0 );
			return 1;
		}
		T other = -c1 / c2;
		if( ! std::isfinite( other ) ) {
			result[0] = T( 0 );
			return 1;
		}
		result[0] = T( 0 );
		result[1] = other;
		if( result[0] > result[1] ) {
			std::swap( result[0], result[1] );
		}
		return 2;
	}

	// Reduced form: a*x^2 + 2*h*x + c = 0, discriminant = h^2 - a*c.
	// Using h = 0.5*b avoids multiplying by 4 and preserves exact binary precision.
	T a = c2;
	T h = T( 0.5 ) * c1;
	T c = c0;

	// Kahan's FMA-compensated h*h - a*c (preserves exact sign under catastrophic cancellation).
	auto compensatedDisc = []( T aVal, T hVal, T cVal, T& acOut ) -> T {
		acOut = aVal * cVal;
		T acErr = std::fma( -aVal, cVal, acOut );
		return std::fma( hVal, hVal, -acOut ) + acErr;
	};

	T			h2 = h * h;
	T			ac = T( 0 );
	T			disc = compensatedDisc( a, h, c, ac );
	constexpr T eps = std::numeric_limits<T>::epsilon();
	constexpr T safeProductFloor = std::numeric_limits<T>::min() / ( eps * eps );
	bool		overflow = ! std::isfinite( disc ) || ! std::isfinite( h2 );
	bool		underflow = std::max( h2, std::abs( ac ) ) < safeProductFloor;

	int scale = 0;
	if( overflow || underflow ) {
		// Exact power-of-2 exponent shift (zero mantissa rounding) centered on max(exp(h), (exp(a)+exp(c))/2).
		int expA = 0, expC = 0;
		static_cast<void>( std::frexp( c2, &expA ) );
		static_cast<void>( std::frexp( c0, &expC ) );
		scale = ( expA + expC ) / 2;
		int maxExpVal = std::max( expA, expC );
		if( c1 != T( 0 ) ) {
			int expB = 0;
			static_cast<void>( std::frexp( c1, &expB ) );
			int expH = expB - 1;
			if( expH > scale ) {
				scale = expH;
			}
			if( expH > maxExpVal ) {
				maxExpVal = expH;
			}
		}
		// Never scale up so far that the largest coefficient overflows, and never scale down on underflow.
		int minScale = maxExpVal - ( std::numeric_limits<T>::max_exponent - 4 );
		if( scale < minScale ) {
			scale = minScale;
		}
		if( ! overflow && scale > 0 ) {
			scale = 0;
		}
		if( scale != 0 ) {
			a = std::ldexp( c2, -scale );
			h = std::ldexp( c1, -scale - 1 );
			c = std::ldexp( c0, -scale );
			disc = compensatedDisc( a, h, c, ac );
		}
		if( ! std::isfinite( disc ) ) {
			return 0;
		}
	}

	if( disc < T( 0 ) ) {
		return 0;
	}

	if( disc == T( 0 ) ) {
		T root = -h / a;
		if( ! std::isfinite( root ) ) {
			return 0;
		}
		result[0] = root;
		return 1;
	}

	// Citardauq formula for a*x^2 + 2*h*x + c = 0:
	// q = -(h + sign(h)*sqrt(h^2 - a*c)), roots are (q*2^scale)/c2 and c0/(q*2^scale)
	T q = -( h + std::copysign( std::sqrt( disc ), h ) );
	T r0, r1;
	if( scale == 0 ) {
		r0 = q / a;
		r1 = c / q;
	}
	else {
		T qFull = std::ldexp( q, scale );
		if( std::isfinite( qFull ) && std::abs( qFull ) >= std::numeric_limits<T>::min() ) {
			r0 = qFull / c2;
			r1 = c0 / qFull;
		}
		else {
			int s1 = scale / 2;
			int s2 = scale - s1;
			T	qHalf = std::ldexp( q, s1 );
			r0 = std::ldexp( qHalf / c2, s2 );
			r1 = std::ldexp( c0 / qHalf, -s2 );
		}
	}

	int count = 0;
	if( std::isfinite( r0 ) ) {
		result[count++] = r0;
	}
	if( std::isfinite( r1 ) ) {
		result[count++] = r1;
	}

	if( count == 2 && result[0] > result[1] ) {
		std::swap( result[0], result[1] );
	}

	return count;
}

//! Solve cubic c0 + c1*x + c2*x² + c3*x³ = 0 using Blinn's method (ported from kurbo::solve_cubic).
//! More numerically stable than Cardano's formula, especially for three real roots.
//! Returns number of real roots (0, 1, 2, or 3). Results sorted in ascending order.
//! Guards against non-finite inputs, intermediate discriminant overflows, and near-triple-root NaNs.
//! Based on Jim Blinn's "How to Solve a Cubic Equation" (IEEE CG&A 2006-2007).
//! @see solveCubic() for the classic Cardano formula
template<typename T>
inline int solveCubicStable( T c0, T c1, T c2, T c3, T result[3] )
{
	if( ! std::isfinite( c0 ) || ! std::isfinite( c1 ) || ! std::isfinite( c2 ) || ! std::isfinite( c3 ) ) {
		return 0;
	}

	constexpr T ONETHIRD = T( 1.0 / 3.0 );

	T c3_recip = T( 1.0 ) / c3;
	T scaled_c2 = c2 * ( ONETHIRD * c3_recip );
	T scaled_c1 = c1 * ( ONETHIRD * c3_recip );
	T scaled_c0 = c0 * c3_recip;

	if( ! std::isfinite( scaled_c0 ) || ! std::isfinite( scaled_c1 ) || ! std::isfinite( scaled_c2 ) ) {
		return solveQuadraticStable( c0, c1, c2, result );
	}

	// Blinn's d-form coefficients (using FMA as in kurbo::solve_cubic)
	T d0 = std::fma( -scaled_c2, scaled_c2, scaled_c1 );
	T d1 = std::fma( -scaled_c1, scaled_c2, scaled_c0 );
	T d2 = scaled_c2 * scaled_c0 - scaled_c1 * scaled_c1;

	T d = T( 4.0 ) * d0 * d2 - d1 * d1;  // Discriminant
	T de = std::fma( T( -2.0 ) * scaled_c2, d0, d1 );

	// Guard against intermediate overflow (e.g. nearly-quadratic cubics with tiny c3 like 1e-160).
	// When d0 < 0 and de are finite (and not nearly-quadratic), cos(3*th) = -de / (2*(-d0)^(3/2))
	// avoids overflowing d2 or d and stays exact in the three-root branch whenever |cos(3*th)| < 1.
	T cos3Th = T( 0 );
	bool useAcos = false;
	if( ! std::isfinite( d0 ) || ! std::isfinite( d1 ) || ! std::isfinite( d2 ) || ! std::isfinite( de ) || ! std::isfinite( d ) ) {
		if( std::isfinite( d0 ) && d0 < T( 0 ) && std::isfinite( de ) && d0 != -scaled_c2 * scaled_c2 ) {
			cos3Th = ( -de / ( -d0 ) ) / ( T( 2.0 ) * std::sqrt( -d0 ) );
			useAcos = ( std::isfinite( cos3Th ) && std::abs( cos3Th ) < T( 1.0 ) );
		}
		if( ! useAcos ) {
			return solveQuadraticStable( c0, c1, c2, result );
		}
	}

	// When d0 > 0, the depressed cubic t³ + 3*d0*t + de is strictly increasing and has a single real root;
	// routing it here also avoids std::sqrt(-d0) NaNs when d rounds to >= 0 near a triple root.
	if( ! useAcos && ( d < T( 0 ) || d0 > T( 0 ) ) ) {
		// One real root - use Cardano-like formula
		T sq = std::sqrt( std::max( T( 0 ), T( -0.25 ) * d ) );
		T r = T( -0.5 ) * de;
		T t1 = std::cbrt( r + sq ) + std::cbrt( r - sq );
		result[0] = t1 - scaled_c2;
		return 1;
	}
	else if( ! useAcos && d == T( 0 ) ) {
		// Two real roots (one repeated)
		T t1 = std::copysign( std::sqrt( std::max( T( 0 ), -d0 ) ), de );
		result[0] = t1 - scaled_c2;
		result[1] = T( -2.0 ) * t1 - scaled_c2;
		if( result[0] > result[1] ) {
			std::swap( result[0], result[1] );
		}
		return 2;
	}
	else {
		// Three real roots - use trigonometric method to avoid complex arithmetic
		T th = ( useAcos ? std::acos( cos3Th ) : std::atan2( std::sqrt( d ), -de ) ) * ONETHIRD;
		T th_cos = std::cos( th );
		T th_sin = std::sin( th );
		T ss3 = th_sin * std::sqrt( T( 3.0 ) );
		T t = T( 2.0 ) * std::sqrt( std::max( T( 0 ), -d0 ) );

		result[0] = std::fma( t, th_cos, -scaled_c2 );
		result[1] = std::fma( t, T( 0.5 ) * ( -th_cos + ss3 ), -scaled_c2 );
		result[2] = std::fma( t, T( 0.5 ) * ( -th_cos - ss3 ), -scaled_c2 );

		if( result[0] > result[1] ) {
			std::swap( result[0], result[1] );
		}
		if( result[1] > result[2] ) {
			std::swap( result[1], result[2] );
		}
		if( result[0] > result[1] ) {
			std::swap( result[0], result[1] );
		}
		return 3;
	}
}

//! ITP (Interpolate-Truncate-Project) root finding. Finds x in [\a a, \a b] where f(x) = 0.
//! Hybrid bisection/regula-falsi with guaranteed worst-case convergence. Requires \a ya = f(a) < 0 and \a yb = f(b) > 0.
//! Ported from kurbo (including PR #609 epsilon robustness). Reference: https://en.wikipedia.org/wiki/ITP_Method
template<typename T, typename F>
inline T solveItp( F&& f, T a, T b, T epsilon, int n0, T k1, T ya, T yb )
{
	auto midpoint = []( T lo, T hi ) -> T {
		T sum = lo + hi;
		return std::isfinite( sum ) ? ( T( 0.5 ) * sum ) : ( T( 0.5 ) * lo + T( 0.5 ) * hi );
	};
	auto halfSpan = []( T lo, T hi ) -> T {
		T diff = hi - lo;
		return std::isfinite( diff ) ? ( T( 0.5 ) * diff ) : ( T( 0.5 ) * hi - T( 0.5 ) * lo );
	};

	if( ! std::isfinite( a ) || ! std::isfinite( b ) || a >= b ) {
		return midpoint( a, b );
	}

	// Protect against unreasonably small (unattainable) epsilon values (kurbo PR #609)
	T magnitude = std::max( std::abs( a ), std::abs( b ) );
	T minEps = std::max( std::numeric_limits<T>::epsilon() * magnitude, std::numeric_limits<T>::denorm_min() );
	if( ! std::isfinite( epsilon ) || epsilon < minEps ) {
		epsilon = minEps;
	}

	int safeN0 = std::clamp( n0, 0, 64 );
	T halfWidth = halfSpan( a, b );
	T ratio = halfWidth / epsilon;
	int n1_2 = ( std::isfinite( ratio ) && ratio > T( 1 ) ) ? static_cast<int>( std::ceil( std::log2( ratio ) ) ) : 0;
	int expShift = safeN0 + std::max( 0, n1_2 );
	T scaledEpsilon = std::ldexp( epsilon, expShift );

	while( halfWidth > epsilon ) {
		T x1_2 = midpoint( a, b );
		T xitp;
		if( ! std::isfinite( scaledEpsilon ) ) {
			// If the initial projection schedule overflowed on an extreme bracket (e.g. [-DBL_MAX, DBL_MAX]),
			// bisect cleanly until expShift brings scaledEpsilon back into finite range.
			xitp = x1_2;
		}
		else {
			// Clamp r >= 0 against floating-point precision issues (kurbo PR #609)
			T r = std::max( scaledEpsilon - halfWidth, T( 0 ) );
			T denom = yb - ya;
			T xf = ( std::isfinite( denom ) && denom != T( 0 ) ) ? ( a + T( 2 ) * ( ( -ya / denom ) * halfWidth ) ) : x1_2;
			if( ! std::isfinite( xf ) || xf < a || xf > b ) {
				xf = x1_2;
			}
			T sigma = x1_2 - xf;
			T width = b - a;
			T delta = ( std::isfinite( width ) && std::isfinite( k1 ) ) ? ( k1 * width * width ) : T( 0 );
			T xt = ( std::isfinite( delta ) && delta <= std::abs( sigma ) ) ? ( xf + std::copysign( delta, sigma ) ) : x1_2;
			xitp = ( std::abs( xt - x1_2 ) <= r ) ? xt : ( x1_2 - std::copysign( r, sigma ) );
		}

		if( ! std::isfinite( xitp ) || xitp <= a || xitp >= b ) {
			xitp = x1_2;
			if( xitp <= a || xitp >= b ) {
				break;
			}
		}
		T yitp = f( xitp );
		if( yitp > 0 ) {
			b = xitp;
			yb = yitp;
		}
		else if( yitp < 0 ) {
			a = xitp;
			ya = yitp;
		}
		else {
			return xitp;
		}
		--expShift;
		if( std::isfinite( scaledEpsilon ) ) {
			scaledEpsilon *= T( 0.5 );
		}
		else {
			scaledEpsilon = std::ldexp( epsilon, expShift );
		}
		halfWidth = halfSpan( a, b );
	}
	return midpoint( a, b );
}

//! Evaluate quadratic Bezier at parameter t using de Casteljau's algorithm
//! @tparam T Scalar type (float or double), determines vec2 vs dvec2
template<typename T>
inline glm::tvec2<T> evalQuadraticBezier( const glm::tvec2<T> p[3], T t )
{
	T mt = T( 1 ) - t;
	return mt * mt * p[0] + T( 2 ) * mt * t * p[1] + t * t * p[2];
}

//! Evaluate quadratic Bezier derivative at parameter t
//! Returns the tangent vector (not normalized). The derivative of a quadratic is linear.
template<typename T>
inline glm::tvec2<T> evalQuadraticBezierDeriv( const glm::tvec2<T> p[3], T t )
{
	T mt = T( 1 ) - t;
	return T( 2 ) * ( mt * ( p[1] - p[0] ) + t * ( p[2] - p[1] ) );
}

//! Evaluate cubic Bezier at parameter t using Bernstein basis
template<typename T>
inline glm::tvec2<T> evalCubicBezier( const glm::tvec2<T> p[4], T t )
{
	T t2 = t * t;
	T t3 = t2 * t;
	T mt = T( 1 ) - t;
	T mt2 = mt * mt;
	T mt3 = mt2 * mt;
	return mt3 * p[0] + T( 3 ) * mt2 * t * p[1] + T( 3 ) * mt * t2 * p[2] + t3 * p[3];
}

//! Evaluate cubic Bezier derivative at parameter t
//! Returns the tangent vector (not normalized). The derivative of a cubic is a quadratic.
template<typename T>
inline glm::tvec2<T> evalCubicBezierDeriv( const glm::tvec2<T> p[4], T t )
{
	T mt = T( 1 ) - t;
	glm::tvec2<T> q0 = T( 3 ) * ( p[1] - p[0] );
	glm::tvec2<T> q1 = T( 3 ) * ( p[2] - p[1] );
	glm::tvec2<T> q2 = T( 3 ) * ( p[3] - p[2] );
	return mt * mt * q0 + T( 2 ) * mt * t * q1 + t * t * q2;
}

//! Degree elevation: convert quadratic Bezier to equivalent cubic Bezier
//! The cubic curve passes through identical points as the quadratic.
template<typename T>
inline void raiseQuadraticToCubic( const glm::tvec2<T> q[3], glm::tvec2<T> c[4] )
{
	c[0] = q[0];
	c[1] = q[0] + T( 2.0 / 3.0 ) * ( q[1] - q[0] );
	c[2] = q[2] + T( 2.0 / 3.0 ) * ( q[1] - q[2] );
	c[3] = q[2];
}

// Bezier subdivision using de Casteljau's algorithm
// https://en.wikipedia.org/wiki/De_Casteljau%27s_algorithm

//! Subdivide quadratic Bezier at parameter t, return left half [0, t]
template<typename T>
inline void subdivideQuadraticLeft( const glm::tvec2<T> q[3], T t, glm::tvec2<T> result[3] )
{
	glm::tvec2<T> a0 = q[0] + t * ( q[1] - q[0] );
	glm::tvec2<T> a1 = q[1] + t * ( q[2] - q[1] );
	glm::tvec2<T> b0 = a0 + t * ( a1 - a0 );

	result[0] = q[0];
	result[1] = a0;
	result[2] = b0;
}

//! Subdivide quadratic Bezier at parameter t, return right half [t, 1]
template<typename T>
inline void subdivideQuadraticRight( const glm::tvec2<T> q[3], T t, glm::tvec2<T> result[3] )
{
	glm::tvec2<T> a0 = q[0] + t * ( q[1] - q[0] );
	glm::tvec2<T> a1 = q[1] + t * ( q[2] - q[1] );
	glm::tvec2<T> b0 = a0 + t * ( a1 - a0 );

	result[0] = b0;
	result[1] = a1;
	result[2] = q[2];
}

//! Subdivide cubic Bezier at parameter t, return left half [0, t]
template<typename T>
inline void subdivideCubicLeft( const glm::tvec2<T> p[4], T t, glm::tvec2<T> result[4] )
{
	glm::tvec2<T> a0 = p[0] + t * ( p[1] - p[0] );
	glm::tvec2<T> a1 = p[1] + t * ( p[2] - p[1] );
	glm::tvec2<T> a2 = p[2] + t * ( p[3] - p[2] );
	glm::tvec2<T> b0 = a0 + t * ( a1 - a0 );
	glm::tvec2<T> b1 = a1 + t * ( a2 - a1 );
	glm::tvec2<T> c0 = b0 + t * ( b1 - b0 );

	result[0] = p[0];
	result[1] = a0;
	result[2] = b0;
	result[3] = c0;
}

//! Subdivide cubic Bezier at parameter t, return right half [t, 1]
template<typename T>
inline void subdivideCubicRight( const glm::tvec2<T> p[4], T t, glm::tvec2<T> result[4] )
{
	glm::tvec2<T> a0 = p[0] + t * ( p[1] - p[0] );
	glm::tvec2<T> a1 = p[1] + t * ( p[2] - p[1] );
	glm::tvec2<T> a2 = p[2] + t * ( p[3] - p[2] );
	glm::tvec2<T> b0 = a0 + t * ( a1 - a0 );
	glm::tvec2<T> b1 = a1 + t * ( a2 - a1 );
	glm::tvec2<T> c0 = b0 + t * ( b1 - b0 );

	result[0] = c0;
	result[1] = b1;
	result[2] = a2;
	result[3] = p[3];
}

//! Extract subsegment [t0, t1] from cubic Bezier
//! Useful for trimming curves or extracting dash segments
template<typename T>
inline void subdivideCubicRange( const glm::tvec2<T> p[4], T t0, T t1, glm::tvec2<T> result[4] )
{
	// First split at t0 to get right half
	glm::tvec2<T> a0 = p[0] + t0 * ( p[1] - p[0] );
	glm::tvec2<T> a1 = p[1] + t0 * ( p[2] - p[1] );
	glm::tvec2<T> a2 = p[2] + t0 * ( p[3] - p[2] );
	glm::tvec2<T> b0 = a0 + t0 * ( a1 - a0 );
	glm::tvec2<T> b1 = a1 + t0 * ( a2 - a1 );
	glm::tvec2<T> c0 = b0 + t0 * ( b1 - b0 );

	// Then split the right half at adjusted parameter
	T s = ( t1 - t0 ) / ( T( 1 ) - t0 );

	glm::tvec2<T> d0 = c0 + s * ( b1 - c0 );
	glm::tvec2<T> d1 = b1 + s * ( a2 - b1 );
	glm::tvec2<T> d2 = a2 + s * ( p[3] - a2 );
	glm::tvec2<T> e0 = d0 + s * ( d1 - d0 );
	glm::tvec2<T> e1 = d1 + s * ( d2 - d1 );
	glm::tvec2<T> f0 = e0 + s * ( e1 - e0 );

	result[0] = c0;
	result[1] = d0;
	result[2] = e0;
	result[3] = f0;
}

// Gauss-Legendre quadrature coefficients for numerical integration
// https://en.wikipedia.org/wiki/Gauss%E2%80%93Legendre_quadrature
// https://pomax.github.io/bezierinfo/legendre-gauss.html

//! 5-point Gauss-Legendre quadrature weights
constexpr double GAUSS_LEGENDRE_5_WEIGHTS[] = {
	0.5688888888888889,
	0.4786286704993665,
	0.4786286704993665,
	0.2369268850561891,
	0.2369268850561891
};

//! 5-point Gauss-Legendre quadrature nodes (in [-1, 1])
constexpr double GAUSS_LEGENDRE_5_NODES[] = {
	0.0,
	-0.5384693101056831,
	0.5384693101056831,
	-0.9061798459386640,
	0.9061798459386640
};

//=============================================================================
// Bezier Arc Length (using Gauss-Legendre quadrature)
//=============================================================================

//! Calculate arc length of cubic Bezier using 5-point Gauss-Legendre quadrature.
//! More accurate than Romberg integration for polynomial curves.
template<typename T>
inline T calcCubicBezierArcLength( const glm::tvec2<T> p[4] )
{
	T sum = T( 0 );
	for( int i = 0; i < 5; i++ ) {
		T t = T( 0.5 ) * ( T( GAUSS_LEGENDRE_5_NODES[i] ) + T( 1 ) );
		sum += T( GAUSS_LEGENDRE_5_WEIGHTS[i] ) * glm::length( evalCubicBezierDeriv( p, t ) );
	}
	return sum * T( 0.5 );
}

//! Calculate arc length of cubic Bezier from t=0 to parameter \a t using Gauss-Legendre quadrature.
template<typename T>
inline T calcCubicBezierArcLengthToT( const glm::tvec2<T> p[4], T t )
{
	if( t <= T( 0 ) ) return T( 0 );
	if( t >= T( 1 ) ) return calcCubicBezierArcLength( p );

	T sum = T( 0 );
	for( int i = 0; i < 5; i++ ) {
		T u = T( 0.5 ) * t * ( T( GAUSS_LEGENDRE_5_NODES[i] ) + T( 1 ) );
		sum += T( GAUSS_LEGENDRE_5_WEIGHTS[i] ) * glm::length( evalCubicBezierDeriv( p, u ) );
	}
	return sum * T( 0.5 ) * t;
}

//! Calculate arc length of quadratic Bezier using 5-point Gauss-Legendre quadrature.
template<typename T>
inline T calcQuadraticBezierArcLength( const glm::tvec2<T> q[3] )
{
	glm::tvec2<T> d0 = q[1] - q[0];
	glm::tvec2<T> d1 = q[2] - q[1];

	T sum = T( 0 );
	for( int i = 0; i < 5; i++ ) {
		T t = T( 0.5 ) * ( T( GAUSS_LEGENDRE_5_NODES[i] ) + T( 1 ) );
		T mt = T( 1 ) - t;
		glm::tvec2<T> deriv = T( 2 ) * ( mt * d0 + t * d1 );
		sum += T( GAUSS_LEGENDRE_5_WEIGHTS[i] ) * glm::length( deriv );
	}
	return sum * T( 0.5 );
}

//! Find parameter t where arc length from start equals \a targetLen. Uses Newton-Raphson.
//! \a accuracy specifies the error tolerance for arc length.
template<typename T>
inline T calcCubicBezierTimeForDistance( const glm::tvec2<T> p[4], T targetLen, T accuracy = T( 1e-6 ) )
{
	if( targetLen <= T( 0 ) || !std::isfinite( targetLen ) ) return T( 0 );

	T totalLen = calcCubicBezierArcLength( p );
	if( !std::isfinite( totalLen ) || totalLen <= T( 0 ) ) return T( 0.5 );  // Fallback for degenerate curves
	if( targetLen >= totalLen ) return T( 1 );

	T t = targetLen / totalLen;

	for( int i = 0; i < 20; ++i ) {
		T currentLen = calcCubicBezierArcLengthToT( p, t );
		T error = currentLen - targetLen;
		if( std::abs( error ) < accuracy ) break;

		T speed = glm::length( evalCubicBezierDeriv( p, t ) );
		if( speed < T( 1e-12 ) ) break;

		T dt = -error / speed;
		t = std::clamp( t + dt, T( 0 ), T( 1 ) );
	}
	return t;
}

//! Find parameter t on quadratic Bezier where arc length from start equals \a targetLen.
template<typename T>
inline T calcQuadraticBezierTimeForDistance( const glm::tvec2<T> q[3], T targetLen, T accuracy = T( 1e-6 ) )
{
	if( targetLen <= T( 0 ) || !std::isfinite( targetLen ) ) return T( 0 );

	T totalLen = calcQuadraticBezierArcLength( q );
	if( !std::isfinite( totalLen ) || totalLen <= T( 0 ) ) return T( 0.5 );  // Fallback for degenerate curves
	if( targetLen >= totalLen ) return T( 1 );

	glm::tvec2<T> d0 = q[1] - q[0];
	glm::tvec2<T> d1 = q[2] - q[1];

	T t = targetLen / totalLen;

	for( int i = 0; i < 20; ++i ) {
		// Calculate arc length to current t
		T sum = T( 0 );
		for( int j = 0; j < 5; j++ ) {
			T u = T( 0.5 ) * t * ( T( GAUSS_LEGENDRE_5_NODES[j] ) + T( 1 ) );
			T mu = T( 1 ) - u;
			glm::tvec2<T> deriv = T( 2 ) * ( mu * d0 + u * d1 );
			sum += T( GAUSS_LEGENDRE_5_WEIGHTS[j] ) * glm::length( deriv );
		}
		T currentLen = sum * T( 0.5 ) * t;
		T error = currentLen - targetLen;
		if( std::abs( error ) < accuracy ) break;

		T mt = T( 1 ) - t;
		T speed = glm::length( T( 2 ) * ( mt * d0 + t * d1 ) );
		if( speed < T( 1e-12 ) ) break;

		T dt = -error / speed;
		t = std::clamp( t + dt, T( 0 ), T( 1 ) );
	}
	return t;
}

//=============================================================================
// Line-Segment Intersection
// Ported from kurbo (https://github.com/linebender/kurbo) by Raph Levien.
//=============================================================================

//! Result of a line-segment intersection with parameters \a segmentT and \a lineT in [0,1].
template<typename T>
struct LineIntersection {
	T segmentT;  //!< Parameter on the segment (curve or line being tested)
	T lineT;     //!< Parameter on the probe line

	LineIntersection() = default;
	LineIntersection( T segT, T linT ) : segmentT( segT ), lineT( linT ) {}
};

//! Convert quadratic Bezier control points (\a x0, \a x1, \a x2) to polynomial coefficients x(t) = c0 + c1*t + c2*t²
template<typename T>
inline void quadraticBezierCoeffs( T x0, T x1, T x2, T& c0, T& c1, T& c2 )
{
	c0 = x0;
	c1 = T( 2 ) * x1 - T( 2 ) * x0;
	c2 = x2 - T( 2 ) * x1 + x0;
}

//! Convert cubic Bezier control points (\a x0, \a x1, \a x2, \a x3) to polynomial coefficients x(t) = c0 + c1*t + c2*t² + c3*t³
template<typename T>
inline void cubicBezierCoeffs( T x0, T x1, T x2, T x3, T& c0, T& c1, T& c2, T& c3 )
{
	c0 = x0;
	c1 = T( 3 ) * x1 - T( 3 ) * x0;
	c2 = T( 3 ) * x2 - T( 6 ) * x1 + T( 3 ) * x0;
	c3 = x3 - T( 3 ) * x2 + T( 3 ) * x1 - x0;
}

//! Find intersection between line segment (\a seg0 to \a seg1) and probe line (\a line0 to \a line1). Returns 0 or 1.
template<typename T>
inline int intersectLineLine( const glm::tvec2<T>& seg0, const glm::tvec2<T>& seg1,
                               const glm::tvec2<T>& line0, const glm::tvec2<T>& line1,
                               LineIntersection<T> result[1] )
{
	constexpr T EPSILON = T( 1e-9 );

	T dx = line1.x - line0.x;
	T dy = line1.y - line0.y;

	// Determinant: (line direction) cross (segment direction)
	T det = dx * ( seg1.y - seg0.y ) - dy * ( seg1.x - seg0.x );
	if( std::abs( det ) < EPSILON ) {
		// Lines are parallel or coincident
		return 0;
	}

	// t = position on segment
	T t = ( dx * ( line0.y - seg0.y ) - dy * ( line0.x - seg0.x ) ) / det;
	if( t < -EPSILON || t > T( 1 ) + EPSILON ) {
		return 0;
	}

	// u = position on probe line
	T u = ( ( seg0.x - line0.x ) * ( seg1.y - seg0.y ) - ( seg0.y - line0.y ) * ( seg1.x - seg0.x ) ) / det;
	if( u < -EPSILON || u > T( 1 ) + EPSILON ) {
		return 0;
	}

	result[0] = LineIntersection<T>( std::clamp( t, T( 0 ), T( 1 ) ), std::clamp( u, T( 0 ), T( 1 ) ) );
	return 1;
}

//! Find intersections between quadratic Bezier \a q and line segment (\a line0 to \a line1). Returns 0-2.
template<typename T>
inline int intersectLineQuadratic( const glm::tvec2<T> q[3],
                                    const glm::tvec2<T>& line0, const glm::tvec2<T>& line1,
                                    LineIntersection<T> result[2] )
{
	constexpr T EPSILON = T( 1e-9 );

	T dx = line1.x - line0.x;
	T dy = line1.y - line0.y;
	T len2 = dx * dx + dy * dy;

	// Guard against zero-length probe line
	if( len2 < EPSILON ) {
		return 0;
	}

	// Convert Bezier to polynomial form: P(t) = c0 + c1*t + c2*t²
	T px0, px1, px2, py0, py1, py2;
	quadraticBezierCoeffs( q[0].x, q[1].x, q[2].x, px0, px1, px2 );
	quadraticBezierCoeffs( q[0].y, q[1].y, q[2].y, py0, py1, py2 );

	// Substitute into line equation: dy*(x - line0.x) - dx*(y - line0.y) = 0
	// This gives signed distance from the line, scaled by line length
	T c0 = dy * ( px0 - line0.x ) - dx * ( py0 - line0.y );
	T c1 = dy * px1 - dx * py1;
	T c2 = dy * px2 - dx * py2;

	// Solve quadratic c0 + c1*t + c2*t² = 0
	T roots[2];
	int numRoots = solveQuadraticStable( c0, c1, c2, roots );

	// Filter roots to [0, 1] range and compute line parameter
	T invLen2 = T( 1 ) / len2;
	int count = 0;

	for( int i = 0; i < numRoots; ++i ) {
		T t = roots[i];
		if( t >= -EPSILON && t <= T( 1 ) + EPSILON ) {
			// Evaluate curve at t to get intersection point
			T x = px0 + t * px1 + t * t * px2;
			T y = py0 + t * py1 + t * t * py2;

			// Compute line parameter u (projection onto line)
			T u = ( ( x - line0.x ) * dx + ( y - line0.y ) * dy ) * invLen2;
			if( u >= -EPSILON && u <= T( 1 ) + EPSILON ) {
				result[count++] = LineIntersection<T>( std::clamp( t, T( 0 ), T( 1 ) ), std::clamp( u, T( 0 ), T( 1 ) ) );
			}
		}
	}

	return count;
}

//! Find intersections between cubic Bezier \a c and line segment (\a line0 to \a line1). Returns 0-3.
template<typename T>
inline int intersectLineCubic( const glm::tvec2<T> c[4],
                                const glm::tvec2<T>& line0, const glm::tvec2<T>& line1,
                                LineIntersection<T> result[3] )
{
	constexpr T EPSILON = T( 1e-9 );

	T dx = line1.x - line0.x;
	T dy = line1.y - line0.y;
	T len2 = dx * dx + dy * dy;

	// Guard against zero-length probe line
	if( len2 < EPSILON ) {
		return 0;
	}

	// Convert Bezier to polynomial form: P(t) = c0 + c1*t + c2*t² + c3*t³
	T px0, px1, px2, px3, py0, py1, py2, py3;
	cubicBezierCoeffs( c[0].x, c[1].x, c[2].x, c[3].x, px0, px1, px2, px3 );
	cubicBezierCoeffs( c[0].y, c[1].y, c[2].y, c[3].y, py0, py1, py2, py3 );

	// Substitute into line equation: dy*(x - line0.x) - dx*(y - line0.y) = 0
	T coef0 = dy * ( px0 - line0.x ) - dx * ( py0 - line0.y );
	T coef1 = dy * px1 - dx * py1;
	T coef2 = dy * px2 - dx * py2;
	T coef3 = dy * px3 - dx * py3;

	// Solve cubic coef0 + coef1*t + coef2*t² + coef3*t³ = 0
	T roots[3];
	int numRoots = solveCubicStable( coef0, coef1, coef2, coef3, roots );

	// Filter roots to [0, 1] range and compute line parameter
	T invLen2 = T( 1 ) / len2;
	int count = 0;

	for( int i = 0; i < numRoots; ++i ) {
		T t = roots[i];
		if( t >= -EPSILON && t <= T( 1 ) + EPSILON ) {
			// Evaluate curve at t to get intersection point
			T x = px0 + t * px1 + t * t * px2 + t * t * t * px3;
			T y = py0 + t * py1 + t * t * py2 + t * t * t * py3;

			// Compute line parameter u (projection onto line)
			T u = ( ( x - line0.x ) * dx + ( y - line0.y ) * dy ) * invLen2;
			if( u >= -EPSILON && u <= T( 1 ) + EPSILON ) {
				result[count++] = LineIntersection<T>( std::clamp( t, T( 0 ), T( 1 ) ), std::clamp( u, T( 0 ), T( 1 ) ) );
			}
		}
	}

	return count;
}

//=============================================================================
// Cubic-Cubic Bezier Intersection (recursive subdivision)
//=============================================================================

//! Result of a curve-curve intersection with parameters \a t1 and \a t2 on the respective curves.
template<typename T>
struct CurveIntersection {
	T t1;  //!< Parameter on first curve (in [0, 1])
	T t2;  //!< Parameter on second curve (in [0, 1])

	CurveIntersection() = default;
	CurveIntersection( T param1, T param2 ) : t1( param1 ), t2( param2 ) {}
};

namespace detail {

//! Compute axis-aligned bounding box from cubic Bezier control points.
//! Uses the convex hull property: curve is contained within control point hull.
template<typename T>
inline void cubicBoundingBox( const glm::tvec2<T> c[4],
                               glm::tvec2<T>& minPt, glm::tvec2<T>& maxPt )
{
	minPt = glm::min( glm::min( c[0], c[1] ), glm::min( c[2], c[3] ) );
	maxPt = glm::max( glm::max( c[0], c[1] ), glm::max( c[2], c[3] ) );
}

//! Check if all control points of a cubic Bezier curve are finite
template<typename T>
inline bool isFiniteCubic( const glm::tvec2<T> c[4] )
{
	for( int i = 0; i < 4; ++i ) {
		if( ! std::isfinite( c[i].x ) || ! std::isfinite( c[i].y ) )
			return false;
	}
	return true;
}

//! Check if two axis-aligned bounding boxes overlap (optionally padded by \a eps for floating-point rounding)
template<typename T>
inline bool boxesOverlap( const glm::tvec2<T>& min1, const glm::tvec2<T>& max1,
                           const glm::tvec2<T>& min2, const glm::tvec2<T>& max2,
                           T eps = T( 0 ) )
{
	return ( max1.x + eps >= min2.x && min1.x - eps <= max2.x &&
	         max1.y + eps >= min2.y && min1.y - eps <= max2.y );
}

//! Compute squared diagonal length of a bounding box (avoids std::hypot in hot loops)
template<typename T>
inline T boxDiagonalSq( const glm::tvec2<T>& minPt, const glm::tvec2<T>& maxPt )
{
	glm::tvec2<T> diff = maxPt - minPt;
	return diff.x * diff.x + diff.y * diff.y;
}

//! Compute the diagonal length of a bounding box (overflow-safe fallback)
template<typename T>
inline T boxDiagonal( const glm::tvec2<T>& minPt, const glm::tvec2<T>& maxPt )
{
	glm::tvec2<T> diff = maxPt - minPt;
	return std::hypot( diff.x, diff.y );
}

//! Subdivide cubic Bezier at t = 0.5 into left and right halves in a single de Casteljau pass.
//! Halves before adding to prevent overflow on extreme finite coordinates.
template<typename T>
inline void subdivideCubicMidpoint( const glm::tvec2<T> c[4], glm::tvec2<T> left[4], glm::tvec2<T> right[4] )
{
	glm::tvec2<T> p01 = c[0] * T( 0.5 ) + c[1] * T( 0.5 );
	glm::tvec2<T> p12 = c[1] * T( 0.5 ) + c[2] * T( 0.5 );
	glm::tvec2<T> p23 = c[2] * T( 0.5 ) + c[3] * T( 0.5 );
	glm::tvec2<T> p012 = p01 * T( 0.5 ) + p12 * T( 0.5 );
	glm::tvec2<T> p123 = p12 * T( 0.5 ) + p23 * T( 0.5 );
	glm::tvec2<T> mid = p012 * T( 0.5 ) + p123 * T( 0.5 );

	left[0] = c[0];
	left[1] = p01;
	left[2] = p012;
	left[3] = mid;

	right[0] = mid;
	right[1] = p123;
	right[2] = p23;
	right[3] = c[3];
}

//! Squared parametric error bound of approximating cubic \a c by its linear chord (c[0] -> c[3]).
//! Exact bound: max_{t in [0,1]} ||C(t) - lerp(c[0], c[3], t)|| <= 0.25 * max(||v1||, ||v2||)
//! where v1 = 3*c[1] - 2*c[0] - c[3], v2 = 3*c[2] - c[0] - 2*c[3], computed via local differences
//! so far-from-origin coordinates do not lose precision.
inline double cubicChordErrorSq( const glm::dvec2 c[4] )
{
	glm::dvec2 v1 = 2.0 * ( c[1] - c[0] ) + ( c[1] - c[3] );
	glm::dvec2 v2 = 2.0 * ( c[2] - c[3] ) + ( c[2] - c[0] );
	double	   e1 = v1.x * v1.x + v1.y * v1.y;
	double	   e2 = v2.x * v2.x + v2.y * v2.y;
	return ( 1.0 / 16.0 ) * std::max( e1, e2 );
}

//! Squared distance from point \a p to line segment (\a a, \a b)
inline double pointSegmentDistSq( const glm::dvec2& p, const glm::dvec2& a, const glm::dvec2& b )
{
	glm::dvec2 ab = b - a;
	glm::dvec2 ap = p - a;
	double	   len2 = ab.x * ab.x + ab.y * ab.y;
	if( ! std::isfinite( len2 ) ) {
		return std::numeric_limits<double>::quiet_NaN();
	}
	if( len2 <= 0.0 ) {
		return ap.x * ap.x + ap.y * ap.y;
	}
	double	   t = std::clamp( ( ap.x * ab.x + ap.y * ab.y ) / len2, 0.0, 1.0 );
	glm::dvec2 diff = ap - t * ab;
	return diff.x * diff.x + diff.y * diff.y;
}

//! Squared minimum distance between 2D line segments (a0, a1) and (b0, b1).
//! Returns 0 if the segments intersect.
inline double segmentSegmentDistSq( const glm::dvec2& a0, const glm::dvec2& a1,
                                    const glm::dvec2& b0, const glm::dvec2& b1 )
{
	glm::dvec2 da = a1 - a0;
	glm::dvec2 db = b1 - b0;
	double	   denom = da.x * db.y - da.y * db.x;
	if( std::isfinite( denom ) && denom != 0.0 ) {
		glm::dvec2 diff = b0 - a0;
		double	   u = ( diff.x * db.y - diff.y * db.x ) / denom;
		double	   v = ( diff.x * da.y - diff.y * da.x ) / denom;
		if( u >= 0.0 && u <= 1.0 && v >= 0.0 && v <= 1.0 ) {
			return 0.0;
		}
	}
	double d0 = pointSegmentDistSq( a0, b0, b1 );
	double d1 = pointSegmentDistSq( a1, b0, b1 );
	double d2 = pointSegmentDistSq( b0, a0, a1 );
	double d3 = pointSegmentDistSq( b1, a0, a1 );
	if( ! std::isfinite( d0 ) || ! std::isfinite( d1 ) || ! std::isfinite( d2 ) || ! std::isfinite( d3 ) ) {
		return std::numeric_limits<double>::quiet_NaN();
	}
	return std::min( std::min( d0, d1 ), std::min( d2, d3 ) );
}

//! Check if two cubic Bezier curves have matching control points (forward or reversed) within \a tolerance
template<typename T>
inline bool cubicsControlPointsClose( const glm::tvec2<T> a[4], const glm::tvec2<T> b[4], T tolerance )
{
	const T normalSqFloor = std::numeric_limits<T>::min() / std::numeric_limits<T>::epsilon();
	T		tolSq = tolerance * tolerance;
	bool	useSq = std::isfinite( tolSq ) && tolSq >= normalSqFloor;
	bool fwd = true;
	for( int i = 0; i < 4; ++i ) {
		glm::tvec2<T> d = a[i] - b[i];
		if( useSq ) {
			T dSq = d.x * d.x + d.y * d.y;
			if( ! std::isfinite( dSq ) ? ( std::hypot( d.x, d.y ) > tolerance ) : ( dSq > tolSq ) ) {
				fwd = false;
				break;
			}
		}
		else if( std::hypot( d.x, d.y ) > tolerance ) {
			fwd = false;
			break;
		}
	}
	if( fwd ) {
		return true;
	}

	for( int i = 0; i < 4; ++i ) {
		glm::tvec2<T> d = a[i] - b[3 - i];
		if( useSq ) {
			T dSq = d.x * d.x + d.y * d.y;
			if( ! std::isfinite( dSq ) ? ( std::hypot( d.x, d.y ) > tolerance ) : ( dSq > tolSq ) ) {
				return false;
			}
		}
		else if( std::hypot( d.x, d.y ) > tolerance ) {
			return false;
		}
	}
	return true;
}

//! Compute exact 1D projected [minProj, maxProj] range of a cubic Bezier along unit axis \a u from \a origin
inline void cubicProjectedRange( const glm::dvec2 c[4], const glm::dvec2& origin, const glm::dvec2& u, double& minProj, double& maxProj )
{
	double f0 = glm::dot( c[0] - origin, u );
	double f1 = glm::dot( c[1] - origin, u );
	double f2 = glm::dot( c[2] - origin, u );
	double f3 = glm::dot( c[3] - origin, u );

	minProj = std::min( f0, f3 );
	maxProj = std::max( f0, f3 );

	// Derivative f'(t) / 3 = c0 + c1*t + c2*t^2
	double c0 = f1 - f0;
	double c1 = 2.0 * ( f2 - 2.0 * f1 + f0 );
	double c2 = f3 - 3.0 * f2 + 3.0 * f1 - f0;

	double maxCoef = std::max( { std::abs( c0 ), std::abs( c1 ), std::abs( c2 ) } );
	if( std::isfinite( maxCoef ) && maxCoef > 0.0 ) {
		double roots[2];
		int nRoots = solveQuadraticStable( c0 / maxCoef, c1 / maxCoef, c2 / maxCoef, roots );
		for( int i = 0; i < nRoots; ++i ) {
			double t = roots[i];
			if( t > 0.0 && t < 1.0 ) {
				double mt = 1.0 - t;
				double val = mt * mt * mt * f0 + 3.0 * mt * mt * t * f1 + 3.0 * mt * t * t * f2 + t * t * t * f3;
				minProj = std::min( minProj, val );
				maxProj = std::max( maxProj, val );
			}
		}
	}
}

struct CubicOverlapInfo {
	bool overlapped = false;
	bool partial = false;
	bool sameDirection = true;
	double t1Lo = 0.0;
	double t1Hi = 1.0;
	double t2Lo = 0.0;
	double t2Hi = 1.0;
};

//! Test whether \a q(u) matches \a p(a*u + b) on a non-trivial overlapping sub-arc within \a tolerance
inline bool testCubicAffineMatch( const glm::dvec2 p[4], const glm::dvec2 q[4], double a, double b, double tolerance,
                                  double& outPLo, double& outPHi, double& outQLo, double& outQHi )
{
	if( ! std::isfinite( a ) || ! std::isfinite( b ) || std::abs( a ) <= 1e-12 ) {
		return false;
	}

	double tA = std::min( b, a + b );
	double tB = std::max( b, a + b );
	double tLo = std::max( 0.0, tA );
	double tHi = std::min( 1.0, tB );
	if( tHi - tLo <= 1e-6 ) {
		return false;
	}

	double u0 = ( tLo - b ) / a;
	double u1 = ( tHi - b ) / a;
	double uLo = std::clamp( std::min( u0, u1 ), 0.0, 1.0 );
	double uHi = std::clamp( std::max( u0, u1 ), 0.0, 1.0 );
	if( uHi - uLo <= 1e-6 ) {
		return false;
	}

	glm::dvec2 subP[4], subQ[4];
	subdivideCubicRange( p, tLo, tHi, subP );
	subdivideCubicRange( q, uLo, uHi, subQ );

	// Require the overlapping sub-arc to be larger than a point-sized endpoint touch
	glm::dvec2 minSub, maxSub;
	cubicBoundingBox( subP, minSub, maxSub );
	if( boxDiagonal( minSub, maxSub ) <= 2.0 * tolerance ) {
		return false;
	}

	for( int i = 0; i < 4; ++i ) {
		int qIdx = ( a > 0.0 ) ? i : ( 3 - i );
		glm::dvec2 d = subP[i] - subQ[qIdx];
		if( std::hypot( d.x, d.y ) > tolerance ) {
			return false;
		}
	}

	outPLo = tLo;
	outPHi = tHi;
	outQLo = uLo;
	outQHi = uHi;
	return true;
}

//! Detect if two cubic Bezier curves are coincident or share a non-trivial overlapping arc within \a tolerance
template<typename T>
inline CubicOverlapInfo findCubicOverlap( const glm::tvec2<T> c1[4], const glm::tvec2<T> c2[4], T tolerance )
{
	CubicOverlapInfo info;

	glm::dvec2 p[4], q[4];
	for( int i = 0; i < 4; ++i ) {
		p[i] = glm::dvec2( c1[i] );
		q[i] = glm::dvec2( c2[i] );
	}
	double tol = static_cast<double>( tolerance );

	glm::dvec2 min1, max1, min2, max2;
	cubicBoundingBox( p, min1, max1 );
	cubicBoundingBox( q, min2, max2 );
	double diag1 = boxDiagonal( min1, max1 );
	double diag2 = boxDiagonal( min2, max2 );
	if( ! std::isfinite( diag1 ) || ! std::isfinite( diag2 ) || diag1 <= 2.0 * tol || diag2 <= 2.0 * tol ) {
		return info;
	}

	// 1. Direct control-point coincidence (identical or reversed curves, including near-coincident)
	if( cubicsControlPointsClose( p, q, tol ) ) {
		info.overlapped = true;
		return info;
	}

	// 2. Collinear straight-line overlap (both curves flat and overlapping along the same line)
	{
		glm::dvec2 origin = p[0];
		glm::dvec2 dir( 0.0 );
		double maxDist = 0.0;
		for( int i = 1; i < 4; ++i ) {
			glm::dvec2 v = p[i] - origin;
			double d = std::hypot( v.x, v.y );
			if( d > maxDist ) {
				maxDist = d;
				dir = v;
			}
		}
		for( int i = 0; i < 4; ++i ) {
			glm::dvec2 v = q[i] - origin;
			double d = std::hypot( v.x, v.y );
			if( d > maxDist ) {
				maxDist = d;
				dir = v;
			}
		}

		if( std::isfinite( maxDist ) && maxDist > 2.0 * tol ) {
			glm::dvec2 u = dir / maxDist;
			bool allCollinear = true;
			for( int i = 0; i < 4; ++i ) {
				glm::dvec2 vp = p[i] - origin;
				glm::dvec2 vq = q[i] - origin;
				double perpP = std::abs( u.x * vp.y - u.y * vp.x );
				double perpQ = std::abs( u.x * vq.y - u.y * vq.x );
				if( perpP > tol || perpQ > tol ) {
					allCollinear = false;
					break;
				}
			}

			if( allCollinear ) {
				double pMin, pMax, qMin, qMax;
				cubicProjectedRange( p, origin, u, pMin, pMax );
				cubicProjectedRange( q, origin, u, qMin, qMax );
				double overlapLen = std::min( pMax, qMax ) - std::max( pMin, qMin );
				if( overlapLen > 2.0 * tol ) {
					info.overlapped = true;
					return info;
				}
			}
		}
	}

	// 3. Algebraic cubic / elevated-quadratic overlap: test if one curve is an affine reparameterization of the other
	glm::dvec2 a1 = 3.0 * ( p[1] - p[0] );
	glm::dvec2 a2 = 3.0 * ( p[2] - 2.0 * p[1] + p[0] );
	glm::dvec2 a3 = p[3] - 3.0 * p[2] + 3.0 * p[1] - p[0];

	glm::dvec2 b1 = 3.0 * ( q[1] - q[0] );
	glm::dvec2 b2 = 3.0 * ( q[2] - 2.0 * q[1] + q[0] );
	glm::dvec2 b3 = q[3] - 3.0 * q[2] + 3.0 * q[1] - q[0];

	// Normalize coefficients before squaring to prevent overflow/underflow on extreme finite scales
	double maxComp = std::max( {
		std::abs( a1.x ), std::abs( a1.y ), std::abs( a2.x ), std::abs( a2.y ), std::abs( a3.x ), std::abs( a3.y ),
		std::abs( b1.x ), std::abs( b1.y ), std::abs( b2.x ), std::abs( b2.y ), std::abs( b3.x ), std::abs( b3.y )
	} );
	if( ! std::isfinite( maxComp ) || maxComp <= 0.0 ) {
		return info;
	}
	double invMax = 1.0 / maxComp;
	a1 *= invMax;
	a2 *= invMax;
	a3 *= invMax;
	b1 *= invMax;
	b2 *= invMax;
	b3 *= invMax;

	double a3Sq = glm::dot( a3, a3 );
	double b3Sq = glm::dot( b3, b3 );
	double normSq = std::max( { glm::dot( a1, a1 ), glm::dot( a2, a2 ), a3Sq, glm::dot( b1, b1 ), glm::dot( b2, b2 ), b3Sq } );
	if( ! std::isfinite( normSq ) || normSq <= 0.0 ) {
		return info;
	}

	auto recordMatch = [&]( bool swapped, double a, double loFirst, double hiFirst, double loSecond, double hiSecond ) {
		info.overlapped = true;
		info.partial = true;
		info.sameDirection = ( a > 0.0 );
		if( ! swapped ) {
			info.t1Lo = loFirst;
			info.t1Hi = hiFirst;
			info.t2Lo = loSecond;
			info.t2Hi = hiSecond;
		}
		else {
			info.t1Lo = loSecond;
			info.t1Hi = hiSecond;
			info.t2Lo = loFirst;
			info.t2Hi = hiFirst;
		}
	};

	// Cubic leading-term match (orient so |a| <= 1 for conditioning)
	if( std::max( a3Sq, b3Sq ) > 1e-18 * normSq ) {
		double loFirst = 0.0, hiFirst = 0.0, loSecond = 0.0, hiSecond = 0.0;
		if( a3Sq >= b3Sq && b3Sq > 0.0 ) {
			double a = std::cbrt( glm::dot( b3, a3 ) / a3Sq );
			if( std::abs( a ) > 1e-12 ) {
				glm::dvec2 diff2 = b2 - ( a * a ) * a2;
				double b = glm::dot( diff2, a3 ) / ( 3.0 * a * a * a3Sq );
				if( testCubicAffineMatch( p, q, a, b, tol, loFirst, hiFirst, loSecond, hiSecond ) ) {
					recordMatch( false, a, loFirst, hiFirst, loSecond, hiSecond );
					return info;
				}
			}
		}
		else if( b3Sq > a3Sq && a3Sq > 0.0 ) {
			double a = std::cbrt( glm::dot( a3, b3 ) / b3Sq );
			if( std::abs( a ) > 1e-12 ) {
				glm::dvec2 diff2 = a2 - ( a * a ) * b2;
				double b = glm::dot( diff2, b3 ) / ( 3.0 * a * a * b3Sq );
				if( testCubicAffineMatch( q, p, a, b, tol, loFirst, hiFirst, loSecond, hiSecond ) ) {
					recordMatch( true, a, loFirst, hiFirst, loSecond, hiSecond );
					return info;
				}
			}
		}
	}

	// Quadratic leading-term match (for elevated quadratics or near-quadratic cubics)
	double a2Sq = glm::dot( a2, a2 );
	double b2Sq = glm::dot( b2, b2 );
	if( std::max( a2Sq, b2Sq ) > 1e-18 * normSq ) {
		double loFirst = 0.0, hiFirst = 0.0, loSecond = 0.0, hiSecond = 0.0;
		if( a2Sq >= b2Sq && b2Sq > 0.0 ) {
			double ratio = glm::dot( b2, a2 ) / a2Sq;
			if( ratio > 0.0 ) {
				double aAbs = std::sqrt( ratio );
				for( double sign : { 1.0, -1.0 } ) {
					double a = sign * aAbs;
					glm::dvec2 diff1 = b1 - a * a1;
					double b = glm::dot( diff1, a2 ) / ( 2.0 * a * a2Sq );
					if( testCubicAffineMatch( p, q, a, b, tol, loFirst, hiFirst, loSecond, hiSecond ) ) {
						recordMatch( false, a, loFirst, hiFirst, loSecond, hiSecond );
						return info;
					}
				}
			}
		}
		else if( b2Sq > a2Sq && a2Sq > 0.0 ) {
			double ratio = glm::dot( a2, b2 ) / b2Sq;
			if( ratio > 0.0 ) {
				double aAbs = std::sqrt( ratio );
				for( double sign : { 1.0, -1.0 } ) {
					double a = sign * aAbs;
					glm::dvec2 diff1 = a1 - a * b1;
					double b = glm::dot( diff1, b2 ) / ( 2.0 * a * b2Sq );
					if( testCubicAffineMatch( q, p, a, b, tol, loFirst, hiFirst, loSecond, hiSecond ) ) {
						recordMatch( true, a, loFirst, hiFirst, loSecond, hiSecond );
						return info;
					}
				}
			}
		}
	}

	return info;
}

template<typename T>
inline bool cubicsOverlap( const glm::tvec2<T> c1[4], const glm::tvec2<T> c2[4], T tolerance )
{
	return findCubicOverlap( c1, c2, tolerance ).overlapped;
}

//! Recursive helper for cubic-cubic intersection in double precision.
//! Uses chord-tube distance pruning, guaranteed-unique transverse Newton leaf termination,
//! and single-pass midpoint subdivision of the larger curve.
//! \a ExcludeCorner == 1 prunes sub-boxes strictly inside (1 - excludeEps, 1] x [0, excludeEps);
//! \a ExcludeCorner == 2 prunes sub-boxes strictly inside [0, excludeEps) x (1 - excludeEps, 1].
template<int ExcludeCorner = 0>
inline void intersectCubicCubicRecursiveD(
	const glm::dvec2 c1[4], double t1Min, double t1Max,
	const glm::dvec2 c2[4], double t2Min, double t2Max,
	double tolerance,
	double tolSq,
	std::vector<CurveIntersection<double>>& results,
	int depth,
	int& remainingNodes,
	double mergeThreshold,
	double excludeEps = 0.0 )
{
	constexpr int	 MAX_DEPTH = 50;
	constexpr size_t MAX_RESULTS = 256;

	if constexpr( ExcludeCorner == 1 ) {
		if( t1Min > 1.0 - excludeEps && t2Max < excludeEps ) {
			return;
		}
	}
	else if constexpr( ExcludeCorner == 2 ) {
		if( t1Max < excludeEps && t2Min > 1.0 - excludeEps ) {
			return;
		}
	}

	if( remainingNodes <= 0 || results.size() >= MAX_RESULTS ) {
		return;
	}
	--remainingNodes;

	// Compute bounding boxes
	glm::dvec2 min1, max1, min2, max2;
	cubicBoundingBox( c1, min1, max1 );
	cubicBoundingBox( c2, min2, max2 );

	// Small rounding tolerance so 1-ULP elevation/subdivision noise doesn't miss grazing tangencies
	double maxCoord = std::max( { std::abs( min1.x ), std::abs( max1.x ), std::abs( min1.y ), std::abs( max1.y ),
	                              std::abs( min2.x ), std::abs( max2.x ), std::abs( min2.y ), std::abs( max2.y ), 1.0 } );
	double boxEps = std::min( tolerance * 1e-3, std::numeric_limits<double>::epsilon() * 64.0 * maxCoord );

	// No intersection if boxes don't overlap
	if( ! boxesOverlap( min1, max1, min2, max2, boxEps ) ) {
		return;
	}

	// Skip sub-regions already guaranteed to merge into an existing intersection
	if( ( t1Max - t1Min ) < mergeThreshold && ( t2Max - t2Min ) < mergeThreshold ) {
		double t1Mid = ( t1Min + t1Max ) * 0.5;
		double t2Mid = ( t2Min + t2Max ) * 0.5;
		double halfMerge = mergeThreshold * 0.5;
		for( const auto& existing : results ) {
			if( std::abs( existing.t1 - t1Mid ) < halfMerge &&
			    std::abs( existing.t2 - t2Mid ) < halfMerge ) {
				return;
			}
		}
	}

	auto recordHit = [&]( double t1Val, double t2Val ) {
		for( auto& existing : results ) {
			if( std::abs( existing.t1 - t1Val ) < mergeThreshold &&
			    std::abs( existing.t2 - t2Val ) < mergeThreshold ) {
				existing.t1 = ( existing.t1 + t1Val ) * 0.5;
				existing.t2 = ( existing.t2 + t2Val ) * 0.5;
				return;
			}
		}
		if( results.size() < MAX_RESULTS ) {
			results.emplace_back( t1Val, t2Val );
		}
	};

	// Check convergence using squared diagonal (with overflow and subnormal-underflow fallback to hypot)
	constexpr double normalSqFloor = std::numeric_limits<double>::min() / std::numeric_limits<double>::epsilon();
	double			 diagSq1 = boxDiagonalSq( min1, max1 );
	double			 diagSq2 = boxDiagonalSq( min2, max2 );
	bool			 finiteSq = std::isfinite( diagSq1 ) && std::isfinite( diagSq2 ) && std::isfinite( tolSq )
	                            && tolSq >= normalSqFloor
	                            && ( diagSq1 >= normalSqFloor || min1 == max1 )
	                            && ( diagSq2 >= normalSqFloor || min2 == max2 );

	// Chord-tube pruning (before convergence check so disjoint small boxes are also pruned):
	// Every point of c_k lies within err_k = sqrt(cubicChordErrorSq(c_k)) of its chord (c_k[0] -> c_k[3]).
	double	   errSq1 = 0.0, errSq2 = 0.0;
	glm::dvec2 d1( 0.0 ), d2( 0.0 );
	double	   lenSq1 = 0.0, lenSq2 = 0.0;
	bool	   haveTubeData = false;
	if( finiteSq ) {
		errSq1 = cubicChordErrorSq( c1 );
		errSq2 = cubicChordErrorSq( c2 );
		if( std::isfinite( errSq1 ) && std::isfinite( errSq2 ) ) {
			haveTubeData = true;
			d1 = c1[3] - c1[0];
			d2 = c2[3] - c2[0];
			lenSq1 = d1.x * d1.x + d1.y * d1.y;
			lenSq2 = d2.x * d2.x + d2.y * d2.y;

			// Exact tube-separation prune with rounding slack: if chord distance exceeds err1 + err2 + slack, curves cannot intersect.
			double roundSlack = 16.0 * std::numeric_limits<double>::epsilon() * maxCoord;
			double errBound = ( std::sqrt( errSq1 ) + std::sqrt( errSq2 ) ) * ( 1.0 + 1e-12 ) + boxEps + roundSlack;
			double errBoundSq = errBound * errBound;
			double segDistSq = segmentSegmentDistSq( c1[0], c1[3], c2[0], c2[3] );
			if( std::isfinite( segDistSq ) && std::isfinite( errBoundSq ) && segDistSq > errBoundSq ) {
				return;
			}
		}
	}

	bool converged = false;
	if( finiteSq ) {
		converged = ( diagSq1 < tolSq && diagSq2 < tolSq );
	}
	else {
		double d1Len = boxDiagonal( min1, max1 );
		double d2Len = boxDiagonal( min2, max2 );
		if( ! std::isfinite( d1Len ) || ! std::isfinite( d2Len ) ) {
			return;
		}
		converged = ( d1Len < tolerance && d2Len < tolerance );
	}

	if( converged || depth >= MAX_DEPTH ) {
		recordHit( ( t1Min + t1Max ) * 0.5, ( t2Min + t2Max ) * 0.5 );
		return;
	}

	// Global tangent-cone uniqueness test + unclamped Newton leaf in local coordinates:
	// Since ||C_k'(t) - d_k|| <= 4 * err_k, requiring 32 * err_k < |d_k| * sin(theta)
	// (i.e. 1024 * errSq_k < lenSq_k * sinSqTheta) ensures sin(alpha_k) < sin(theta)/8 on both curves,
	// so the average tangent cones are strictly disjoint on [0,1]^2 => at most one intersection exists.
	if( haveTubeData ) {
		double lenSqProd = lenSq1 * lenSq2;
		if( std::isfinite( lenSqProd ) && lenSqProd > 0.0 ) {
			double chordCross = d1.x * d2.y - d1.y * d2.x;
			double sinSqTheta = ( chordCross * chordCross ) / lenSqProd;
			if( std::isfinite( sinSqTheta ) && sinSqTheta > 1e-4
			    && 1024.0 * errSq1 < lenSq1 * sinSqTheta
			    && 1024.0 * errSq2 < lenSq2 * sinSqTheta ) {
				glm::dvec2 diff = c2[0] - c1[0];
				double	   u = ( diff.x * d2.y - diff.y * d2.x ) / chordCross;
				double	   v = ( diff.x * d1.y - diff.y * d1.x ) / chordCross;
				if( u >= -0.15 && u <= 1.15 && v >= -0.15 && v <= 1.15 ) {
					// Shift both cubics to a common local origin to avoid cancellation at far-from-origin coordinates
					const glm::dvec2 origin = c1[0];
					const glm::dvec2 lc1[4] = { glm::dvec2( 0.0 ), c1[1] - origin, c1[2] - origin, c1[3] - origin };
					const glm::dvec2 lc2[4] = { c2[0] - origin, c2[1] - origin, c2[2] - origin, c2[3] - origin };

					// Run unclamped Newton to parameter convergence so out-of-domain roots are never clamped into [0, 1]
					bool newtonConverged = false;
					for( int iter = 0; iter < 8; ++iter ) {
						glm::dvec2 p1 = evalCubicBezier( lc1, u );
						glm::dvec2 p2 = evalCubicBezier( lc2, v );
						glm::dvec2 f = p1 - p2;
						double	   fSq = f.x * f.x + f.y * f.y;
						glm::dvec2 g1 = evalCubicBezierDeriv( lc1, u );
						glm::dvec2 g2 = evalCubicBezierDeriv( lc2, v );
						double	   det = g1.x * g2.y - g1.y * g2.x;
						if( ! std::isfinite( det ) || det * det <= 1e-8 * lenSqProd ) {
							break;
						}
						double du = -( f.x * g2.y - f.y * g2.x ) / det;
						double dv = ( g1.x * f.y - g1.y * f.x ) / det;
						if( ! std::isfinite( du ) || ! std::isfinite( dv ) ) {
							break;
						}
						u += du;
						v += dv;
						if( std::abs( du ) <= 1e-12 && std::abs( dv ) <= 1e-12 && fSq <= tolSq ) {
							newtonConverged = true;
							break;
						}
						if( u < -0.25 || u > 1.25 || v < -0.25 || v > 1.25 ) {
							break;
						}
					}
					if( newtonConverged && u >= 0.0 && u <= 1.0 && v >= 0.0 && v <= 1.0 ) {
						glm::dvec2 res = evalCubicBezier( lc1, u ) - evalCubicBezier( lc2, v );
						if( res.x * res.x + res.y * res.y <= tolSq ) {
							recordHit( t1Min + u * ( t1Max - t1Min ), t2Min + v * ( t2Max - t2Min ) );
							return;
						}
					}
				}
			}
		}
	}

	// Subdivide only the larger curve when ratio > 2x (diagSq ratio > 4x) to reduce branching from 4 to 2
	bool split1Only = finiteSq ? ( diagSq1 > diagSq2 * 4.0 ) : ( boxDiagonal( min1, max1 ) > boxDiagonal( min2, max2 ) * 2.0 );
	bool split2Only = ! split1Only && ( finiteSq ? ( diagSq2 > diagSq1 * 4.0 ) : ( boxDiagonal( min2, max2 ) > boxDiagonal( min1, max1 ) * 2.0 ) );

	if( split1Only ) {
		double	   t1Mid = ( t1Min + t1Max ) * 0.5;
		glm::dvec2 c1Left[4], c1Right[4];
		subdivideCubicMidpoint( c1, c1Left, c1Right );

		intersectCubicCubicRecursiveD<ExcludeCorner>( c1Left, t1Min, t1Mid, c2, t2Min, t2Max, tolerance, tolSq, results, depth + 1, remainingNodes, mergeThreshold, excludeEps );
		intersectCubicCubicRecursiveD<ExcludeCorner>( c1Right, t1Mid, t1Max, c2, t2Min, t2Max, tolerance, tolSq, results, depth + 1, remainingNodes, mergeThreshold, excludeEps );
	}
	else if( split2Only ) {
		double	   t2Mid = ( t2Min + t2Max ) * 0.5;
		glm::dvec2 c2Left[4], c2Right[4];
		subdivideCubicMidpoint( c2, c2Left, c2Right );

		intersectCubicCubicRecursiveD<ExcludeCorner>( c1, t1Min, t1Max, c2Left, t2Min, t2Mid, tolerance, tolSq, results, depth + 1, remainingNodes, mergeThreshold, excludeEps );
		intersectCubicCubicRecursiveD<ExcludeCorner>( c1, t1Min, t1Max, c2Right, t2Mid, t2Max, tolerance, tolSq, results, depth + 1, remainingNodes, mergeThreshold, excludeEps );
	}
	else {
		double	   t1Mid = ( t1Min + t1Max ) * 0.5;
		double	   t2Mid = ( t2Min + t2Max ) * 0.5;
		glm::dvec2 c1Left[4], c1Right[4], c2Left[4], c2Right[4];
		subdivideCubicMidpoint( c1, c1Left, c1Right );
		subdivideCubicMidpoint( c2, c2Left, c2Right );

		intersectCubicCubicRecursiveD<ExcludeCorner>( c1Left, t1Min, t1Mid, c2Left, t2Min, t2Mid, tolerance, tolSq, results, depth + 1, remainingNodes, mergeThreshold, excludeEps );
		intersectCubicCubicRecursiveD<ExcludeCorner>( c1Left, t1Min, t1Mid, c2Right, t2Mid, t2Max, tolerance, tolSq, results, depth + 1, remainingNodes, mergeThreshold, excludeEps );
		intersectCubicCubicRecursiveD<ExcludeCorner>( c1Right, t1Mid, t1Max, c2Left, t2Min, t2Mid, tolerance, tolSq, results, depth + 1, remainingNodes, mergeThreshold, excludeEps );
		intersectCubicCubicRecursiveD<ExcludeCorner>( c1Right, t1Mid, t1Max, c2Right, t2Mid, t2Max, tolerance, tolSq, results, depth + 1, remainingNodes, mergeThreshold, excludeEps );
	}
}

template<int ExcludeCorner, typename T>
inline void intersectCubicCubicImpl(
	const glm::tvec2<T> c1[4],
	const glm::tvec2<T> c2[4],
	T tolerance,
	std::vector<CurveIntersection<T>>& results,
	double excludeEps = 0.0 )
{
	results.clear();
	if( ! isFiniteCubic( c1 ) || ! isFiniteCubic( c2 ) || ! std::isfinite( tolerance ) || tolerance <= T( 0 ) ) {
		return;
	}

	glm::dvec2 p1[4], p2[4];
	for( int i = 0; i < 4; ++i ) {
		p1[i] = glm::dvec2( c1[i] );
		p2[i] = glm::dvec2( c2[i] );
	}
	double tol = static_cast<double>( tolerance );
	double tolSq = tol * tol;

	// Fast reject when whole-curve bounding boxes are disjoint
	glm::dvec2 min1, max1, min2, max2;
	cubicBoundingBox( p1, min1, max1 );
	cubicBoundingBox( p2, min2, max2 );
	double maxCoord = std::max( { std::abs( min1.x ), std::abs( max1.x ), std::abs( min1.y ), std::abs( max1.y ),
	                              std::abs( min2.x ), std::abs( max2.x ), std::abs( min2.y ), std::abs( max2.y ), 1.0 } );
	double boxEps = std::min( tol * 1e-3, std::numeric_limits<double>::epsilon() * 64.0 * maxCoord );
	if( ! boxesOverlap( min1, max1, min2, max2, boxEps ) ) {
		return;
	}

	// Work-bounded subdivision prevents exponential hang/OOM on degenerate or grazing curves
	constexpr double MERGE_THRESHOLD = 0.001;
	int				 remainingNodes = 16384;

	std::vector<CurveIntersection<double>> dResults;
	auto overlap = findCubicOverlap( p1, p2, tol );
	if( overlap.overlapped ) {
		// When curves share a partial sub-arc, skip only (shared1 vs shared2) and still check all
		// other sub-interval pairs so isolated crossings on looping curves are preserved.
		if( overlap.partial ) {
			const double r1[3][2] = { { 0.0, overlap.t1Lo },
			                          { overlap.t1Lo, overlap.t1Hi },
			                          { overlap.t1Hi, 1.0 } };
			const double r2[3][2] = { { 0.0, overlap.t2Lo },
			                          { overlap.t2Lo, overlap.t2Hi },
			                          { overlap.t2Hi, 1.0 } };

			std::vector<CurveIntersection<double>> remResults;
			for( int i = 0; i < 3; ++i ) {
				if( r1[i][1] <= r1[i][0] ) {
					continue;
				}
				glm::dvec2 sub1[4];
				subdivideCubicRange( p1, r1[i][0], r1[i][1], sub1 );
				for( int j = 0; j < 3; ++j ) {
					if( ( i == 1 && j == 1 ) || ( r2[j][1] <= r2[j][0] ) ) {
						continue;
					}
					glm::dvec2 sub2[4];
					subdivideCubicRange( p2, r2[j][0], r2[j][1], sub2 );
					intersectCubicCubicRecursiveD<ExcludeCorner>( sub1, r1[i][0], r1[i][1],
					                                              sub2, r2[j][0], r2[j][1],
					                                              tol, tolSq, remResults, 0, remainingNodes, MERGE_THRESHOLD, excludeEps );
				}
			}

			// Filter out artificial join-boundary contacts at the two ends of the excluded shared arc
			double joinEps = MERGE_THRESHOLD * 2.0;
			double joinA1 = overlap.t1Lo;
			double joinA2 = overlap.sameDirection ? overlap.t2Lo : overlap.t2Hi;
			double joinB1 = overlap.t1Hi;
			double joinB2 = overlap.sameDirection ? overlap.t2Hi : overlap.t2Lo;

			for( const auto& hit : remResults ) {
				bool atJoinA = std::abs( hit.t1 - joinA1 ) < joinEps && std::abs( hit.t2 - joinA2 ) < joinEps;
				bool atJoinB = std::abs( hit.t1 - joinB1 ) < joinEps && std::abs( hit.t2 - joinB2 ) < joinEps;
				if( ! atJoinA && ! atJoinB ) {
					results.emplace_back( static_cast<T>( hit.t1 ), static_cast<T>( hit.t2 ) );
				}
			}
		}
		return;
	}

	if constexpr( std::is_same_v<T, double> ) {
		intersectCubicCubicRecursiveD<ExcludeCorner>( p1, 0.0, 1.0, p2, 0.0, 1.0, tol, tolSq, results, 0, remainingNodes, MERGE_THRESHOLD, excludeEps );
	}
	else {
		intersectCubicCubicRecursiveD<ExcludeCorner>( p1, 0.0, 1.0, p2, 0.0, 1.0, tol, tolSq, dResults, 0, remainingNodes, MERGE_THRESHOLD, excludeEps );
		results.reserve( dResults.size() );
		for( const auto& hit : dResults ) {
			results.emplace_back( static_cast<T>( hit.t1 ), static_cast<T>( hit.t2 ) );
		}
	}
}

} // namespace detail

//! Find isolated intersections between cubics \a c1 and \a c2 into \a results (reusable output buffer).
//! \a tolerance controls accuracy. Coincident or overlapping arcs are excluded (consistent with intersectLineLine).
template<typename T>
inline void intersectCubicCubic(
	const glm::tvec2<T> c1[4],
	const glm::tvec2<T> c2[4],
	T tolerance,
	std::vector<CurveIntersection<T>>& results )
{
	detail::intersectCubicCubicImpl<0>( c1, c2, tolerance, results );
}

//! Find isolated intersections between cubics \a c1 and \a c2 using work-bounded recursive subdivision.
//! \a tolerance controls accuracy. Coincident or overlapping arcs are excluded (consistent with intersectLineLine).
template<typename T>
inline std::vector<CurveIntersection<T>> intersectCubicCubic(
	const glm::tvec2<T> c1[4],
	const glm::tvec2<T> c2[4],
	T tolerance = T( 1e-6 ) )
{
	std::vector<CurveIntersection<T>> results;
	intersectCubicCubic( c1, c2, tolerance, results );
	return results;
}

//! Find isolated self-intersection in planar cubic \a c using exact closed-form algebraic solution.
//! A non-degenerate planar cubic Bezier has at most one loop self-intersection; collinear or near-collinear
//! foldbacks whose entire control polygon lies within \a tolerance of a line are excluded (consistent with cubicsOverlap).
//! \a minSeparation filters out near-cusp / near-coincident parameter pairs.
template<typename T>
inline std::vector<CurveIntersection<T>> selfIntersectCubic(
	const glm::tvec2<T> c[4],
	T tolerance = T( 1e-6 ),
	T minSeparation = T( 0.01 ) )
{
	std::vector<CurveIntersection<T>> results;

	if( ! detail::isFiniteCubic( c ) || ! std::isfinite( tolerance ) || tolerance <= T( 0 ) || ! std::isfinite( minSeparation ) ) {
		return results;
	}

	// Pre-scale control points by exact power of 2 before differencing so extreme finite coordinates (up to DBL_MAX)
	// cannot overflow when forming power-basis coefficients, while preserving exact mantissa bits for translation invariance.
	double maxAbs = 0.0;
	for( int i = 0; i < 4; ++i ) {
		maxAbs = std::max( maxAbs, std::max( std::abs( static_cast<double>( c[i].x ) ), std::abs( static_cast<double>( c[i].y ) ) ) );
	}
	if( ! std::isfinite( maxAbs ) || maxAbs <= 0.0 ) {
		return results;
	}
	int coordExp = 0;
	static_cast<void>( std::frexp( maxAbs, &coordExp ) );
	glm::dvec2 p0( std::ldexp( static_cast<double>( c[0].x ), -coordExp ),
	               std::ldexp( static_cast<double>( c[0].y ), -coordExp ) );
	glm::dvec2 dp[4] = {
		glm::dvec2( 0.0 ),
		glm::dvec2( std::ldexp( static_cast<double>( c[1].x ), -coordExp ), std::ldexp( static_cast<double>( c[1].y ), -coordExp ) ) - p0,
		glm::dvec2( std::ldexp( static_cast<double>( c[2].x ), -coordExp ), std::ldexp( static_cast<double>( c[2].y ), -coordExp ) ) - p0,
		glm::dvec2( std::ldexp( static_cast<double>( c[3].x ), -coordExp ), std::ldexp( static_cast<double>( c[3].y ), -coordExp ) ) - p0
	};

	// Power-basis coefficients: P(t) - P(0) = A*t^3 + B*t^2 + C*t (all components bounded <= 16)
	glm::dvec2 A = dp[3] - 3.0 * dp[2] + 3.0 * dp[1];
	glm::dvec2 B = 3.0 * ( dp[2] - 2.0 * dp[1] );
	glm::dvec2 C = 3.0 * dp[1];

	// Rescale coefficients by exact power of 2 so far-translated small curves also have unit-magnitude An, Bn, Cn
	double maxCoef = std::max( { std::abs( A.x ), std::abs( A.y ),
	                             std::abs( B.x ), std::abs( B.y ),
	                             std::abs( C.x ), std::abs( C.y ) } );
	if( ! std::isfinite( maxCoef ) || maxCoef <= 0.0 ) {
		return results;
	}
	int coefExp = 0;
	static_cast<void>( std::frexp( maxCoef, &coefExp ) );
	glm::dvec2 An = glm::dvec2( std::ldexp( A.x, -coefExp ), std::ldexp( A.y, -coefExp ) );
	glm::dvec2 Bn = glm::dvec2( std::ldexp( B.x, -coefExp ), std::ldexp( B.y, -coefExp ) );
	glm::dvec2 Cn = glm::dvec2( std::ldexp( C.x, -coefExp ), std::ldexp( C.y, -coefExp ) );

	// For P(t1) == P(t2) with t1 != t2, let s = t1 + t2, q = t1^2 + t1*t2 + t2^2 = s^2 - t1*t2:
	//   A*q + B*s + C = 0
	// Crossing with A and B yields:
	//   s = -(A x C) / (A x B),  q = (B x C) / (A x B)
	// and t1, t2 are roots of t^2 - s*t + (s^2 - q) = 0 with discriminant delta = 4*q - 3*s^2.
	// If A x B == 0, the curve is quadratic or collinear and cannot have an isolated loop crossing.
	// Near-collinear rounding noise is filtered below via the control-polygon collinearity and residual checks.
	double d = An.x * Bn.y - An.y * Bn.x;
	if( ! std::isfinite( d ) || d == 0.0 ) {
		return results;
	}

	double s = -( An.x * Cn.y - An.y * Cn.x ) / d;
	double q = ( Bn.x * Cn.y - Bn.y * Cn.x ) / d;
	double delta = 4.0 * q - 3.0 * s * s;
	if( ! std::isfinite( delta ) || delta <= 0.0 ) {
		return results;
	}

	double sqrtDelta = std::sqrt( delta );
	double t1 = 0.5 * ( s - sqrtDelta );
	double t2 = 0.5 * ( s + sqrtDelta );

	constexpr double END_EPS = 1e-9;
	if( t1 < -END_EPS || t2 > 1.0 + END_EPS ) {
		return results;
	}
	t1 = std::clamp( t1, 0.0, 1.0 );
	t2 = std::clamp( t2, 0.0, 1.0 );

	if( t2 <= t1 || ( t2 - t1 ) < static_cast<double>( minSeparation ) ) {
		return results;
	}

	double tolScaled = std::ldexp( static_cast<double>( tolerance ), -coordExp );

	// Reject rotated/near-collinear foldbacks whose entire control polygon lies within tolerance (or roundoff) of a line
	glm::dvec2 axis( 0.0 );
	double	   axisLen = 0.0;
	for( int i = 1; i < 4; ++i ) {
		double len = std::hypot( dp[i].x, dp[i].y );
		if( len > axisLen ) {
			axisLen = len;
			axis = dp[i];
		}
	}
	if( ! std::isfinite( axisLen ) || axisLen <= 0.0 ) {
		return results;
	}
	glm::dvec2 u = axis / axisLen;
	double	   collinearTol = std::max( tolScaled, 64.0 * std::numeric_limits<double>::epsilon() * axisLen );
	bool	   allCollinear = true;
	for( int i = 1; i < 4; ++i ) {
		if( std::abs( u.x * dp[i].y - u.y * dp[i].x ) > collinearTol ) {
			allCollinear = false;
			break;
		}
	}
	if( allCollinear ) {
		return results;
	}

	// Verify geometric residual (rejects ill-conditioned near-collinear noise)
	glm::dvec2 diff = evalCubicBezier( dp, t1 ) - evalCubicBezier( dp, t2 );
	double	   checkTol = std::max( tolScaled, 1e-12 * maxCoef );
	double	   resLen = std::hypot( diff.x, diff.y );
	if( ! std::isfinite( resLen ) || resLen > checkTol ) {
		return results;
	}

	results.emplace_back( static_cast<T>( t1 ), static_cast<T>( t2 ) );
	return results;
}

union half_float
{
	uint16_t u;
	struct {
		uint16_t Mantissa : 10;
		uint16_t Exponent : 5;
		uint16_t Sign : 1;
	};
};

CI_API half_float floatToHalf( float f );
CI_API float halfToFloat( half_float h );

} // namespace cinder

#if defined( _MSC_VER ) && ( _MSC_VER < 1800 )
// define math.h functions that aren't defined until vc120
namespace std {

inline bool isfinite( float arg )	{ return _finite( arg ) != 0; }
inline bool isfinite( double arg )	{ return _finite( arg ) != 0; }
inline bool isnan( float arg )		{ return _isnan( arg ) != 0; }
inline bool isnan( double arg )		{ return _isnan( arg ) != 0; }

// note that while these round* variants follow the basic premise of c99 implementations (numbers with fractional parts of 0.5 should be
// rounded away from zero), they are not 100% compliable implementations since they do not cover all edge cases like NaN's, inifinite numbers, etc.
inline double	round( double x )	{ return floor( x < 0 ? x - 0.5 : x + 0.5 ); }
inline float	roundf( float x )	{ return floorf( x < 0 ? x - 0.5f : x + 0.5f );	}
inline long int lround( double x )	{ return (long int)( x < 0 ? x - 0.5 : x + 0.5 ); }
inline long int lroundf( float x )	{ return (long int)( x < 0 ? x - 0.5f : x + 0.5f );	}

} // namespace std
#endif // defined( _MSC_VER ) && ( _MSC_VER < 1800 )
