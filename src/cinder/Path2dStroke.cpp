/*
 Copyright (c) 2025, The Cinder Project, All rights reserved.

 This code includes algorithms ported from the Kurbo library
 (https://github.com/linebender/kurbo) by Raph Levien, which is licensed
 under either the Apache License, Version 2.0 or the MIT license, at your
 option. See the Kurbo repository for full license text.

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

/* Most of this code is due to the excellent work of Raph Levien, described here, and ported from the Kurbo library: https://raphlinus.github.io/curves/2022/09/09/parallel-beziers.html */

#include "cinder/Path2d.h"
#include "cinder/Shape2d.h"
#include "cinder/CinderMath.h"
#include "cinder/CinderGlm.h"
#include <cmath>
#include <algorithm>
#include <array>
#include <vector>
#include <optional>
#include <limits>

namespace cinder {

namespace {

// Constants
constexpr double PI = 3.14159265358979323846;

// Offset algorithm constants (matching upstream linebender/kurbo PR #628)
constexpr double SPLIT_MARGIN = 1e-6;
constexpr double ROUND_ULPS = 8.0;
constexpr size_t MAX_DEPTH = 12;
constexpr double CUSP_EPSILON = 1e-12;
constexpr double STUB_MAX_PARAM = 0.05;
constexpr double STUB_MAX_EXTENT = 1.0 / 8.0;
constexpr double DET_EPSILON = 1e-9;
constexpr double TIP_MAX_WIDTH = 0.01;
constexpr double TURN_MAX_WIDTH = 0.03;
constexpr double CUSP_MAX_WIDTH = 0.03;
constexpr double TIP_REACH = 8.0;
constexpr double TURN_REACH = 4.0;
constexpr double TIP_SPLIT_RATIO = 2.0;
constexpr double DIM_TUNE = 0.25;
constexpr double ESTIMATE_SAFETY = 1.2;
constexpr double OSCULATING_MAX_SLIP = 0.5;
constexpr double OSCULATING_MAX_CUSP_RATIO = 3.0;
constexpr double FALLBACK_MAX_CUSP_RATIO = 64.0;
constexpr double TAN_DIST_EPSILON = 1e-12;
constexpr double UTAN_EPSILON = 1e-12;
constexpr double DASH_ACCURACY = 1e-6;

constexpr std::array<double, 2> SIDE_SIGNS = { 1.0, -1.0 };
constexpr std::array<double, 8> OFFSET_SAMPLES = {
	0.3125, 0.6875, 0.1875, 0.8125, 0.4375, 0.5625, 0.0625, 0.9375
};

inline bool isFinite( const glm::dvec2& v )
{
	return std::isfinite( v.x ) && std::isfinite( v.y );
}

inline bool isFiniteFloatRange( const glm::dvec2& v )
{
	constexpr double MAX_F = static_cast<double>( std::numeric_limits<float>::max() );
	return std::isfinite( v.x ) && std::isfinite( v.y ) && std::abs( v.x ) <= MAX_F && std::abs( v.y ) <= MAX_F;
}

inline glm::dvec2 normalizeOr( const glm::dvec2& v, const glm::dvec2& fallback = glm::dvec2( 1.0, 0.0 ) )
{
	double len2 = glm::length2( v );
	if( ! std::isfinite( len2 ) || len2 <= 0.0 )
		return fallback;
	return v * ( 1.0 / std::sqrt( len2 ) );
}


struct PathEl {
	Path2d::SegmentType type;
	glm::dvec2			p1;
	glm::dvec2			p2;
	glm::dvec2			p3;

	static PathEl moveTo( const glm::dvec2& p ) { return { Path2d::MOVETO, p, {}, {} }; }

	static PathEl lineTo( const glm::dvec2& p ) { return { Path2d::LINETO, p, {}, {} }; }

	static PathEl quadTo( const glm::dvec2& ctrl, const glm::dvec2& end ) { return { Path2d::QUADTO, ctrl, end, {} }; }

	static PathEl curveTo( const glm::dvec2& c1, const glm::dvec2& c2, const glm::dvec2& end ) { return { Path2d::CUBICTO, c1, c2, end }; }

	static PathEl close() { return { Path2d::CLOSE, {}, {}, {} }; }
};

class BezPathD {
  public:
	BezPathD() = default;

	void moveTo( const glm::dvec2& p ) { mElements.push_back( PathEl::moveTo( p ) ); }

	void lineTo( const glm::dvec2& p ) { mElements.push_back( PathEl::lineTo( p ) ); }

	void quadTo( const glm::dvec2& ctrl, const glm::dvec2& end ) { mElements.push_back( PathEl::quadTo( ctrl, end ) ); }

	void curveTo( const glm::dvec2& c1, const glm::dvec2& c2, const glm::dvec2& end ) { mElements.push_back( PathEl::curveTo( c1, c2, end ) ); }

	void closePath() { mElements.push_back( PathEl::close() ); }

	void clear() { mElements.clear(); }

	void reserve( size_t n ) { mElements.reserve( n ); }

	bool   empty() const { return mElements.empty(); }
	size_t size() const { return mElements.size(); }

	const std::vector<PathEl>& elements() const { return mElements; }
	std::vector<PathEl>&	   elements() { return mElements; }

	const PathEl& operator[]( size_t i ) const { return mElements[i]; }
	PathEl&		  operator[]( size_t i ) { return mElements[i]; }

	auto begin() { return mElements.begin(); }
	auto end() { return mElements.end(); }
	auto begin() const { return mElements.begin(); }
	auto end() const { return mElements.end(); }

  private:
	std::vector<PathEl> mElements;
};

struct CubicBezD {
	glm::dvec2 p0, p1, p2, p3;

	CubicBezD() = default;
	CubicBezD( const glm::dvec2& p0_, const glm::dvec2& p1_, const glm::dvec2& p2_, const glm::dvec2& p3_ )
		: p0( p0_ )
		, p1( p1_ )
		, p2( p2_ )
		, p3( p3_ )
	{
	}

	const glm::dvec2* data() const { return &p0; }
	glm::dvec2*		  data() { return &p0; }

	glm::dvec2 eval( double t ) const
	{
		glm::dvec2 p[4] = { p0, p1, p2, p3 };
		return evalCubicBezier( p, t );
	}

	glm::dvec2 evalDeriv( double t ) const
	{
		glm::dvec2 p[4] = { p0, p1, p2, p3 };
		return evalCubicBezierDeriv( p, t );
	}

	CubicBezD subsegment( double t0, double t1 ) const
	{
		glm::dvec2 sp0 = eval( t0 );
		glm::dvec2 sp3 = eval( t1 );
		double	   scale = ( t1 - t0 ) * ( 1.0 / 3.0 );
		glm::dvec2 sp1 = sp0 + scale * evalDeriv( t0 );
		glm::dvec2 sp2 = sp3 - scale * evalDeriv( t1 );
		return CubicBezD( sp0, sp1, sp2, sp3 );
	}

	bool operator!=( const CubicBezD& o ) const
	{
		return p0 != o.p0 || p1 != o.p1 || p2 != o.p2 || p3 != o.p3;
	}

	double arclen( double accuracy = 1e-6 ) const
	{
		glm::dvec2 p[4] = { p0, p1, p2, p3 };
		return calcCubicBezierArcLength( p );
	}
};

struct QuadBezD {
	glm::dvec2 p0, p1, p2;

	QuadBezD() = default;
	QuadBezD( const glm::dvec2& p0_, const glm::dvec2& p1_, const glm::dvec2& p2_ )
		: p0( p0_ )
		, p1( p1_ )
		, p2( p2_ )
	{
	}

	const glm::dvec2* data() const { return &p0; }
	glm::dvec2*		  data() { return &p0; }

	glm::dvec2 eval( double t ) const
	{
		glm::dvec2 p[3] = { p0, p1, p2 };
		return evalQuadraticBezier( p, t );
	}

	glm::dvec2 evalDeriv( double t ) const
	{
		double mt = 1.0 - t;
		return 2.0 * ( mt * ( p1 - p0 ) + t * ( p2 - p1 ) );
	}
};

inline BezPathD toDoublePrecision( const Path2d& path )
{
	BezPathD result;
	result.reserve( path.getNumSegments() + 1 );

	const auto& points = path.getPoints();
	const auto& segments = path.getSegments();

	if( points.empty() ) {
		return result;
	}

	result.moveTo( glm::dvec2( points[0] ) );

	size_t ptIdx = 1;
	for( size_t i = 0; i < segments.size(); ++i ) {
		switch( segments[i] ) {
			case Path2d::MOVETO:
				result.moveTo( glm::dvec2( points[ptIdx++] ) );
				break;
			case Path2d::LINETO:
				result.lineTo( glm::dvec2( points[ptIdx++] ) );
				break;
			case Path2d::QUADTO:
				result.quadTo( glm::dvec2( points[ptIdx] ), glm::dvec2( points[ptIdx + 1] ) );
				ptIdx += 2;
				break;
			case Path2d::CUBICTO:
				result.curveTo( glm::dvec2( points[ptIdx] ), glm::dvec2( points[ptIdx + 1] ), glm::dvec2( points[ptIdx + 2] ) );
				ptIdx += 3;
				break;
			case Path2d::CLOSE:
				result.closePath();
				break;
		}
	}

	return result;
}

inline bool allElementsFiniteFloatRange( const BezPathD& bezPath )
{
	for( const auto& el : bezPath ) {
		switch( el.type ) {
			case Path2d::MOVETO:
			case Path2d::LINETO:
				if( ! isFiniteFloatRange( el.p1 ) )
					return false;
				break;
			case Path2d::QUADTO:
				if( ! isFiniteFloatRange( el.p1 ) || ! isFiniteFloatRange( el.p2 ) )
					return false;
				break;
			case Path2d::CUBICTO:
				if( ! isFiniteFloatRange( el.p1 ) || ! isFiniteFloatRange( el.p2 ) || ! isFiniteFloatRange( el.p3 ) )
					return false;
				break;
			case Path2d::CLOSE:
				break;
		}
	}
	return true;
}

inline Path2d bezPathToPath2d( const BezPathD& bezPath )
{
	Path2d result;

	for( const auto& el : bezPath ) {
		switch( el.type ) {
			case Path2d::MOVETO:
				result.moveTo( glm::vec2( el.p1 ) );
				break;

			case Path2d::LINETO:
				result.lineTo( glm::vec2( el.p1 ) );
				break;

			case Path2d::QUADTO:
				result.quadTo( glm::vec2( el.p1 ), glm::vec2( el.p2 ) );
				break;

			case Path2d::CUBICTO:
				result.curveTo( glm::vec2( el.p1 ), glm::vec2( el.p2 ), glm::vec2( el.p3 ) );
				break;

			case Path2d::CLOSE:
				result.close();
				break;
		}
	}

	return result;
}

inline Shape2d bezPathToShape2d( const BezPathD& bezPath )
{
	Shape2d result;
	Path2d	currentContour;
	bool	hasMoveTo = false;

	for( const auto& el : bezPath ) {
		switch( el.type ) {
			case Path2d::MOVETO:
				if( hasMoveTo && ! currentContour.empty() ) {
					result.appendContour( currentContour );
					currentContour.clear();
				}
				currentContour.moveTo( glm::vec2( el.p1 ) );
				hasMoveTo = true;
				break;

			case Path2d::LINETO:
				currentContour.lineTo( glm::vec2( el.p1 ) );
				break;

			case Path2d::QUADTO:
				currentContour.quadTo( glm::vec2( el.p1 ), glm::vec2( el.p2 ) );
				break;

			case Path2d::CUBICTO:
				currentContour.curveTo( glm::vec2( el.p1 ), glm::vec2( el.p2 ), glm::vec2( el.p3 ) );
				break;

			case Path2d::CLOSE:
				currentContour.close();
				break;
		}
	}

	if( ! currentContour.empty() ) {
		result.appendContour( currentContour );
	}

	return result;
}

inline QuadBezD derivAsCurve( const CubicBezD& c )
{
	return QuadBezD( 3.0 * ( c.p1 - c.p0 ), 3.0 * ( c.p2 - c.p1 ), 3.0 * ( c.p3 - c.p2 ) );
}

inline glm::dvec2 startTangent( const CubicBezD& c )
{
	glm::dvec2 d = c.p1 - c.p0;
	if( glm::length2( d ) < 1e-12 ) {
		d = c.p2 - c.p0;
		if( glm::length2( d ) < 1e-12 ) {
			d = c.p3 - c.p0;
		}
	}
	double len = glm::length( d );
	return ( len > 0.0 ) ? d / len : glm::dvec2( 1.0, 0.0 );
}

inline glm::dvec2 endTangent( const CubicBezD& c )
{
	glm::dvec2 d = c.p3 - c.p2;
	if( glm::length2( d ) < 1e-12 ) {
		d = c.p3 - c.p1;
		if( glm::length2( d ) < 1e-12 ) {
			d = c.p3 - c.p0;
		}
	}
	double len = glm::length( d );
	return ( len > 0.0 ) ? d / len : glm::dvec2( 1.0, 0.0 );
}

enum class CuspType { Loop, DoubleInflection };

// Slow-point, tip, and cusp helpers (ported from upstream linebender/kurbo PR #628)

constexpr std::array<double, 2> NO_TIPS = {
	std::numeric_limits<double>::quiet_NaN(),
	std::numeric_limits<double>::quiet_NaN()
};

struct SlowPoints {
	std::array<double, 2> values = { 0.0, 0.0 };
	size_t				  count = 0;

	bool		  empty() const { return count == 0; }
	const double* begin() const { return values.data(); }
	const double* end() const { return values.data() + count; }
};

struct TipSplits {
	std::array<double, 2> tips = NO_TIPS;
	std::array<double, 6> splits = {};
	size_t				  splitCount = 0;

	bool		  emptySplits() const { return splitCount == 0; }
	const double* splitsBegin() const { return splits.data(); }
	const double* splitsEnd() const { return splits.data() + splitCount; }
};

inline bool isPoint( const CubicBezD& c )
{
	return c.p0 == c.p1 && c.p1 == c.p2 && c.p2 == c.p3;
}

inline std::pair<glm::dvec2, glm::dvec2> zeroHandleFactor( const glm::dvec2& q0, const glm::dvec2& q1, const glm::dvec2& q2 )
{
	glm::dvec2 a = 2.0 * q1;
	return { a, ( q0 == glm::dvec2( 0.0 ) ) ? ( q2 - a ) : ( q0 - a ) };
}

inline double cuspSpeedSquared( const CubicBezD& c, double dimension )
{
	glm::dvec2 d01 = c.p1 - c.p0;
	glm::dvec2 d12 = c.p2 - c.p1;
	glm::dvec2 d23 = c.p3 - c.p2;
	return 6.0 * std::sqrt( std::max( glm::length2( d12 - d01 ), glm::length2( d23 - d12 ) ) ) * dimension;
}

inline double turnSpeedSquared( const CubicBezD& c )
{
	glm::dvec2 c2Start = ( c.p2 - c.p1 ) - ( c.p1 - c.p0 );
	glm::dvec2 c2End = ( c.p3 - c.p2 ) - ( c.p2 - c.p1 );
	return ( 36.0 * TURN_MAX_WIDTH * TURN_MAX_WIDTH ) * std::max( glm::length2( c2Start ), glm::length2( c2End ) );
}

inline bool mayHaveSlowPoint( const CubicBezD& c, double maxWidth, double dimension )
{
	glm::dvec2 q0 = c.p1 - c.p0;
	glm::dvec2 q1 = c.p2 - c.p1;
	glm::dvec2 q2 = c.p3 - c.p2;

	double sharp = 4.0 * maxWidth * maxWidth;
	double narrow = 4.0 * CUSP_MAX_WIDTH * CUSP_MAX_WIDTH;
	double cusp = ( 4.0 / 9.0 ) * dimension * dimension;

	if( q0 == glm::dvec2( 0.0 ) || q2 == glm::dvec2( 0.0 ) ) {
		auto [a, m] = zeroHandleFactor( q0, q1, q2 );
		double aA = glm::length2( a );
		double aM = glm::dot( a, m );
		double mM = glm::length2( m );
		if( ! ( aM < 0.0 && 9.0 * aM * aM > 8.0 * aA * mM && -3.0 * aM < 4.0 * mM && aA + 3.0 * aM + 2.0 * mM > 0.0 ) ) {
			return false;
		}
		double smallest, denominator;
		if( -aM < mM ) {
			smallest = aA * mM - aM * aM;
			denominator = mM;
		}
		else {
			smallest = aA + 2.0 * aM + mM;
			denominator = 1.0;
		}
		double bound = 9.0 * aM * aM * smallest;
		denominator = 16.0 * mM * mM * denominator;
		double c2 = std::max( 0.25 * aA, 0.25 * aA + aM + mM );
		return ! ( bound > sharp * c2 * denominator
				   && ( bound > narrow * c2 * denominator || bound * bound > cusp * c2 * denominator * denominator ) );
	}

	double q0q0 = glm::length2( q0 );
	double q1q1 = glm::length2( q1 );
	double q2q2 = glm::length2( q2 );
	double q0q1 = glm::dot( q0, q1 );
	double q1q2 = glm::dot( q1, q2 );
	double q0q2 = glm::dot( q0, q2 );

	double smallest = std::min( { q0q0, q0q1, ( 2.0 * q1q1 + q0q2 ) * ( 1.0 / 3.0 ), q1q2, q2q2 } );
	double c2 = std::max( q0q0 - 2.0 * q0q1 + q1q1, q1q1 - 2.0 * q1q2 + q2q2 );
	return ! ( smallest > sharp * c2 && ( smallest > narrow * c2 || smallest * smallest > cusp * c2 ) );
}

SlowPoints slowPoints( const CubicBezD& c, double speedSquared )
{
	SlowPoints minima;
	glm::dvec2 q0 = c.p1 - c.p0;
	glm::dvec2 q1 = c.p2 - c.p1;
	glm::dvec2 q2 = c.p3 - c.p2;
	double	   limit = speedSquared * ( 1.0 / 9.0 );

	if( q0 == glm::dvec2( 0.0 ) || q2 == glm::dvec2( 0.0 ) ) {
		auto [a, m] = zeroHandleFactor( q0, q1, q2 );
		double aA = glm::length2( a );
		double aM = glm::dot( a, m );
		double mM = glm::length2( m );
		double discriminant = 9.0 * aM * aM - 8.0 * aA * mM;
		if( aM < 0.0 && discriminant > 0.0 ) {
			double t = ( -3.0 * aM + std::sqrt( discriminant ) ) / ( 4.0 * mM );
			if( t < 1.0 && t * t * glm::length2( a + t * m ) <= limit ) {
				minima.values[minima.count++] = ( q0 == glm::dvec2( 0.0 ) ) ? t : ( 1.0 - t );
			}
		}
		return minima;
	}

	double q0q1 = glm::dot( q0, q1 );
	double q1q2 = glm::dot( q1, q2 );
	double q0q2 = glm::dot( q0, q2 );
	double q0q0 = glm::length2( q0 );
	double q1q1 = glm::length2( q1 );
	double q2q2 = glm::length2( q2 );

	double b[4] = {
		3.0 * ( q0q1 - q0q0 ),
		q0q2 - 3.0 * q0q1 + 2.0 * q1q1,
		3.0 * q1q2 - 2.0 * q1q1 - q0q2,
		3.0 * ( q2q2 - q1q2 )
	};

	bool negative = false;
	bool rising = false;
	for( double x : b ) {
		negative |= ( x < 0.0 );
		rising |= ( negative && x > 0.0 );
	}
	if( ! rising ) {
		return minima;
	}

	constexpr double INSIDE = 1e-12;
	double			 c0 = b[0];
	double			 c1 = 3.0 * ( b[1] - b[0] );
	double			 c2 = 3.0 * ( b[0] - 2.0 * b[1] + b[2] );
	double			 c3 = b[3] - 3.0 * b[2] + 3.0 * b[1] - b[0];

	double roots[3];
	int	   nRoots = solveCubicStable( c0, c1, c2, c3, roots );
	for( int i = 0; i < nRoots; ++i ) {
		double t = roots[i];
		double slope = c1 + t * ( 2.0 * c2 + t * 3.0 * c3 );
		if( t > INSIDE && t < 1.0 - INSIDE && slope > 0.0 && minima.count < 2 ) {
			minima.values[minima.count++] = t;
		}
	}
	if( minima.count == 2 && minima.values[0] > minima.values[1] ) {
		std::swap( minima.values[0], minima.values[1] );
	}
	return minima;
}

std::optional<CuspType> detectCuspAt( const CubicBezD& c, double dimension, const SlowPoints& minima )
{
	glm::dvec2 d01 = c.p1 - c.p0;
	glm::dvec2 d23 = c.p3 - c.p2;
	if( glm::length2( d01 ) == 0.0 || glm::length2( d23 ) == 0.0 ) {
		return std::nullopt;
	}

	QuadBezD q = derivAsCurve( c );
	for( double t : minima ) {
		glm::dvec2 d = q.eval( t );
		glm::dvec2 d2 = q.evalDeriv( t );
		double	   dLen2 = glm::length2( d );
		double	   d2Len2 = glm::length2( d2 );
		if( dLen2 <= std::sqrt( d2Len2 ) * dimension && dLen2 < ( CUSP_MAX_WIDTH * CUSP_MAX_WIDTH ) * d2Len2 ) {
			glm::dvec2 d02 = c.p2 - c.p0;
			glm::dvec2 d03 = c.p3 - c.p0;
			double	   det012 = cross2d( d01, d02 );
			double	   det013 = cross2d( d01, d03 );
			double	   det023 = cross2d( d02, d03 );
			double	   a = 3.0 * det012 + det023 - 2.0 * det013;
			double	   b = -3.0 * det012 + det013;
			double	   cc = det012;
			double	   disc = b * b - 4.0 * a * cc;
			if( disc > 0.0 ) {
				return CuspType::DoubleInflection;
			}
			else {
				return CuspType::Loop;
			}
		}
	}
	return std::nullopt;
}

std::optional<CubicBezD> regularizeCuspAt( const CubicBezD& c, double dimension, const SlowPoints& minima )
{
	auto cuspType = detectCuspAt( c, dimension, minima );
	if( ! cuspType.has_value() ) {
		return std::nullopt;
	}

	CubicBezD  result = c;
	glm::dvec2 d01 = result.p1 - result.p0;
	double	   d01h = glm::length( d01 );
	glm::dvec2 d23 = result.p3 - result.p2;
	double	   d23h = glm::length( d23 );

	switch( *cuspType ) {
		case CuspType::Loop:
			if( d01h > 0.0 ) {
				result.p1 += ( dimension / d01h ) * d01;
			}
			if( d23h > 0.0 ) {
				result.p2 -= ( dimension / d23h ) * d23;
			}
			return result;
		case CuspType::DoubleInflection:
			{
				bool nudge0 = d01h > 2.0 * dimension;
				bool nudge1 = d23h > 2.0 * dimension;
				if( nudge0 ) {
					result.p1 -= ( dimension / d01h ) * d01;
				}
				if( nudge1 ) {
					result.p2 += ( dimension / d23h ) * d23;
				}
				if( nudge0 || nudge1 ) {
					return result;
				}
				return std::nullopt;
			}
	}
	return std::nullopt;
}

TipSplits tipSplitsAt( const CubicBezD& c, const SlowPoints& minima )
{
	constexpr double MIN_GAP = 1e-14;
	QuadBezD		 q = derivAsCurve( c );
	TipSplits		 result;
	size_t			 nTips = 0;
	double			 last = 0.0;

	for( double t : minima ) {
		double speedSquared = glm::length2( q.eval( t ) );
		double accelSquared = glm::length2( q.evalDeriv( t ) );
		double widthSquared = speedSquared / accelSquared;
		if( ! ( widthSquared < TURN_MAX_WIDTH * TURN_MAX_WIDTH ) ) {
			continue;
		}
		double reachFactor;
		if( widthSquared < TIP_MAX_WIDTH * TIP_MAX_WIDTH ) {
			result.tips[nTips++] = t;
			reachFactor = TIP_REACH;
		}
		else {
			reachFactor = TURN_REACH;
		}
		double reach = reachFactor * std::sqrt( widthSquared );
		double candidates[3] = { t - reach, t, t + reach };
		for( double split : candidates ) {
			if( split > last + MIN_GAP && split < 1.0 - MIN_GAP && result.splitCount < 6 ) {
				result.splits[result.splitCount++] = split;
				last = split;
			}
		}
	}
	return result;
}

std::pair<CubicBezD, TipSplits> regularizeAndSplitTips( const CubicBezD& c, double tolerance )
{
	double	   dimension = tolerance * DIM_TUNE;
	SlowPoints minima = slowPoints( c, std::max( cuspSpeedSquared( c, dimension ), turnSpeedSquared( c ) ) );
	if( minima.empty() ) {
		return { c, TipSplits() };
	}
	auto regularized = regularizeCuspAt( c, dimension, minima );
	if( ! regularized.has_value() ) {
		return { c, tipSplitsAt( c, minima ) };
	}
	SlowPoints regMinima = slowPoints( *regularized, turnSpeedSquared( *regularized ) );
	return { *regularized, tipSplitsAt( *regularized, regMinima ) };
}

// Offset approximation fits, geometric bounds, and osculating-parabola error estimate

enum class EndpointSide : size_t {
	Start = 0,
	End = 1
};

struct OffsetRec {
	double				  t0;
	double				  t1;
	glm::dvec2			  utan0;
	glm::dvec2			  utan1;
	std::array<double, 2> cusp0;
	std::array<double, 2> cusp1;
	size_t				  depth;

	std::pair<OffsetRec, OffsetRec> split( double t, const glm::dvec2& utanT, double kappaD ) const
	{
		std::array<double, 2> cuspT = { kappaD + 1.0, -kappaD + 1.0 };
		OffsetRec			  first = *this;
		first.t1 = t;
		first.utan1 = utanT;
		first.cusp1 = cuspT;
		first.depth = depth + 1;

		OffsetRec second = *this;
		second.t0 = t;
		second.utan0 = utanT;
		second.cusp0 = cuspT;
		second.depth = depth + 1;
		return { first, second };
	}
};

struct Acceptance {
	bool				  accepted = false;
	std::optional<double> split;
};

struct OffsetFit {
	CubicBezD approx;
	CubicBezD delta;
	bool	  clamped = false;
};

using OffsetOutputs = std::array<BezPathD*, 2>;

inline double nanPropagatingMax( double a, double b )
{
	return ( std::isnan( a ) || b <= a ) ? a : b;
}

inline std::pair<double, double> drawArcParams( const glm::dvec2& utan0, const glm::dvec2& utan1 )
{
	double cosTh = glm::dot( utan1, utan0 );
	double sinTh = cross2d( utan1, utan0 );
	double cosHalf = std::sqrt( std::max( 0.5 * ( 1.0 + cosTh ), 0.0 ) );
	double sinHalf = std::copysign( std::sqrt( std::max( 0.5 * ( 1.0 - cosTh ), 0.0 ) ), sinTh );
	double a = ( 4.0 / 3.0 ) * sinHalf / ( 1.0 + cosHalf );
	return { a, -a };
}

inline std::optional<glm::dvec2> unitNormalAt( const CubicBezD& c, double t )
{
	constexpr double TAN_EPSILON = 1e-12;
	glm::dvec2		 tan = c.evalDeriv( t );
	double			 len = glm::length( tan );
	if( ! ( len >= TAN_EPSILON ) ) {
		return std::nullopt;
	}
	return perp( tan ) / len;
}

inline std::optional<std::pair<double, double>> onePointFit( const CubicBezD& seg, const OffsetRec& rec )
{
	double det = cross2d( rec.utan0, rec.utan1 );
	if( ! ( std::abs( det ) >= DET_EPSILON ) ) {
		return std::nullopt;
	}
	glm::dvec2 n0 = perp( rec.utan0 );
	glm::dvec2 n1 = perp( rec.utan1 );
	auto	   nMid = unitNormalAt( seg, 0.5 );
	if( ! nMid.has_value() ) {
		return std::nullopt;
	}
	glm::dvec2 rhs = ( 8.0 / 3.0 ) * ( *nMid - 0.5 * ( n0 + n1 ) );
	double	   a = cross2d( rhs, rec.utan1 ) / det;
	double	   b = cross2d( rec.utan0, rhs ) / det;
	return std::make_pair( a, b );
}

inline std::optional<std::pair<double, double>> twoPointFit( const CubicBezD& seg, const OffsetRec& rec )
{
	glm::dvec2		 n0 = perp( rec.utan0 );
	glm::dvec2		 n1 = perp( rec.utan1 );
	double			 matrix[2][2];
	double			 rhs[2];
	constexpr double ts[2] = { 1.0 / 3.0, 2.0 / 3.0 };
	for( size_t i = 0; i < 2; ++i ) {
		auto nOpt = unitNormalAt( seg, ts[i] );
		if( ! nOpt.has_value() ) {
			return std::nullopt;
		}
		glm::dvec2 n = *nOpt;
		double	   t = ts[i];
		double	   mt = 1.0 - t;
		double	   w0 = mt * mt * mt;
		double	   w1 = 3.0 * mt * mt * t;
		double	   w2 = 3.0 * mt * t * t;
		double	   w3 = t * t * t;
		matrix[i][0] = w1 * glm::dot( rec.utan0, n );
		matrix[i][1] = w2 * glm::dot( rec.utan1, n );
		rhs[i] = 1.0 - glm::dot( ( w0 + w1 ) * n0 + ( w2 + w3 ) * n1, n );
	}
	double det = matrix[0][0] * matrix[1][1] - matrix[0][1] * matrix[1][0];
	if( ! ( std::abs( det ) >= DET_EPSILON ) ) {
		return std::nullopt;
	}
	double a = ( rhs[0] * matrix[1][1] - matrix[0][1] * rhs[1] ) / det;
	double b = ( matrix[0][0] * rhs[1] - rhs[0] * matrix[1][0] ) / det;
	return std::make_pair( a, b );
}

std::optional<double> hullBound( const CubicBezD& seg, const OffsetRec& rec, const CubicBezD& delta, double d )
{
	constexpr double TAN_EPSILON = 1e-12;
	glm::dvec2		 directions[3];
	size_t			 nDirs = 0;
	directions[nDirs++] = rec.utan0;
	glm::dvec2 middle = seg.p2 - seg.p1;
	double	   middleLen = glm::length( middle );
	if( middleLen > TAN_EPSILON ) {
		directions[nDirs++] = middle / middleLen;
	}
	directions[nDirs++] = rec.utan1;

	for( size_t i = 0; i < nDirs; ++i ) {
		for( size_t j = 0; j < i; ++j ) {
			if( ! ( glm::dot( directions[i], directions[j] ) > 0.0 ) ) {
				return std::nullopt;
			}
		}
	}

	const glm::dvec2 vertices[4] = { delta.p0, delta.p1, delta.p2, delta.p3 };
	double			 worst = 0.0;
	for( size_t i = 0; i < nDirs; ++i ) {
		glm::dvec2 normal = perp( directions[i] );
		for( const glm::dvec2& vertex : vertices ) {
			if( ! ( glm::dot( vertex, normal ) > 0.0 ) ) {
				return std::nullopt;
			}
			worst = nanPropagatingMax( worst, glm::length2( vertex - normal ) );
		}
	}
	return std::abs( d ) * std::sqrt( worst );
}

inline double hairlineBound( const CubicBezD& delta, double d )
{
	const glm::dvec2 pts[4] = { delta.p0, delta.p1, delta.p2, delta.p3 };
	double			 largest = 0.0;
	for( const glm::dvec2& p : pts ) {
		largest = nanPropagatingMax( largest, glm::length2( p ) );
	}
	return std::abs( d ) * ( std::sqrt( largest ) + 1.0 );
}

inline std::optional<double> smallPieceBound( const CubicBezD& seg, const OffsetRec& rec, const glm::dvec2& middle, const OffsetFit& arc, double d )
{
	if( arc.clamped ) {
		return std::nullopt;
	}
	double turn0 = cross2d( rec.utan0, middle );
	double turn1 = cross2d( middle, rec.utan1 );
	double turn = cross2d( rec.utan0, rec.utan1 );
	bool   allOneWay = ( turn0 >= 0.0 && turn1 >= 0.0 && turn >= 0.0 ) || ( turn0 <= 0.0 && turn1 <= 0.0 && turn <= 0.0 );
	double cosTh = glm::dot( rec.utan0, rec.utan1 );
	if( ! allOneWay || ! ( cosTh > 0.0 ) || ! ( glm::dot( rec.utan0, middle ) >= 0.0 ) ) {
		return std::nullopt;
	}

	const glm::dvec2 points[4] = { seg.p0, seg.p1, seg.p2, seg.p3 };
	double			 diameterSquared = 0.0;
	for( size_t i = 0; i < 4; ++i ) {
		for( size_t j = 0; j < i; ++j ) {
			diameterSquared = nanPropagatingMax( diameterSquared, glm::length2( points[i] - points[j] ) );
		}
	}

	double cosHalf = std::sqrt( 0.5 * ( 1.0 + cosTh ) );
	double cosQuarterSquared = 0.5 * ( 1.0 + cosHalf );
	double sinQuarterSquared = 0.5 * ( 1.0 - cosHalf );
	double sinQuarter6 = sinQuarterSquared * sinQuarterSquared * sinQuarterSquared;
	double epsilon = ( 2.0 / 27.0 ) * sinQuarter6 / cosQuarterSquared;
	return std::sqrt( diameterSquared ) + std::abs( d ) * epsilon;
}

double overshoot( const CubicBezD& c )
{
	glm::dvec2 dir = c.p2 - c.p3;
	double	   length = glm::length( dir );
	if( ! ( length > 0.0 ) ) {
		return 0.0;
	}
	dir /= length;
	double x[4] = { glm::dot( c.p0 - c.p3, dir ), glm::dot( c.p1 - c.p3, dir ), length, 0.0 };
	auto   at = [&x]( double u ) {
		  double mu = 1.0 - u;
		  return x[0] * mu * mu * mu + 3.0 * mu * u * ( x[1] * mu + x[2] * u ) + x[3] * u * u * u;
	};
	double a = x[1] - x[0];
	double b = x[2] - x[1];
	double e = x[3] - x[2];
	double most = std::max( x[0], 0.0 );
	double roots[2];
	int	   nRoots = solveQuadraticStable( a, 2.0 * ( b - a ), a - 2.0 * b + e, roots );
	for( int i = 0; i < nRoots; ++i ) {
		double u = roots[i];
		if( u > 0.0 && u < 1.0 ) {
			most = std::max( most, at( u ) );
		}
	}
	return most;
}

enum class OsculatingKind {
	DecidedTrue,
	DecidedFalse,
	Untrusted,
	Cusp
};

struct OsculatingResult {
	OsculatingKind kind;
	double		   cuspU = 0.0;
};

struct OffsetSamples {
	double aS[8];
	double s2[8];
	double s3[8];
	double kD[8];
	double halfKbb[8];
	double bb[8];

	static OffsetSamples build( const CubicBezD& seg, const CubicBezD& delta, double d )
	{
		glm::dvec2 c1[3] = {
			3.0 * ( seg.p1 - seg.p0 ),
			3.0 * ( seg.p2 - seg.p1 ),
			3.0 * ( seg.p3 - seg.p2 )
		};
		glm::dvec2 c2[2] = {
			2.0 * ( c1[1] - c1[0] ),
			2.0 * ( c1[2] - c1[1] )
		};
		glm::dvec2 dp[4] = { delta.p0, delta.p1, delta.p2, delta.p3 };

		OffsetSamples res;
		for( size_t i = 0; i < 8; ++i ) {
			double	   t = OFFSET_SAMPLES[i];
			double	   mt = 1.0 - t;
			glm::dvec2 dT = dp[0] * ( mt * mt * mt )
				+ dp[1] * ( 3.0 * mt * mt * t )
				+ dp[2] * ( 3.0 * mt * t * t )
				+ dp[3] * ( t * t * t );
			glm::dvec2 q = c1[0] * ( mt * mt ) + c1[1] * ( 2.0 * mt * t ) + c1[2] * ( t * t );
			glm::dvec2 qq = c2[0] * mt + c2[1] * t;
			double	   speed2 = glm::length2( q );
			double	   b = glm::dot( q, dT );
			double	   s = std::sqrt( speed2 );
			double	   a = glm::dot( perp( q ), dT );
			double	   k = cross2d( qq, q );
			res.aS[i] = a * s;
			res.s2[i] = speed2;
			res.s3[i] = speed2 * s;
			res.kD[i] = k * d;
			res.halfKbb[i] = 0.5 * res.kD[i] * b * b;
			res.bb[i] = b * b;
		}
		return res;
	}

	bool equalParameterWithin( double limit ) const
	{
		double limitSquared = limit * limit;
		bool   within = true;
		for( size_t i = 0; i < 8; ++i ) {
			double radial = aS[i] - s2[i];
			within &= ( radial * radial + bb[i] * s2[i] <= limitSquared * s2[i] * s2[i] );
		}
		return within;
	}

	OsculatingResult osculating( double sideSign, double limit, double maxSlip, double cuspSign ) const
	{
		double e[8];
		double numerator[8];
		double denominator[8];
		for( size_t i = 0; i < 8; ++i ) {
			e[i] = s3[i] + sideSign * kD[i];
			denominator[i] = s2[i] * e[i];
			numerator[i] = aS[i] * e[i] - denominator[i] + sideSign * halfKbb[i];
		}
		double slipScale = maxSlip * maxSlip;
		bool   trusted = true;
		for( size_t i = 0; i < 8; ++i ) {
			if( e[i] * cuspSign <= 0.0 ) {
				return { OsculatingKind::Cusp, OFFSET_SAMPLES[i] };
			}
			if( ! ( std::abs( numerator[i] ) <= limit * std::abs( denominator[i] ) ) ) {
				return { OsculatingKind::DecidedFalse, 0.0 };
			}
			trusted &= ( bb[i] <= slipScale * s2[i] );
		}
		return { trusted ? OsculatingKind::DecidedTrue : OsculatingKind::Untrusted, 0.0 };
	}
};

class CubicOffset {
  public:
	CubicOffset( const CubicBezD& c, double d, double tolerance, const std::array<double, 2>& tips );

	OffsetRec		root( const CubicBezD& orig );
	double			curvatureTimesD( double t ) const;
	void			offsetRec( const OffsetRec& rec, std::array<bool, 2> sides, OffsetOutputs& out ) const;
	const QuadBezD& getDeriv() const { return mQ; }

  private:
	std::array<double, 2>			   endCusp( EndpointSide end );
	std::array<double, 2>			   endCuspOfStub( EndpointSide end );
	bool							   smoothsStub( EndpointSide end ) const;
	bool							   smoothedAt( const OffsetRec& rec, EndpointSide end, size_t side ) const;
	double							   distance( size_t side ) const { return SIDE_SIGNS[side] * mD; }
	std::pair<double, double>		   scaledCuspAndDeriv( size_t side, double t ) const;
	double							   findCusp( size_t side, double a, double b, double s ) const;
	void							   splitAtCusp( size_t side, const OffsetRec& rec, OffsetOutputs& out ) const;
	bool							   splitAtSample( size_t side, const OffsetRec& rec, double u, OffsetOutputs& out ) const;
	OffsetFit						   fit( size_t side, const CubicBezD& seg, const OffsetRec& rec, const std::optional<std::pair<double, double>>& linearFit, std::optional<std::pair<double, double>>& arc ) const;
	Acceptance						   acceptFit( size_t side, const OffsetRec& rec, const OffsetFit& fit, const OffsetSamples& samples, bool isTwoPoint ) const;
	bool							   atStub( size_t side, const OffsetRec& rec ) const;
	bool							   overshootsStub( size_t side, const OffsetRec& rec, const CubicBezD& approx ) const;
	bool							   triesArc( const OffsetRec& rec ) const;
	std::optional<CubicBezD>		   acceptArc( size_t side, const CubicBezD& seg, const OffsetRec& rec, const std::pair<double, double>& arcParams, bool doTriesArc, bool isSmall, std::optional<std::optional<double>>& hull ) const;
	bool							   triesOsculating( double cusp0, double cusp1 ) const;
	bool							   acceptFallback( double cusp0, double cusp1 ) const;
	bool							   accepts( double bound, const CubicBezD& seg, const CubicBezD& approx ) const;
	CubicBezD						   piece( const OffsetRec& rec ) const;
	OffsetFit						   apply( size_t side, const CubicBezD& seg, const OffsetRec& rec, double a, double b ) const;
	void							   handles( size_t side, const CubicBezD& seg, const OffsetRec& rec, double a, double b, double& l0, double& l1, bool& clamp0, bool& clamp1 ) const;
	bool							   clamps( size_t side, const CubicBezD& seg, const OffsetRec& rec, double a, double b ) const;
	std::pair<double, glm::dvec2>	   findSubdivisionPoint( const OffsetRec& rec ) const;
	std::optional<std::pair<double, glm::dvec2>> splitTowardTip( const OffsetRec& rec ) const;
	glm::dvec2						   hodographMiddle( const OffsetRec& rec ) const;

	static void emit( OffsetOutputs& out, size_t side, const CubicBezD& approx )
	{
		// Defensive guard against extreme coordinate overflow; upstream assumes finite control points.
		if( out[side] != nullptr && isFinite( approx.p1 ) && isFinite( approx.p2 ) && isFinite( approx.p3 ) ) {
			out[side]->curveTo( approx.p1, approx.p2, approx.p3 );
		}
	}

	CubicBezD			  mC;
	QuadBezD			  mQ;
	double				  mD;
	double				  mC0, mC1, mC2;
	double				  mTolerance;
	bool				  mSmoothedStub[2][2] = { { false, false }, { false, false } };
	std::array<double, 2> mTips;
};

CubicOffset::CubicOffset( const CubicBezD& c, double d, double tolerance, const std::array<double, 2>& tips )
	: mC( c )
	, mQ( derivAsCurve( c ) )
	, mD( d )
	, mTolerance( tolerance )
	, mTips( tips )
{
	double d2 = 2.0 * d;
	double p1xp0 = cross2d( mQ.p1, mQ.p0 );
	double p2xp0 = cross2d( mQ.p2, mQ.p0 );
	double p2xp1 = cross2d( mQ.p2, mQ.p1 );

	mC0 = d2 * p1xp0;
	mC1 = d2 * ( p2xp0 - 2.0 * p1xp0 );
	mC2 = d2 * ( p2xp1 - p2xp0 + p1xp0 );
}

OffsetRec CubicOffset::root( const CubicBezD& orig )
{
	OffsetRec rec;
	rec.t0 = 0.0;
	rec.t1 = 1.0;
	rec.utan0 = startTangent( orig );
	rec.utan1 = endTangent( orig );
	rec.cusp0 = endCusp( EndpointSide::Start );
	rec.cusp1 = endCusp( EndpointSide::End );
	rec.depth = 0;
	return rec;
}

double CubicOffset::curvatureTimesD( double t ) const
{
	double y = ( mC2 * t + mC1 ) * t + mC0;
	double ds2 = glm::length2( mQ.eval( t ) );
	double denom = ds2 * std::sqrt( ds2 );
	if( ! std::isfinite( denom ) || denom <= 0.0 ) {
		// Defensive fallback (unlike upstream's raw division which yields NaN/Inf):
		// preserve the limit sign at stationary points and return 0 (cusp value 1) on overflow/NaN.
		if( ! std::isfinite( y ) || std::isinf( denom ) ) {
			return 0.0;
		}
		// At a stationary point Q(t*) == 0, y(t) == mC2 * (t - t*)^2 so y / |Q|^3 -> sign(mC2) * inf.
		double signSrc = ( y != 0.0 ) ? y : mC2;
		return ( ! std::isfinite( signSrc ) || signSrc == 0.0 ) ? 0.0 : std::copysign( 1e12, signSrc );
	}
	double val = y / denom;
	if( ! std::isfinite( val ) ) {
		return std::isfinite( y ) ? std::copysign( 1e12, y ) : 0.0;
	}
	return val;
}

std::array<double, 2> CubicOffset::endCusp( EndpointSide end )
{
	glm::dvec2 tan = ( end == EndpointSide::Start ) ? mQ.p0 : mQ.p2;
	double	   y = ( end == EndpointSide::Start ) ? mC0 : ( mC0 + mC1 + mC2 );
	double	   tanDist = glm::length( tan );
	if( tanDist >= TAN_DIST_EPSILON ) {
		double rsqrt = 1.0 / tanDist;
		double kappaD = y * ( rsqrt * rsqrt * rsqrt );
		return { kappaD + 1.0, -kappaD + 1.0 };
	}
	return endCuspOfStub( end );
}

std::array<double, 2> CubicOffset::endCuspOfStub( EndpointSide end )
{
	std::array<double, 2> cusp = { 1.0, 1.0 };
	if( mC2 != 0.0 && ! std::isnan( mC2 ) ) {
		size_t side = ( mC2 > 0.0 ) ? 1 : 0;
		if( smoothsStub( end ) ) {
			mSmoothedStub[static_cast<size_t>( end )][side] = true;
		}
		else {
			cusp[side] = -1.0;
		}
	}
	return cusp;
}

bool CubicOffset::smoothsStub( EndpointSide end ) const
{
	glm::dvec2 q1 = mQ.p1;
	glm::dvec2 other = ( end == EndpointSide::Start ) ? mQ.p2 : mQ.p0;
	double	   len2 = glm::length2( q1 );
	double	   len = std::sqrt( len2 );
	double	   m = std::abs( mD * cross2d( q1, other ) );
	return len2 > 0.0
		&& m <= 4.0 * STUB_MAX_PARAM * len2 * len
		&& m * m <= 16.0 * STUB_MAX_EXTENT * mTolerance * len2 * len2 * len;
}

bool CubicOffset::smoothedAt( const OffsetRec& rec, EndpointSide end, size_t side ) const
{
	bool atCurveEnd = ( end == EndpointSide::Start ) ? ( rec.t0 == 0.0 ) : ( rec.t1 == 1.0 );
	return atCurveEnd && mSmoothedStub[static_cast<size_t>( end )][side];
}

std::pair<double, double> CubicOffset::scaledCuspAndDeriv( size_t side, double t ) const
{
	glm::dvec2 q = mQ.eval( t );
	glm::dvec2 qDeriv = mQ.evalDeriv( t );
	double	   m = glm::length2( q );
	double	   mDeriv = 2.0 * glm::dot( q, qDeriv );
	double	   sign = SIDE_SIGNS[side];
	double	   n = sign * ( ( mC2 * t + mC1 ) * t + mC0 );
	double	   nDeriv = sign * ( 2.0 * mC2 * t + mC1 );
	double	   speed = std::sqrt( m );
	return { n + m * speed, nDeriv + 1.5 * speed * mDeriv };
}

double CubicOffset::findCusp( size_t side, double a, double b, double s ) const
{
	constexpr double EPS = 1e-12;
	double			 t = 0.5 * ( a + b );
	double			 stepOld = b - a;
	for( int iter = 0; iter < 100; ++iter ) {
		auto [yRaw, dyRaw] = scaledCuspAndDeriv( side, t );
		double y = s * yRaw;
		double dy = s * dyRaw;
		if( y > 0.0 ) {
			b = t;
		}
		else if( y < 0.0 ) {
			a = t;
		}
		else {
			return t;
		}
		if( b - a <= 2.0 * EPS ) {
			break;
		}
		double step = y / dy;
		if( std::abs( step ) < EPS ) {
			return std::clamp( t - step, a, b );
		}
		double newton = t - step;
		if( newton > a && newton < b && std::abs( 2.0 * y ) <= std::abs( stepOld * dy ) ) {
			stepOld = std::abs( step );
			t = newton;
		}
		else {
			stepOld = 0.5 * ( b - a );
			t = 0.5 * ( a + b );
		}
	}
	return 0.5 * ( a + b );
}

void CubicOffset::splitAtCusp( size_t side, const OffsetRec& rec, OffsetOutputs& out ) const
{
	std::array<bool, 2> only = { false, false };
	only[side] = true;
	double a = rec.t0;
	double b = rec.t1;
	double t = findCusp( side, a, b, std::copysign( 1.0, rec.cusp1[side] ) );
	double margin = SPLIT_MARGIN * ( b - a );
	if( t <= a + margin || t >= b - margin ) {
		OffsetRec adjusted = rec;
		if( t <= a + margin ) {
			adjusted.cusp0[side] = std::copysign( CUSP_EPSILON, rec.cusp1[side] );
		}
		else {
			adjusted.cusp1[side] = std::copysign( CUSP_EPSILON, rec.cusp0[side] );
		}
		offsetRec( adjusted, only, out );
		return;
	}

	glm::dvec2 qT = mQ.eval( t );
	glm::dvec2 utan;
	if( glm::length2( qT ) >= UTAN_EPSILON ) {
		utan = normalizeOr( qT, rec.utan0 );
	}
	else if( t - a < b - t ) {
		utan = rec.utan0;
	}
	else {
		utan = rec.utan1;
	}
	auto [rec0, rec1] = rec.split( t, utan, curvatureTimesD( t ) );
	rec0.cusp1[side] = std::copysign( CUSP_EPSILON, rec.cusp0[side] );
	rec1.cusp0[side] = std::copysign( CUSP_EPSILON, rec.cusp1[side] );
	rec0.depth = std::max<size_t>( rec.depth, 1 );
	rec1.depth = rec0.depth;
	offsetRec( rec0, only, out );
	offsetRec( rec1, only, out );
}

bool CubicOffset::splitAtSample( size_t side, const OffsetRec& rec, double u, OffsetOutputs& out ) const
{
	double	   t = rec.t0 + u * ( rec.t1 - rec.t0 );
	glm::dvec2 qT = mQ.eval( t );
	if( glm::length2( qT ) < UTAN_EPSILON ) {
		return false;
	}
	std::array<bool, 2> only = { false, false };
	only[side] = true;
	auto [rec0, rec1] = rec.split( t, normalizeOr( qT, rec.utan0 ), curvatureTimesD( t ) );
	offsetRec( rec0, only, out );
	offsetRec( rec1, only, out );
	return true;
}

OffsetFit CubicOffset::fit( size_t side, const CubicBezD& seg, const OffsetRec& rec, const std::optional<std::pair<double, double>>& linearFit, std::optional<std::pair<double, double>>& arc ) const
{
	if( linearFit.has_value() && ! clamps( side, seg, rec, linearFit->first, linearFit->second ) ) {
		return apply( side, seg, rec, linearFit->first, linearFit->second );
	}
	if( ! arc.has_value() ) {
		arc = drawArcParams( rec.utan0, rec.utan1 );
	}
	return apply( side, seg, rec, arc->first, arc->second );
}

Acceptance CubicOffset::acceptFit( size_t side, const OffsetRec& rec, const OffsetFit& fitRes, const OffsetSamples& samples, bool isTwoPoint ) const
{
	double cusp0 = rec.cusp0[side];
	double cusp1 = rec.cusp1[side];
	double limit = mTolerance / ( ESTIMATE_SAFETY * std::abs( mD ) );
	double sideSign = SIDE_SIGNS[side];

	if( cusp0 * cusp1 < 0.0 ) {
		return { samples.equalParameterWithin( limit ), std::nullopt };
	}

	double cuspSign = std::copysign( 1.0, cusp0 );
	if( triesOsculating( cusp0, cusp1 ) ) {
		double			 maxSlip = ( isTwoPoint && ! fitRes.clamped ) ? OSCULATING_MAX_SLIP : std::numeric_limits<double>::infinity();
		OsculatingResult osc = samples.osculating( sideSign, limit, maxSlip, cuspSign );
		switch( osc.kind ) {
			case OsculatingKind::DecidedTrue:
				return { true, std::nullopt };
			case OsculatingKind::DecidedFalse:
				return { false, std::nullopt };
			case OsculatingKind::Cusp:
				return { false, osc.cuspU };
			case OsculatingKind::Untrusted:
				break;
		}
	}

	bool accepted = acceptFallback( cusp0, cusp1 )
		&& ( samples.osculating( sideSign, limit, OSCULATING_MAX_SLIP, cuspSign ).kind == OsculatingKind::DecidedTrue );
	return { accepted, std::nullopt };
}

bool CubicOffset::atStub( size_t side, const OffsetRec& rec ) const
{
	return smoothedAt( rec, EndpointSide::Start, side ) || smoothedAt( rec, EndpointSide::End, side );
}

bool CubicOffset::overshootsStub( size_t side, const OffsetRec& rec, const CubicBezD& approx ) const
{
	auto runsPast = [this]( const CubicBezD& c ) {
		glm::dvec2 handle = c.p2 - c.p3;
		bool	   behind = glm::dot( c.p0 - c.p3, handle ) <= 0.0 && glm::dot( c.p1 - c.p3, handle ) <= 0.0;
		bool	   isShort = ( 4.0 / 9.0 ) * ( 4.0 / 9.0 ) * glm::length2( handle ) <= mTolerance * mTolerance;
		return ! ( behind && isShort ) && overshoot( c ) > mTolerance;
	};
	CubicBezD reversed( approx.p3, approx.p2, approx.p1, approx.p0 );
	return ( smoothedAt( rec, EndpointSide::Start, side ) && runsPast( reversed ) )
		|| ( smoothedAt( rec, EndpointSide::End, side ) && runsPast( approx ) );
}

bool CubicOffset::triesArc( const OffsetRec& rec ) const
{
	return mD * mD * glm::length2( rec.utan1 - rec.utan0 ) <= mTolerance * mTolerance
		|| 2.0 * std::abs( mD ) <= mTolerance;
}

std::optional<CubicBezD> CubicOffset::acceptArc( size_t side, const CubicBezD& seg, const OffsetRec& rec, const std::pair<double, double>& arcParams, bool doTriesArc, bool isSmall, std::optional<std::optional<double>>& hull ) const
{
	double	  d = distance( side );
	OffsetFit arc = apply( side, seg, rec, arcParams.first, arcParams.second );
	auto	  within = [&]( const std::optional<double>& bound ) {
		 return bound.has_value() && accepts( *bound, seg, arc.approx );
	};

	bool accepted = false;
	if( doTriesArc ) {
		if( 2.0 * std::abs( d ) <= mTolerance && accepts( hairlineBound( arc.delta, d ), seg, arc.approx ) ) {
			accepted = true;
		}
		else {
			std::optional<double> hb;
			if( arc.clamped ) {
				hb = hullBound( seg, rec, arc.delta, d );
			}
			else {
				if( ! hull.has_value() ) {
					hull = hullBound( seg, rec, arc.delta, d );
				}
				hb = *hull;
			}
			accepted = within( hb );
		}
	}
	if( ! accepted && isSmall ) {
		accepted = within( smallPieceBound( seg, rec, hodographMiddle( rec ), arc, d ) );
	}
	if( accepted ) {
		return arc.approx;
	}
	return std::nullopt;
}

bool CubicOffset::triesOsculating( double cusp0, double cusp1 ) const
{
	double abs0 = std::abs( cusp0 );
	double abs1 = std::abs( cusp1 );
	double cuspMin = std::min( abs0, abs1 );
	double cuspMax = std::max( abs0, abs1 );
	return cusp0 * cusp1 > 0.0 && ( cuspMax <= OSCULATING_MAX_CUSP_RATIO * cuspMin || cuspMin == CUSP_EPSILON );
}

bool CubicOffset::acceptFallback( double cusp0, double cusp1 ) const
{
	double cuspMin = std::min( cusp0, cusp1 );
	double cuspMax = std::max( cusp0, cusp1 );
	if( cuspMin > 0.0 && cuspMin != CUSP_EPSILON && cuspMax > FALLBACK_MAX_CUSP_RATIO * cuspMin ) {
		return false;
	}
	return cusp0 * cusp1 > 0.0;
}

bool CubicOffset::accepts( double bound, const CubicBezD& seg, const CubicBezD& approx ) const
{
	if( ! std::isfinite( bound ) ) {
		return false;
	}
	const glm::dvec2 pts[8] = { seg.p0, seg.p1, seg.p2, seg.p3, approx.p0, approx.p1, approx.p2, approx.p3 };
	double			 largest = 0.0;
	for( const glm::dvec2& p : pts ) {
		if( ! isFinite( p ) ) {
			return false;
		}
		largest = std::max( largest, std::max( std::abs( p.x ), std::abs( p.y ) ) );
	}
	return bound + ROUND_ULPS * std::numeric_limits<double>::epsilon() * largest <= mTolerance;
}

CubicBezD CubicOffset::piece( const OffsetRec& rec ) const
{
	if( rec.depth == 0 ) {
		return mC;
	}
	glm::dvec2 sp0 = mC.eval( rec.t0 );
	glm::dvec2 sp3 = mC.eval( rec.t1 );
	double	   scale = ( rec.t1 - rec.t0 ) * ( 1.0 / 3.0 );
	glm::dvec2 sp1 = sp0 + scale * mQ.eval( rec.t0 );
	glm::dvec2 sp2 = sp3 - scale * mQ.eval( rec.t1 );
	return CubicBezD( sp0, sp1, sp2, sp3 );
}

void CubicOffset::handles( size_t side, const CubicBezD& seg, const OffsetRec& rec, double a, double b, double& l0, double& l1, bool& clamp0, bool& clamp1 ) const
{
	double d = distance( side );
	double sourceL0 = glm::dot( seg.p1 - seg.p0, rec.utan0 );
	double sourceL1 = glm::dot( seg.p3 - seg.p2, rec.utan1 );
	l0 = sourceL0 + a * d;
	l1 = sourceL1 - b * d;
	bool flip0 = smoothedAt( rec, EndpointSide::Start, side );
	bool flip1 = smoothedAt( rec, EndpointSide::End, side );
	clamp0 = l0 * rec.cusp0[side] * ( flip0 ? -1.0 : 1.0 ) <= 0.0;
	clamp1 = l1 * rec.cusp1[side] * ( flip1 ? -1.0 : 1.0 ) <= 0.0;
}

bool CubicOffset::clamps( size_t side, const CubicBezD& seg, const OffsetRec& rec, double a, double b ) const
{
	double l0, l1;
	bool   clamp0, clamp1;
	handles( side, seg, rec, a, b, l0, l1, clamp0, clamp1 );
	return clamp0 || clamp1;
}

OffsetFit CubicOffset::apply( size_t side, const CubicBezD& seg, const OffsetRec& rec, double a, double b ) const
{
	double	   d = distance( side );
	glm::dvec2 n0 = perp( rec.utan0 );
	glm::dvec2 n1 = perp( rec.utan1 );
	glm::dvec2 p0 = seg.p0 + d * n0;
	glm::dvec2 p3 = seg.p3 + d * n1;
	double	   l0, l1;
	bool	   clamp0, clamp1;
	handles( side, seg, rec, a, b, l0, l1, clamp0, clamp1 );

	glm::dvec2 p1 = p0 + l0 * rec.utan0;
	glm::dvec2 delta1 = n0 + a * rec.utan0;
	if( clamp0 ) {
		p1 = p0;
		delta1 = ( p1 - seg.p1 ) / d;
	}
	glm::dvec2 p2 = p3 - l1 * rec.utan1;
	glm::dvec2 delta2 = n1 + b * rec.utan1;
	if( clamp1 ) {
		p2 = p3;
		delta2 = ( p2 - seg.p2 ) / d;
	}
	return OffsetFit{
		CubicBezD( p0, p1, p2, p3 ),
		CubicBezD( n0, delta1, delta2, n1 ),
		clamp0 || clamp1
	};
}

std::optional<std::pair<double, glm::dvec2>> CubicOffset::splitTowardTip( const OffsetRec& rec ) const
{
	bool   hasNearest = false;
	double bestNear = 0.0;
	double bestFar = 0.0;
	double bestTip = 0.0;
	double bestAway = 0.0;
	for( double tip : mTips ) {
		double nearDist, farDist, away;
		if( tip <= rec.t0 ) {
			nearDist = rec.t0 - tip;
			farDist = rec.t1 - tip;
			away = 1.0;
		}
		else if( tip >= rec.t1 ) {
			nearDist = tip - rec.t1;
			farDist = tip - rec.t0;
			away = -1.0;
		}
		else {
			continue;
		}
		if( ! hasNearest || nearDist < bestNear ) {
			hasNearest = true;
			bestNear = nearDist;
			bestFar = farDist;
			bestTip = tip;
			bestAway = away;
		}
	}
	if( ! hasNearest || ! ( bestNear > 0.0 && bestFar > TIP_SPLIT_RATIO * bestNear ) ) {
		return std::nullopt;
	}
	double	   t = bestTip + bestAway * std::sqrt( bestNear * bestFar );
	glm::dvec2 qT = mQ.eval( t );
	if( glm::length2( qT ) > 0.0 ) {
		return std::make_pair( t, normalizeOr( qT, rec.utan0 ) );
	}
	return std::nullopt;
}

std::pair<double, glm::dvec2> CubicOffset::findSubdivisionPoint( const OffsetRec& rec ) const
{
	if( ! std::isnan( mTips[0] ) ) {
		auto pt = splitTowardTip( rec );
		if( pt.has_value() ) {
			return *pt;
		}
	}
	double	   t = 0.5 * ( rec.t0 + rec.t1 );
	glm::dvec2 qT = mQ.eval( t );
	glm::dvec2 utan = ( glm::length2( qT ) > 0.0 ) ? normalizeOr( qT, rec.utan0 ) : rec.utan0;
	return { t, utan };
}

glm::dvec2 CubicOffset::hodographMiddle( const OffsetRec& rec ) const
{
	return mQ.eval( rec.t0 ) + ( 0.5 * ( rec.t1 - rec.t0 ) ) * mQ.evalDeriv( rec.t0 );
}

void CubicOffset::offsetRec( const OffsetRec& rec, std::array<bool, 2> sides, OffsetOutputs& out ) const
{
	CubicBezD seg = piece( rec );

	bool								   doTriesArc = triesArc( rec );
	bool								   isSmall = glm::length2( seg.p3 - seg.p0 ) <= mTolerance * mTolerance;
	std::optional<std::pair<double, double>> arc;
	if( doTriesArc || isSmall ) {
		auto								 params = drawArcParams( rec.utan0, rec.utan1 );
		arc = params;
		std::optional<std::optional<double>> hull;
		for( size_t side = 0; side < 2; ++side ) {
			if( sides[side] ) {
				auto approx = acceptArc( side, seg, rec, params, doTriesArc, isSmall, hull );
				if( approx.has_value() ) {
					emit( out, side, *approx );
					sides[side] = false;
				}
			}
		}
		if( ! sides[0] && ! sides[1] ) {
			return;
		}
	}

	bool hasInflection = ( ( rec.cusp0[0] - 1.0 ) * ( rec.cusp1[0] - 1.0 ) < 0.0 )
		|| ( ( rec.cusp0[1] - 1.0 ) * ( rec.cusp1[1] - 1.0 ) < 0.0 );
	auto linearFit = hasInflection ? twoPointFit( seg, rec ) : onePointFit( seg, rec );
	bool isTwoPoint = hasInflection && linearFit.has_value();
	bool atLimit = rec.depth >= MAX_DEPTH;

	size_t		  first = sides[0] ? 0 : 1;
	OffsetFit	  fitRes = fit( first, seg, rec, linearFit, arc );
	OffsetSamples samples = OffsetSamples::build( seg, fitRes.delta, mD );
	Acceptance	  acc = acceptFit( first, rec, fitRes, samples, isTwoPoint );
	if( acc.accepted && atStub( first, rec ) ) {
		acc.accepted = ! overshootsStub( first, rec, fitRes.approx );
	}
	if( ! acc.accepted && rec.cusp0[first] * rec.cusp1[first] < 0.0 ) {
		sides[first] = false;
		splitAtCusp( first, rec, out );
	}
	else if( acc.accepted || atLimit ) {
		emit( out, first, fitRes.approx );
		sides[first] = false;
	}
	else if( acc.split.has_value() ) {
		if( splitAtSample( first, rec, *acc.split, out ) ) {
			sides[first] = false;
		}
	}

	if( first == 0 && sides[1] ) {
		CubicBezD prevDelta = fitRes.delta;
		OffsetFit fit1 = fit( 1, seg, rec, linearFit, arc );
		if( fit1.delta != prevDelta ) {
			samples = OffsetSamples::build( seg, fit1.delta, mD );
		}
		Acceptance acc1 = acceptFit( 1, rec, fit1, samples, isTwoPoint );
		if( acc1.accepted && atStub( 1, rec ) ) {
			acc1.accepted = ! overshootsStub( 1, rec, fit1.approx );
		}
		if( ! acc1.accepted && rec.cusp0[1] * rec.cusp1[1] < 0.0 ) {
			sides[1] = false;
			splitAtCusp( 1, rec, out );
		}
		else if( acc1.accepted || atLimit ) {
			emit( out, 1, fit1.approx );
			sides[1] = false;
		}
		else if( acc1.split.has_value() ) {
			if( splitAtSample( 1, rec, *acc1.split, out ) ) {
				sides[1] = false;
			}
		}
	}

	if( ! sides[0] && ! sides[1] ) {
		return;
	}

	auto [t, utan] = findSubdivisionPoint( rec );
	auto [rec0, rec1] = rec.split( t, utan, curvatureTimesD( t ) );
	offsetRec( rec0, sides, out );
	offsetRec( rec1, sides, out );
}

void offsetSidesAtSlowPoint( const CubicBezD& c, double d, double tolerance, OffsetOutputs& out )
{
	auto [regularized, tips] = regularizeAndSplitTips( c, tolerance );
	CubicOffset			co( regularized, d, tolerance, tips.tips );
	OffsetRec			rootRec = co.root( c );
	std::array<bool, 2> sides = { out[0] != nullptr, out[1] != nullptr };
	if( tips.emptySplits() ) {
		co.offsetRec( rootRec, sides, out );
		return;
	}
	OffsetRec rest = rootRec;
	for( size_t i = 0; i < tips.splitCount; ++i ) {
		double	   t = tips.splits[i];
		glm::dvec2 qT = co.getDeriv().eval( t );
		if( ! ( glm::length2( qT ) > 0.0 ) ) {
			continue;
		}
		auto [pieceRec, afterRec] = rest.split( t, normalizeOr( qT, rest.utan0 ), co.curvatureTimesD( t ) );
		pieceRec.depth = 1;
		co.offsetRec( pieceRec, sides, out );
		rest = afterRec;
	}
	rest.depth = 1;
	co.offsetRec( rest, sides, out );
}

inline void offsetSides( const CubicBezD& c, double d, double tolerance, OffsetOutputs out )
{
	if( mayHaveSlowPoint( c, TURN_MAX_WIDTH, tolerance * DIM_TUNE ) ) {
		offsetSidesAtSlowPoint( c, d, tolerance, out );
	}
	else {
		CubicOffset			co( c, d, tolerance, NO_TIPS );
		OffsetRec			rootRec = co.root( c );
		std::array<bool, 2> sides = { out[0] != nullptr, out[1] != nullptr };
		co.offsetRec( rootRec, sides, out );
	}
}

void offsetCubic( const CubicBezD& c, double d, double tolerance, BezPathD& result )
{
	result.clear();

	if( ! isFinite( c.p0 ) || ! isFinite( c.p1 ) || ! isFinite( c.p2 ) || ! isFinite( c.p3 ) || ! std::isfinite( d ) ) {
		return;
	}

	if( d == 0.0 ) {
		result.moveTo( c.p0 );
		result.curveTo( c.p1, c.p2, c.p3 );
		return;
	}

	if( isPoint( c ) ) {
		return;
	}

	glm::dvec2 utan0 = startTangent( c );
	glm::dvec2 startPt = c.p0 + d * perp( utan0 );
	if( ! isFinite( startPt ) ) {
		return;
	}
	result.moveTo( startPt );

	double safeTolerance = ( std::isfinite( tolerance ) && tolerance > 0.0 ) ? tolerance : 0.25;
	offsetSides( c, d, safeTolerance, { &result, nullptr } );
}

void offsetCubicPair( const CubicBezD& c, double d, double tolerance, BezPathD& positive, BezPathD& negative )
{
	if( ! isFinite( c.p0 ) || ! isFinite( c.p1 ) || ! isFinite( c.p2 ) || ! isFinite( c.p3 ) || ! std::isfinite( d ) ) {
		return;
	}

	if( d == 0.0 ) {
		positive.curveTo( c.p1, c.p2, c.p3 );
		negative.curveTo( c.p1, c.p2, c.p3 );
		return;
	}

	if( isPoint( c ) ) {
		return;
	}

	double safeTolerance = ( std::isfinite( tolerance ) && tolerance > 0.0 ) ? tolerance : 0.25;
	offsetSides( c, d, safeTolerance, { &positive, &negative } );
}

void roundCap( BezPathD& out, double tolerance, const glm::dvec2& center, const glm::dvec2& norm );
void roundJoin( BezPathD& out, double tolerance, const glm::dvec2& center, const glm::dvec2& norm, double angle );
void roundJoinRev( BezPathD& out, double tolerance, const glm::dvec2& center, const glm::dvec2& norm, double angle );

void roundJoin( BezPathD& out, double tolerance, const glm::dvec2& center, const glm::dvec2& norm, double angle )
{
	double radius = glm::length( norm );
	if( ! std::isfinite( radius ) || radius < 1e-12 || ! isFinite( center ) || ! std::isfinite( angle ) )
		return;

	auto transform = [&]( const glm::dvec2& p ) { return glm::dvec2( norm.x * p.x - norm.y * p.y + center.x, norm.y * p.x + norm.x * p.y + center.y ); };

	// Compute max angle per segment based on tolerance.
	// Path2d::arc uses π/2 (90°) per segment always, so tolerance=1.0 matches that.
	// Lower tolerance → smaller segments, higher tolerance → larger (up to π/2).
	// Formula: maxAngle = (π/2) * tolerance, clamped to [π/16, π/2]
	double maxAngle = std::isfinite( tolerance ) ? ( PI / 2.0 ) * tolerance : ( PI / 2.0 );
	maxAngle = std::clamp( maxAngle, PI / 16.0, PI / 2.0 );

	int numSegments = static_cast<int>( std::ceil( std::abs( angle ) / maxAngle ) );
	numSegments = std::max( 1, numSegments );
	double segAngle = angle / numSegments;

	double currentAngle = PI - angle;
	for( int i = 0; i < numSegments; ++i ) {
		double endAngle = currentAngle + segAngle;
		double alpha = ( 4.0 / 3.0 ) * std::tan( segAngle / 4.0 );

		double cos0 = std::cos( currentAngle );
		double sin0 = std::sin( currentAngle );
		double cos1 = std::cos( endAngle );
		double sin1 = std::sin( endAngle );

		glm::dvec2 p0( cos0, sin0 );
		glm::dvec2 p3( cos1, sin1 );
		glm::dvec2 p1 = p0 + alpha * glm::dvec2( -sin0, cos0 );
		glm::dvec2 p2 = p3 - alpha * glm::dvec2( -sin1, cos1 );

		out.curveTo( transform( p1 ), transform( p2 ), transform( p3 ) );
		currentAngle = endAngle;
	}
}

void roundJoinRev( BezPathD& out, double tolerance, const glm::dvec2& center, const glm::dvec2& norm, double angle )
{
	double radius = glm::length( norm );
	if( ! std::isfinite( radius ) || radius < 1e-12 || ! isFinite( center ) || ! std::isfinite( angle ) )
		return;

	auto transform = [&]( const glm::dvec2& p ) { return glm::dvec2( norm.x * p.x + norm.y * p.y + center.x, norm.y * p.x - norm.x * p.y + center.y ); };

	// Compute max angle per segment based on tolerance.
	// Path2d::arc uses π/2 (90°) per segment always, so tolerance=1.0 matches that.
	// Lower tolerance → smaller segments, higher tolerance → larger (up to π/2).
	// Formula: maxAngle = (π/2) * tolerance, clamped to [π/16, π/2]
	double maxAngle = std::isfinite( tolerance ) ? ( PI / 2.0 ) * tolerance : ( PI / 2.0 );
	maxAngle = std::clamp( maxAngle, PI / 16.0, PI / 2.0 );

	int numSegments = static_cast<int>( std::ceil( std::abs( angle ) / maxAngle ) );
	numSegments = std::max( 1, numSegments );
	double segAngle = angle / numSegments;

	double currentAngle = PI - angle;
	for( int i = 0; i < numSegments; ++i ) {
		double endAngle = currentAngle + segAngle;
		double alpha = ( 4.0 / 3.0 ) * std::tan( segAngle / 4.0 );

		double cos0 = std::cos( currentAngle );
		double sin0 = std::sin( currentAngle );
		double cos1 = std::cos( endAngle );
		double sin1 = std::sin( endAngle );

		glm::dvec2 p0( cos0, sin0 );
		glm::dvec2 p3( cos1, sin1 );
		glm::dvec2 p1 = p0 + alpha * glm::dvec2( -sin0, cos0 );
		glm::dvec2 p2 = p3 - alpha * glm::dvec2( -sin1, cos1 );

		out.curveTo( transform( p1 ), transform( p2 ), transform( p3 ) );
		currentAngle = endAngle;
	}
}

void roundCap( BezPathD& out, double tolerance, const glm::dvec2& center, const glm::dvec2& norm )
{
	roundJoin( out, tolerance, center, norm, PI );
}

void squareCap( BezPathD& out, bool close, const glm::dvec2& center, const glm::dvec2& norm )
{
	auto transform = [&]( const glm::dvec2& p ) { return glm::dvec2( norm.x * p.x - norm.y * p.y + center.x, norm.y * p.x + norm.x * p.y + center.y ); };

	out.lineTo( transform( glm::dvec2( 1.0, 1.0 ) ) );
	out.lineTo( transform( glm::dvec2( -1.0, 1.0 ) ) );
	if( close ) {
		out.closePath();
	}
	else {
		out.lineTo( transform( glm::dvec2( -1.0, 0.0 ) ) );
	}
}

void extendReversed( BezPathD& out, const BezPathD& elements )
{
	const auto& els = elements.elements();
	for( size_t i = els.size(); i > 1; --i ) {
		glm::dvec2 end;
		switch( els[i - 2].type ) {
			case Path2d::MOVETO:
			case Path2d::LINETO:
				end = els[i - 2].p1;
				break;
			case Path2d::QUADTO:
				end = els[i - 2].p2;
				break;
			case Path2d::CUBICTO:
				end = els[i - 2].p3;
				break;
			default:
				continue;
		}

		switch( els[i - 1].type ) {
			case Path2d::LINETO:
				out.lineTo( end );
				break;
			case Path2d::QUADTO:
				out.quadTo( els[i - 1].p1, end );
				break;
			case Path2d::CUBICTO:
				out.curveTo( els[i - 1].p2, els[i - 1].p1, end );
				break;
			default:
				break;
		}
	}
}

struct StrokePathEl {
	bool	   isDegenerate = false;
	PathEl	   el;
	glm::dvec2 tangent = glm::dvec2( 0.0 );

	static StrokePathEl path( const PathEl& pathEl ) { return { false, pathEl, glm::dvec2( 0.0 ) }; }
	static StrokePathEl degenerate( const glm::dvec2& point, const glm::dvec2& tan )
	{
		return { true, PathEl::lineTo( point ), tan };
	}
};

class StrokeContext {
  public:
	StrokeContext() = default;

	void			reset();
	const BezPathD& output() const { return mOutput; }
	void			processElement( const PathEl& el, const StrokeStyle& style, double tolerance );
	void			processStrokeElement( const StrokePathEl& sel, const StrokeStyle& style, double tolerance );
	void			finish( const StrokeStyle& style, double tolerance );
	void			finishClosed( const StrokeStyle& style, double tolerance );

	double mJoinThresh = 0.0;

  private:
	void markDegenerate( const glm::dvec2& tangent );
	void doJoin( const StrokeStyle& style, const glm::dvec2& tan0, double tolerance );
	void doLine( const StrokeStyle& style, const glm::dvec2& tangent, const glm::dvec2& p1 );
	void doCubic( const StrokeStyle& style, const CubicBezD& c, double tolerance );
	void doLinear( const StrokeStyle& style, const CubicBezD& c, double p[4], const glm::dvec2& refPt, const glm::dvec2& refVec, double tolerance );

	BezPathD mOutput;
	BezPathD mForwardPath;
	BezPathD mBackwardPath;

	glm::dvec2 mStartPt = glm::dvec2( 0.0 );
	glm::dvec2 mStartNorm = glm::dvec2( 0.0 );
	glm::dvec2 mStartTan = glm::dvec2( 0.0 );
	glm::dvec2 mLastPt = glm::dvec2( 0.0 );
	glm::dvec2 mLastTan = glm::dvec2( 0.0 );
	bool	   mDegenerateSubpath = false;
	glm::dvec2 mDegenerateTangent = glm::dvec2( 1.0, 0.0 );
};

void StrokeContext::reset()
{
	mOutput.clear();
	mForwardPath.clear();
	mBackwardPath.clear();
	mStartPt = glm::dvec2( 0.0 );
	mStartNorm = glm::dvec2( 0.0 );
	mStartTan = glm::dvec2( 0.0 );
	mLastPt = glm::dvec2( 0.0 );
	mLastTan = glm::dvec2( 0.0 );
	mDegenerateSubpath = false;
	mDegenerateTangent = glm::dvec2( 1.0, 0.0 );
	mJoinThresh = 0.0;
}

void StrokeContext::markDegenerate( const glm::dvec2& tangent )
{
	if( mForwardPath.empty() ) {
		mDegenerateSubpath = true;
		mDegenerateTangent = ( isFinite( tangent ) && glm::length2( tangent ) > 0.0 ) ? tangent : glm::dvec2( 1.0, 0.0 );
	}
}

void StrokeContext::finish( const StrokeStyle& style, double tolerance )
{
	if( mForwardPath.empty() ) {
		bool wasDegenerate = mDegenerateSubpath;
		mDegenerateSubpath = false;
		if( ! wasDegenerate || ( style.getStartCap() == Cap::Butt && style.getEndCap() == Cap::Butt ) ) {
			return;
		}
		mStartPt = mLastPt;
		doJoin( style, mDegenerateTangent, tolerance );
		if( mForwardPath.empty() ) {
			return;
		}
	}

	for( const auto& el : mForwardPath ) {
		switch( el.type ) {
			case Path2d::MOVETO:
				mOutput.moveTo( el.p1 );
				break;
			case Path2d::LINETO:
				mOutput.lineTo( el.p1 );
				break;
			case Path2d::QUADTO:
				mOutput.quadTo( el.p1, el.p2 );
				break;
			case Path2d::CUBICTO:
				mOutput.curveTo( el.p1, el.p2, el.p3 );
				break;
			case Path2d::CLOSE:
				mOutput.closePath();
				break;
		}
	}

	const auto& backEls = mBackwardPath.elements();
	if( backEls.empty() )
		return;

	glm::dvec2	returnP;
	const auto& lastEl = backEls.back();
	switch( lastEl.type ) {
		case Path2d::MOVETO:
		case Path2d::LINETO:
			returnP = lastEl.p1;
			break;
		case Path2d::QUADTO:
			returnP = lastEl.p2;
			break;
		case Path2d::CUBICTO:
			returnP = lastEl.p3;
			break;
		default:
			return;
	}

	glm::dvec2 d = mLastPt - returnP;

	switch( style.getEndCap() ) {
		case Cap::Butt:
			mOutput.lineTo( returnP );
			break;
		case Cap::Round:
			roundCap( mOutput, tolerance, mLastPt, d );
			break;
		case Cap::Square:
			squareCap( mOutput, false, mLastPt, d );
			break;
	}

	extendReversed( mOutput, mBackwardPath );

	switch( style.getStartCap() ) {
		case Cap::Butt:
			mOutput.closePath();
			break;
		case Cap::Round:
			roundCap( mOutput, tolerance, mStartPt, mStartNorm );
			mOutput.closePath();
			break;
		case Cap::Square:
			squareCap( mOutput, true, mStartPt, mStartNorm );
			break;
	}

	mForwardPath.clear();
	mBackwardPath.clear();
}

void StrokeContext::finishClosed( const StrokeStyle& style, double tolerance )
{
	if( mForwardPath.empty() ) {
		finish( style, tolerance );
		return;
	}

	doJoin( style, mStartTan, tolerance );

	for( const auto& el : mForwardPath ) {
		switch( el.type ) {
			case Path2d::MOVETO:
				mOutput.moveTo( el.p1 );
				break;
			case Path2d::LINETO:
				mOutput.lineTo( el.p1 );
				break;
			case Path2d::QUADTO:
				mOutput.quadTo( el.p1, el.p2 );
				break;
			case Path2d::CUBICTO:
				mOutput.curveTo( el.p1, el.p2, el.p3 );
				break;
			case Path2d::CLOSE:
				mOutput.closePath();
				break;
		}
	}
	mOutput.closePath();

	const auto& backEls = mBackwardPath.elements();
	if( backEls.empty() ) {
		mForwardPath.clear();
		mBackwardPath.clear();
		return;
	}

	glm::dvec2	lastPt;
	const auto& lastEl = backEls.back();
	switch( lastEl.type ) {
		case Path2d::MOVETO:
		case Path2d::LINETO:
			lastPt = lastEl.p1;
			break;
		case Path2d::QUADTO:
			lastPt = lastEl.p2;
			break;
		case Path2d::CUBICTO:
			lastPt = lastEl.p3;
			break;
		default:
			lastPt = glm::dvec2( 0.0 );
	}

	mOutput.moveTo( lastPt );
	extendReversed( mOutput, mBackwardPath );
	mOutput.closePath();

	mForwardPath.clear();
	mBackwardPath.clear();
}

void StrokeContext::doJoin( const StrokeStyle& style, const glm::dvec2& tan0, double tolerance )
{
	double tanLen = glm::length( tan0 );
	if( ! std::isfinite( tanLen ) || tanLen <= 0.0 ) {
		return;
	}

	double	   scale = 0.5 * style.getWidth() / tanLen;
	glm::dvec2 norm = scale * glm::dvec2( -tan0.y, tan0.x );
	glm::dvec2 p0 = mLastPt;

	if( mForwardPath.empty() ) {
		mDegenerateSubpath = false;
		mForwardPath.moveTo( p0 - norm );
		mBackwardPath.moveTo( p0 + norm );
		mStartTan = tan0;
		mStartNorm = norm;
	}
	else {
		glm::dvec2 ab = mLastTan;
		glm::dvec2 cd = tan0;
		double	   crossVal = cross2d( ab, cd );
		double	   dotVal = glm::dot( ab, cd );
		double	   hypot = std::sqrt( crossVal * crossVal + dotVal * dotVal );

		if( dotVal <= 0.0 || std::abs( crossVal ) >= hypot * mJoinThresh ) {
			switch( style.getJoin() ) {
				case Join::Bevel:
					mForwardPath.lineTo( p0 - norm );
					mBackwardPath.lineTo( p0 + norm );
					break;

				case Join::Miter:
					{
						double miterLimit = style.getMiterLimit();
						double abLen = glm::length( ab );
						if( std::isfinite( miterLimit ) && miterLimit > 0.0 && std::isfinite( abLen ) && abLen > 0.0 && 2.0 * hypot < ( hypot + dotVal ) * miterLimit * miterLimit ) {
							double	   lastScale = 0.5 * style.getWidth() / abLen;
							glm::dvec2 lastNorm = lastScale * glm::dvec2( -ab.y, ab.x );

							if( crossVal > 0.0 ) {
								glm::dvec2 fpLast = p0 - lastNorm;
								glm::dvec2 fpThis = p0 - norm;
								double	   h = cross2d( ab, fpThis - fpLast ) / crossVal;
								glm::dvec2 miterPt = fpThis - cd * h;
								mForwardPath.lineTo( miterPt );
								mBackwardPath.lineTo( p0 );
							}
							else if( crossVal < 0.0 ) {
								glm::dvec2 fpLast = p0 + lastNorm;
								glm::dvec2 fpThis = p0 + norm;
								double	   h = cross2d( ab, fpThis - fpLast ) / crossVal;
								glm::dvec2 miterPt = fpThis - cd * h;
								mBackwardPath.lineTo( miterPt );
								mForwardPath.lineTo( p0 );
							}
						}
						mForwardPath.lineTo( p0 - norm );
						mBackwardPath.lineTo( p0 + norm );
						break;
					}

				case Join::Round:
					{
						double angle = std::atan2( crossVal, dotVal );
						if( angle > 0.0 ) {
							mBackwardPath.lineTo( p0 + norm );
							roundJoin( mForwardPath, tolerance, p0, norm, angle );
						}
						else {
							mForwardPath.lineTo( p0 - norm );
							roundJoinRev( mBackwardPath, tolerance, p0, -norm, -angle );
						}
						break;
					}
			}
		}
	}
}

void StrokeContext::doLine( const StrokeStyle& style, const glm::dvec2& tangent, const glm::dvec2& p1 )
{
	double tanLen = glm::length( tangent );
	if( ! std::isfinite( tanLen ) || tanLen <= 0.0 ) {
		mLastPt = p1;
		return;
	}
	double	   scale = 0.5 * style.getWidth() / tanLen;
	glm::dvec2 norm = scale * glm::dvec2( -tangent.y, tangent.x );
	mForwardPath.lineTo( p1 - norm );
	mBackwardPath.lineTo( p1 + norm );
	mLastPt = p1;
}

void StrokeContext::doCubic( const StrokeStyle& style, const CubicBezD& c, double tolerance )
{
	glm::dvec2 chord = c.p3 - c.p0;
	glm::dvec2 chordRef = chord;
	double	   chordRefHypot2 = glm::length2( chordRef );

	glm::dvec2 d01 = c.p1 - c.p0;
	if( glm::length2( d01 ) > chordRefHypot2 ) {
		chordRef = d01;
		chordRefHypot2 = glm::length2( chordRef );
	}

	glm::dvec2 d23 = c.p3 - c.p2;
	if( glm::length2( d23 ) > chordRefHypot2 ) {
		chordRef = d23;
		chordRefHypot2 = glm::length2( chordRef );
	}

	double p0 = glm::dot( glm::dvec2( c.p0 ), chordRef );
	double p1 = glm::dot( glm::dvec2( c.p1 ), chordRef );
	double p2 = glm::dot( glm::dvec2( c.p2 ), chordRef );
	double p3 = glm::dot( glm::dvec2( c.p3 ), chordRef );

	constexpr double ENDPOINT_D = 0.01;
	if( p3 <= p0 || p1 > p2 || p1 < p0 + ENDPOINT_D * ( p3 - p0 ) || p2 > p3 - ENDPOINT_D * ( p3 - p0 ) ) {
		double x01 = cross2d( d01, chordRef );
		double x23 = cross2d( d23, chordRef );
		double x03 = cross2d( chord, chordRef );
		double thresh = tolerance * tolerance * chordRefHypot2;

		if( x01 * x01 < thresh && x23 * x23 < thresh && x03 * x03 < thresh ) {
			glm::dvec2 midpoint = 0.5 * ( c.p0 + c.p3 );
			glm::dvec2 refVec = chordRef / chordRefHypot2;
			glm::dvec2 refPt = midpoint - 0.5 * ( p0 + p3 ) * refVec;
			double	   pArr[4] = { p0, p1, p2, p3 };
			doLinear( style, c, pArr, refPt, refVec, tolerance );
			return;
		}
	}

	offsetCubicPair( c, 0.5 * style.getWidth(), tolerance, mBackwardPath, mForwardPath );

	mLastPt = c.p3;
}

void StrokeContext::doLinear( const StrokeStyle& style, const CubicBezD& c, double p[4], const glm::dvec2& refPt, const glm::dvec2& refVec, double tolerance )
{
	StrokeStyle roundStyle = style;
	roundStyle.setJoin( Join::Round );

	glm::dvec2 tan0 = startTangent( c );
	glm::dvec2 tan1 = endTangent( c );
	mLastTan = tan0;

	double c0 = p[1] - p[0];
	double c1 = 2.0 * p[2] - 4.0 * p[1] + 2.0 * p[0];
	double c2 = p[3] - 3.0 * p[2] + 3.0 * p[1] - p[0];

	double roots[2];
	int	   nRoots = solveQuadraticStable( c0, c1, c2, roots );

	constexpr double EPSILON = 1e-6;
	for( int i = 0; i < nRoots; ++i ) {
		double t = roots[i];
		if( t > EPSILON && t < 1.0 - EPSILON ) {
			double	   mt = 1.0 - t;
			double	   z = mt * ( mt * mt * p[0] + 3.0 * t * ( mt * p[1] + t * p[2] ) ) + t * t * t * p[3];
			glm::dvec2 pt = refPt + z * refVec;
			glm::dvec2 tan = pt - mLastPt;
			if( glm::length2( tan ) > 0.0 ) {
				doJoin( roundStyle, tan, tolerance );
				doLine( roundStyle, tan, pt );
				mLastTan = tan;
			}
		}
	}

	glm::dvec2 tan = c.p3 - mLastPt;
	if( glm::length2( tan ) > 0.0 ) {
		doJoin( roundStyle, tan, tolerance );
		doLine( roundStyle, tan, c.p3 );
		mLastTan = tan;
	}
	else {
		mLastPt = c.p3;
	}
	doJoin( roundStyle, tan1, tolerance );
}

void StrokeContext::processStrokeElement( const StrokePathEl& sel, const StrokeStyle& style, double tolerance )
{
	if( sel.isDegenerate ) {
		mLastPt = sel.el.p1;
		markDegenerate( sel.tangent );
	}
	else {
		processElement( sel.el, style, tolerance );
	}
}

void StrokeContext::processElement( const PathEl& el, const StrokeStyle& style, double tolerance )
{
	glm::dvec2 p0 = mLastPt;

	switch( el.type ) {
		case Path2d::MOVETO:
			finish( style, tolerance );
			mStartPt = el.p1;
			mLastPt = el.p1;
			break;

		case Path2d::LINETO:
			if( el.p1 != p0 ) {
				glm::dvec2 tangent = el.p1 - p0;
				doJoin( style, tangent, tolerance );
				mLastTan = tangent;
				doLine( style, tangent, el.p1 );
			}
			else {
				markDegenerate( glm::dvec2( 0.0 ) );
			}
			break;

		case Path2d::QUADTO:
			if( el.p1 != p0 || el.p2 != p0 ) {
				glm::dvec2 q[3] = { p0, el.p1, el.p2 };
				glm::dvec2 cubic[4];
				raiseQuadraticToCubic( q, cubic );
				CubicBezD c( cubic[0], cubic[1], cubic[2], cubic[3] );

				glm::dvec2 tan0 = startTangent( c );
				glm::dvec2 tan1 = endTangent( c );
				doJoin( style, tan0, tolerance );
				doCubic( style, c, tolerance );
				mLastTan = tan1;
			}
			else {
				markDegenerate( glm::dvec2( 0.0 ) );
			}
			break;

		case Path2d::CUBICTO:
			if( el.p1 != p0 || el.p2 != p0 || el.p3 != p0 ) {
				CubicBezD  c( p0, el.p1, el.p2, el.p3 );
				glm::dvec2 tan0 = startTangent( c );
				glm::dvec2 tan1 = endTangent( c );
				doJoin( style, tan0, tolerance );
				doCubic( style, c, tolerance );
				mLastTan = tan1;
			}
			else {
				markDegenerate( glm::dvec2( 0.0 ) );
			}
			break;

		case Path2d::CLOSE:
			if( p0 != mStartPt ) {
				glm::dvec2 tangent = mStartPt - p0;
				doJoin( style, tangent, tolerance );
				mLastTan = tangent;
				doLine( style, tangent, mStartPt );
			}
			else {
				markDegenerate( glm::dvec2( 0.0 ) );
			}
			finishClosed( style, tolerance );
			break;
	}
}

double elementArclen( const PathEl& el, const glm::dvec2& prevPt )
{
	switch( el.type ) {
		case Path2d::MOVETO:
			return 0.0;
		case Path2d::LINETO:
			return glm::length( el.p1 - prevPt );
		case Path2d::QUADTO:
			{
				glm::dvec2 q[3] = { prevPt, el.p1, el.p2 };
				return calcQuadraticBezierArcLength( q );
			}
		case Path2d::CUBICTO:
			{
				glm::dvec2 p[4] = { prevPt, el.p1, el.p2, el.p3 };
				return calcCubicBezierArcLength( p );
			}
		case Path2d::CLOSE:
			return 0.0;
	}
	return 0.0;
}

glm::dvec2 elementEndPoint( const PathEl& el )
{
	switch( el.type ) {
		case Path2d::MOVETO:
		case Path2d::LINETO:
			return el.p1;
		case Path2d::QUADTO:
			return el.p2;
		case Path2d::CUBICTO:
			return el.p3;
		default:
			return glm::dvec2( 0.0 );
	}
}

glm::dvec2 elementStartTangent( const PathEl& el, const glm::dvec2& prevPt )
{
	switch( el.type ) {
		case Path2d::LINETO:
			return el.p1 - prevPt;
		case Path2d::QUADTO:
			{
				glm::dvec2 d = el.p1 - prevPt;
				return ( glm::length2( d ) > 1e-12 ) ? d : ( el.p2 - prevPt );
			}
		case Path2d::CUBICTO:
			return startTangent( CubicBezD( prevPt, el.p1, el.p2, el.p3 ) );
		default:
			return glm::dvec2( 0.0 );
	}
}

void splitElementLeft( const PathEl& el, const glm::dvec2& prevPt, double t, std::vector<StrokePathEl>& out )
{
	if( t <= 0.0 )
		return;
	if( t >= 1.0 ) {
		switch( el.type ) {
			case Path2d::LINETO:
				out.push_back( StrokePathEl::path( PathEl::lineTo( el.p1 ) ) );
				break;
			case Path2d::QUADTO:
				out.push_back( StrokePathEl::path( PathEl::quadTo( el.p1, el.p2 ) ) );
				break;
			case Path2d::CUBICTO:
				out.push_back( StrokePathEl::path( PathEl::curveTo( el.p1, el.p2, el.p3 ) ) );
				break;
			default:
				break;
		}
		return;
	}

	switch( el.type ) {
		case Path2d::LINETO:
			{
				glm::dvec2 pt = prevPt + t * ( el.p1 - prevPt );
				out.push_back( StrokePathEl::path( PathEl::lineTo( pt ) ) );
				break;
			}
		case Path2d::QUADTO:
			{
				glm::dvec2 q[3] = { prevPt, el.p1, el.p2 };
				glm::dvec2 result[3];
				subdivideQuadraticLeft( q, t, result );
				out.push_back( StrokePathEl::path( PathEl::quadTo( result[1], result[2] ) ) );
				break;
			}
		case Path2d::CUBICTO:
			{
				glm::dvec2 p[4] = { prevPt, el.p1, el.p2, el.p3 };
				glm::dvec2 result[4];
				subdivideCubicLeft( p, t, result );
				out.push_back( StrokePathEl::path( PathEl::curveTo( result[1], result[2], result[3] ) ) );
				break;
			}
		default:
			break;
	}
}

PathEl splitElementRight( const PathEl& el, const glm::dvec2& prevPt, double t )
{
	PathEl result = el;
	if( t <= 0.0 )
		return result;
	if( t >= 1.0 ) {
		glm::dvec2 endPt = elementEndPoint( el );
		result.p1 = result.p2 = result.p3 = endPt;
		return result;
	}

	switch( el.type ) {
		case Path2d::LINETO:
			// Right portion of a line still ends at original endpoint (el.p1)
			// The new starting point will be tracked externally via prevPt
			// No modification needed - result.p1 is already el.p1
			break;
		case Path2d::QUADTO:
			{
				glm::dvec2 q[3] = { prevPt, el.p1, el.p2 };
				glm::dvec2 rightQ[3];
				subdivideQuadraticRight( q, t, rightQ );
				result.p1 = rightQ[1];
				result.p2 = rightQ[2];
				break;
			}
		case Path2d::CUBICTO:
			{
				glm::dvec2 p[4] = { prevPt, el.p1, el.p2, el.p3 };
				glm::dvec2 rightP[4];
				subdivideCubicRight( p, t, rightP );
				result.p1 = rightP[1];
				result.p2 = rightP[2];
				result.p3 = rightP[3];
				break;
			}
		default:
			break;
	}
	return result;
}

double elementInvArclen( const PathEl& el, const glm::dvec2& prevPt, double targetLen )
{
	switch( el.type ) {
		case Path2d::LINETO:
			{
				double totalLen = glm::length( el.p1 - prevPt );
				return ( totalLen > 0.0 ) ? std::clamp( targetLen / totalLen, 0.0, 1.0 ) : 0.0;
			}
		case Path2d::QUADTO:
			{
				glm::dvec2 q[3] = { prevPt, el.p1, el.p2 };
				return calcQuadraticBezierTimeForDistance( q, targetLen, DASH_ACCURACY );
			}
		case Path2d::CUBICTO:
			{
				glm::dvec2 p[4] = { prevPt, el.p1, el.p2, el.p3 };
				return calcCubicBezierTimeForDistance( p, targetLen, DASH_ACCURACY );
			}
		default:
			return 0.0;
	}
}

std::vector<StrokePathEl> dashInternal( const BezPathD& path, float dashOffset, const std::vector<float>& dashPattern )
{
	auto passThrough = [&]() {
		std::vector<StrokePathEl> out;
		out.reserve( path.size() );
		for( const auto& el : path ) {
			out.push_back( StrokePathEl::path( el ) );
		}
		return out;
	};

	if( dashPattern.empty() ) {
		return passThrough();
	}

	// Sanitize dash pattern: use absolute values, keep finite entries >= 0 (preserving 0-length dots)
	std::vector<double> sanitizedPattern;
	sanitizedPattern.reserve( dashPattern.size() );
	for( double d : dashPattern ) {
		double absD = std::abs( d );
		if( std::isfinite( absD ) ) {
			sanitizedPattern.push_back( absD );
		}
	}
	if( sanitizedPattern.empty() ) {
		return passThrough();
	}

	double patternLen = 0.0;
	for( double d : sanitizedPattern ) {
		patternLen += d;
	}
	if( patternLen <= 0.0 || ! std::isfinite( patternLen ) ) {
		return passThrough();
	}

	double fullPeriod = ( sanitizedPattern.size() % 2 == 0 ) ? patternLen : ( 2.0 * patternLen );
	if( ! std::isfinite( fullPeriod ) || fullPeriod <= 0.0 ) {
		return passThrough();
	}

	double offset = std::isfinite( dashOffset ) ? std::fmod( static_cast<double>( dashOffset ), fullPeriod ) : 0.0;
	if( offset < 0.0 ) {
		offset += fullPeriod;
	}

	std::vector<StrokePathEl> result;
	glm::dvec2				  currentPt( 0.0 );
	glm::dvec2				  startPt( 0.0 );
	bool					  needMoveTo = true;
	bool					  subpathHasDrawing = false;
	bool					  subpathHasNonzeroSegment = false;
	bool					  subpathStartedActive = true;
	bool					  subpathHadGap = false;
	bool					  subpathClosed = false;
	size_t					  subpathResultStart = 0;

	size_t dashIdx = 0;
	double dashRemaining = sanitizedPattern[0];
	bool   isActive = true;

	auto advanceDashPhase = [&]( double dist ) {
		if( ! std::isfinite( dist ) || dist <= 0.0 ) {
			return;
		}
		double rem = std::fmod( dist, fullPeriod );
		if( ! std::isfinite( rem ) || rem <= 0.0 ) {
			return;
		}
		size_t maxSteps = ( sanitizedPattern.size() % 2 == 0 ) ? sanitizedPattern.size() : ( 2 * sanitizedPattern.size() );
		for( size_t steps = 0; rem > 0.0 && dashRemaining <= rem && steps < maxSteps; ++steps ) {
			rem -= dashRemaining;
			dashIdx = ( dashIdx + 1 ) % sanitizedPattern.size();
			dashRemaining = sanitizedPattern[dashIdx];
			isActive = ! isActive;
		}
		if( rem > 0.0 ) {
			dashRemaining = std::max( 0.0, dashRemaining - rem );
			if( dashRemaining <= 0.0 && sanitizedPattern[dashIdx] > 0.0 ) {
				dashIdx = ( dashIdx + 1 ) % sanitizedPattern.size();
				dashRemaining = sanitizedPattern[dashIdx];
				isActive = ! isActive;
			}
		}
	};

	auto resetDashState = [&]() {
		dashIdx = 0;
		dashRemaining = sanitizedPattern[0];
		isActive = true;
		advanceDashPhase( offset );
	};

	auto emitFullElement = [&]( const PathEl& segEl ) {
		switch( segEl.type ) {
			case Path2d::LINETO:
				result.push_back( StrokePathEl::path( PathEl::lineTo( segEl.p1 ) ) );
				break;
			case Path2d::QUADTO:
				result.push_back( StrokePathEl::path( PathEl::quadTo( segEl.p1, segEl.p2 ) ) );
				break;
			case Path2d::CUBICTO:
				result.push_back( StrokePathEl::path( PathEl::curveTo( segEl.p1, segEl.p2, segEl.p3 ) ) );
				break;
			default:
				break;
		}
	};

	auto dashSegment = [&]( const PathEl& segEl ) {
		constexpr size_t MAX_DASH_STEPS_PER_SEGMENT = 200000;

		glm::dvec2 prevPt = currentPt;
		PathEl	   remainingEl = segEl;
		double	   segLen = elementArclen( segEl, prevPt );
		if( ! std::isfinite( segLen ) ) {
			return;
		}

		// Zero-length segment: emit a degenerate dot when active, keeping any pending zero-length dash
		// open so a following nonzero segment can supply its tangent (matching SVG/kurbo).
		if( segLen <= 0.0 ) {
			if( isActive ) {
				if( needMoveTo ) {
					result.push_back( StrokePathEl::path( PathEl::moveTo( prevPt ) ) );
					needMoveTo = false;
				}
				result.push_back( StrokePathEl::degenerate( prevPt, glm::dvec2( 0.0 ) ) );
			}
			return;
		}

		subpathHasNonzeroSegment = true;

		// Guard against pathological tiny dash patterns (e.g. 1e-18 where segRemaining -= dashRemaining
		// is a floating-point no-op, or millions of sub-resolution dashes per segment).
		// Emit the sub-resolution segment solid (standard graphics fallback) and advance dash phase.
		double estimatedSteps = ( segLen / patternLen ) * static_cast<double>( sanitizedPattern.size() );
		if( ! std::isfinite( estimatedSteps ) || estimatedSteps > static_cast<double>( MAX_DASH_STEPS_PER_SEGMENT ) || ( segLen - patternLen ) >= segLen ) {
			if( needMoveTo ) {
				result.push_back( StrokePathEl::path( PathEl::moveTo( prevPt ) ) );
				needMoveTo = false;
			}
			emitFullElement( segEl );
			advanceDashPhase( segLen );
			needMoveTo = ! isActive;
			subpathHadGap = true;
			return;
		}

		double segRemaining = segLen;
		size_t cycleSteps = 0;
		double cycleStartRemaining = segRemaining;
		size_t totalSteps = 0;

		while( segRemaining > 0.0 ) {
			if( totalSteps++ >= MAX_DASH_STEPS_PER_SEGMENT ) {
				bool emittedTail = isActive;
				if( emittedTail ) {
					if( needMoveTo ) {
						result.push_back( StrokePathEl::path( PathEl::moveTo( prevPt ) ) );
						needMoveTo = false;
					}
					emitFullElement( remainingEl );
				}
				advanceDashPhase( segRemaining );
				needMoveTo = ! ( emittedTail && isActive );
				subpathHadGap = true;
				break;
			}

			if( dashRemaining < segRemaining ) {
				if( dashRemaining <= 0.0 ) {
					if( isActive ) {
						if( needMoveTo ) {
							result.push_back( StrokePathEl::path( PathEl::moveTo( prevPt ) ) );
							needMoveTo = false;
						}
						result.push_back( StrokePathEl::degenerate( prevPt, elementStartTangent( remainingEl, prevPt ) ) );
						needMoveTo = true;
					}
					subpathHadGap = true;
					dashIdx = ( dashIdx + 1 ) % sanitizedPattern.size();
					dashRemaining = sanitizedPattern[dashIdx];
					isActive = ! isActive;
					if( ++cycleSteps >= sanitizedPattern.size() ) {
						if( segRemaining >= cycleStartRemaining ) {
							advanceDashPhase( segRemaining );
							needMoveTo = true;
							break;
						}
						cycleSteps = 0;
						cycleStartRemaining = segRemaining;
					}
					continue;
				}

				double t = elementInvArclen( remainingEl, prevPt, dashRemaining );
				if( t >= 1.0 ) {
					// Actual remaining curve length was <= dashRemaining (e.g. whole-curve quadrature overestimate).
					// Emit remaining geometry if active and preserve any unconsumed dashRemaining for the next segment.
					double actualLen = elementArclen( remainingEl, prevPt );
					if( isActive ) {
						if( needMoveTo ) {
							result.push_back( StrokePathEl::path( PathEl::moveTo( prevPt ) ) );
							needMoveTo = false;
						}
						emitFullElement( remainingEl );
					}
					else {
						subpathHadGap = true;
					}
					if( std::isfinite( actualLen ) && actualLen < dashRemaining - 1e-12 ) {
						dashRemaining -= actualLen;
					}
					else if( isActive ) {
						dashIdx = ( dashIdx + 1 ) % sanitizedPattern.size();
						dashRemaining = sanitizedPattern[dashIdx];
						isActive = ! isActive;
						needMoveTo = true;
					}
					else {
						dashRemaining = 0.0;
					}
					segRemaining = 0.0;
					continue;
				}

				if( isActive ) {
					if( needMoveTo ) {
						result.push_back( StrokePathEl::path( PathEl::moveTo( prevPt ) ) );
						needMoveTo = false;
					}
					splitElementLeft( remainingEl, prevPt, t, result );
				}
				subpathHadGap = true;

				glm::dvec2 splitPt;
				switch( remainingEl.type ) {
					case Path2d::LINETO:
						splitPt = prevPt + t * ( remainingEl.p1 - prevPt );
						break;
					case Path2d::QUADTO:
						{
							glm::dvec2 q[3] = { prevPt, remainingEl.p1, remainingEl.p2 };
							splitPt = evalQuadraticBezier( q, t );
							break;
						}
					case Path2d::CUBICTO:
						{
							glm::dvec2 p[4] = { prevPt, remainingEl.p1, remainingEl.p2, remainingEl.p3 };
							splitPt = evalCubicBezier( p, t );
							break;
						}
					default:
						splitPt = prevPt;
				}

				remainingEl = splitElementRight( remainingEl, prevPt, t );
				prevPt = splitPt;

				segRemaining -= dashRemaining;
				dashIdx = ( dashIdx + 1 ) % sanitizedPattern.size();
				dashRemaining = sanitizedPattern[dashIdx];
				isActive = ! isActive;
				needMoveTo = true;

				if( ++cycleSteps >= sanitizedPattern.size() ) {
					if( segRemaining >= cycleStartRemaining ) {
						advanceDashPhase( segRemaining );
						needMoveTo = true;
						break;
					}
					cycleSteps = 0;
					cycleStartRemaining = segRemaining;
				}
			}
			else {
				bool wasActive = isActive;
				if( isActive ) {
					if( needMoveTo ) {
						result.push_back( StrokePathEl::path( PathEl::moveTo( prevPt ) ) );
						needMoveTo = false;
					}
					emitFullElement( remainingEl );
				}
				else {
					subpathHadGap = true;
				}
				dashRemaining -= segRemaining;
				if( wasActive && dashRemaining <= 0.0 ) {
					dashIdx = ( dashIdx + 1 ) % sanitizedPattern.size();
					dashRemaining = sanitizedPattern[dashIdx];
					isActive = ! isActive;
					needMoveTo = true;
				}
				segRemaining = 0.0;
			}
		}
	};

	auto beginSubpath = [&]() {
		resetDashState();
		needMoveTo = true;
		subpathHasDrawing = false;
		subpathHasNonzeroSegment = false;
		subpathStartedActive = isActive;
		subpathHadGap = ! isActive;
		subpathResultStart = result.size();
	};

	beginSubpath();

	for( const auto& el : path ) {
		if( el.type == Path2d::MOVETO ) {
			currentPt = el.p1;
			startPt = el.p1;
			subpathClosed = false;
			beginSubpath();
			continue;
		}

		if( el.type == Path2d::CLOSE ) {
			if( subpathClosed ) {
				continue;
			}
			if( currentPt != startPt || ! subpathHasDrawing ) {
				PathEl lineEl = PathEl::lineTo( startPt );
				dashSegment( lineEl );
				subpathHasDrawing = true;
			}
			if( subpathHasNonzeroSegment && subpathStartedActive && result.size() > subpathResultStart ) {
				if( ! subpathHadGap ) {
					// Entire closed subpath stayed in one unbroken active dash: emit ClosePath for proper join
					result.push_back( StrokePathEl::path( PathEl::close() ) );
				}
				else if( isActive && ! needMoveTo ) {
					// Closing dash ended active at startPt: join seamlessly with first dash unless first dash is degenerate
					size_t firstDashEnd = subpathResultStart + 1;
					bool   firstDashHasGeometry = false;
					while( firstDashEnd < result.size() && result[firstDashEnd].el.type != Path2d::MOVETO ) {
						if( ! result[firstDashEnd].isDegenerate ) {
							firstDashHasGeometry = true;
						}
						++firstDashEnd;
					}
					if( firstDashHasGeometry && firstDashEnd < result.size() ) {
						size_t segCount = firstDashEnd - ( subpathResultStart + 1 );
						result.reserve( result.size() + segCount );
						for( size_t i = 0; i < segCount; ++i ) {
							const auto& dashEl = result[subpathResultStart + 1 + i];
							if( ! dashEl.isDegenerate ) {
								result.push_back( dashEl );
							}
						}
						result.erase( result.begin() + static_cast<std::ptrdiff_t>( subpathResultStart ),
									  result.begin() + static_cast<std::ptrdiff_t>( firstDashEnd ) );
					}
				}
			}
			currentPt = startPt;
			subpathClosed = true;
			beginSubpath();
			continue;
		}

		subpathClosed = false;
		dashSegment( el );
		subpathHasDrawing = true;
		currentPt = elementEndPoint( el );
	}

	return result;
}

BezPathD strokeInternal( const BezPathD& path, const StrokeStyle& style, double tolerance )
{
	if( ! std::isfinite( style.getWidth() ) || style.getWidth() <= 0.0 || ! std::isfinite( tolerance ) ) {
		return BezPathD();
	}

	double		  safeTolerance = ( tolerance > 0.0 ) ? tolerance : 0.25;
	StrokeContext ctx;
	ctx.mJoinThresh = 2.0 * safeTolerance / style.getWidth();

	if( style.getDashPattern().empty() ) {
		for( const auto& el : path ) {
			ctx.processElement( el, style, safeTolerance );
		}
		ctx.finish( style, safeTolerance );
	}
	else {
		// For dashed strokes, each dash uses startCap/endCap from the style
		StrokeStyle dashStyle = style;
		dashStyle.setDashes( 0, {} ); // Don't re-apply dashing

		std::vector<StrokePathEl> dashedPath = dashInternal( path, style.getDashOffset(), style.getDashPattern() );
		for( const auto& sel : dashedPath ) {
			ctx.processStrokeElement( sel, dashStyle, safeTolerance );
		}
		ctx.finish( dashStyle, safeTolerance );
	}
	return ctx.output();
}

} // anonymous namespace

// OffsetContext - Path Offset Algorithm
//
// This class implements curve offsetting (parallel curves) for Path2d.
// Given a path and a signed distance, it produces a new path offset perpendicular
// to the original by that distance. Positive distances offset to the left
// (outward for counter-clockwise paths), negative to the right.
//
// ALGORITHM OVERVIEW:
//
// The key challenge is handling corners (joins between segments). At each corner
// we must decide whether it's convex or concave relative to the offset direction:
//
//   - CONVEX corners: The offset curves diverge, creating a gap that must be
//     filled with join geometry (round arc, bevel line, or miter point).
//
//   - CONCAVE corners: The offset curves converge and would overlap/cross.
//     We compute the intersection point and use it as the shared endpoint,
//     effectively trimming both curves to meet cleanly.
//
// DEFERRED EMISSION:
//
// We use a "deferred emission" strategy: each segment is stored as "pending"
// rather than emitted immediately. When we encounter the next segment, we know
// the incoming tangent (from pending) and outgoing tangent (from next segment),
// allowing us to:
//   1. Determine if the corner is convex or concave
//   2. Compute the correct endpoint (natural offset point or intersection)
//   3. Emit appropriate join geometry for convex corners
//
// This avoids the need to backpatch previously emitted geometry.
//
// SEGMENT TYPES:
//
//   - Lines: Offset is trivial - move perpendicular by distance
//   - Cubics: Use Tiller-Hanson approximation (subdivide and offset control points)
//   - Quads: Elevated to cubics for uniform handling
//
// CLOSED PATHS:
//
// For closed paths, the closing segment (back to start) and the first segment
// form a corner that must also be handled. We store the first segment's tangent
// and use it when closing to ensure the join is computed correctly.
//

class OffsetContext {
  public:
	OffsetContext( double dist, Join join, double miterLimit, double tol )
		: mDistance( dist )
		, mJoin( join )
		, mMiterLimit( miterLimit )
		, mTolerance( tol )
	{
	}

	void	  processElement( const PathEl& el );
	void	  finish();
	BezPathD& output() { return mOutput; }

  private:
	// Compute offset point given original point and tangent direction
	glm::dvec2 offsetPoint( const glm::dvec2& pt, const glm::dvec2& tan ) const;

	// Compute intersection of two offset lines at a corner
	glm::dvec2 computeIntersection( const glm::dvec2& corner, const glm::dvec2& prevTan, const glm::dvec2& nextTan ) const;

	// Flush pending segment, computing join with nextTan
	// For closed paths, pass the first segment's tangent to handle closing join
	void flushPending( const glm::dvec2& nextTan );

	// Emit join geometry for convex corner based on join style
	void emitJoin( const glm::dvec2& corner, const glm::dvec2& prevTan, const glm::dvec2& nextTan, double angle );

	// Close the current subpath, handling the closing join
	void closeSubpath();

	double mDistance = 0.0;
	Join   mJoin = Join::Round;
	double mMiterLimit = 4.0;
	double mTolerance = 0.25;

	BezPathD mOutput;

	// Subpath state
	glm::dvec2 mSubpathStart{ 0.0 };
	glm::dvec2 mCurrentPt{ 0.0 };

	// First segment info (needed for closing join)
	glm::dvec2 mFirstTan{ 0.0 };
	bool	   mHaveFirst = false;

	// Pending segment (not yet emitted)
	// For lines: mPendingCubicOffset is empty
	// For cubics: mPendingCubicOffset contains offset geometry
	bool	   mHasPending = false;
	glm::dvec2 mPendingEndPt{ 0.0 }; // End point on original path
	glm::dvec2 mPendingTan{ 0.0 };	 // End tangent direction
	BezPathD   mPendingCubicOffset;	 // Empty for lines, populated for cubics
};

glm::dvec2 OffsetContext::offsetPoint( const glm::dvec2& pt, const glm::dvec2& tan ) const
{
	double len = glm::length( tan );
	if( ! std::isfinite( len ) || len < 1e-9 )
		return pt;
	glm::dvec2 norm( -tan.y / len, tan.x / len );
	return pt + mDistance * norm;
}

glm::dvec2 OffsetContext::computeIntersection( const glm::dvec2& corner, const glm::dvec2& prevTan, const glm::dvec2& nextTan ) const
{
	double prevLen = glm::length( prevTan );
	double nextLen = glm::length( nextTan );
	if( ! std::isfinite( prevLen ) || prevLen < 1e-9 || ! std::isfinite( nextLen ) || nextLen < 1e-9 ) {
		return offsetPoint( corner, nextTan );
	}

	glm::dvec2 prevTanNorm = prevTan / prevLen;
	glm::dvec2 nextTanNorm = nextTan / nextLen;

	// Offset lines from corner
	glm::dvec2 prevNorm = ( mDistance / prevLen ) * glm::dvec2( -prevTan.y, prevTan.x );
	glm::dvec2 nextNorm = ( mDistance / nextLen ) * glm::dvec2( -nextTan.y, nextTan.x );

	glm::dvec2 offset1 = corner + prevNorm;
	glm::dvec2 offset2 = corner + nextNorm;

	// Solve for intersection
	double denom = prevTanNorm.x * nextTanNorm.y - prevTanNorm.y * nextTanNorm.x;
	if( ! std::isfinite( denom ) || std::abs( denom ) < 1e-9 ) {
		return offset2; // Nearly parallel, use next offset point
	}

	glm::dvec2 diff = offset2 - offset1;
	double	   t = ( diff.x * nextTanNorm.y - diff.y * nextTanNorm.x ) / denom;
	return offset1 + t * prevTanNorm;
}

void OffsetContext::emitJoin( const glm::dvec2& corner, const glm::dvec2& prevTan, const glm::dvec2& nextTan, double angle )
{
	double prevLen = glm::length( prevTan );
	double nextLen = glm::length( nextTan );
	if( ! std::isfinite( prevLen ) || prevLen < 1e-9 || ! std::isfinite( nextLen ) || nextLen < 1e-9 || ! std::isfinite( angle ) )
		return;

	switch( mJoin ) {
		case Join::Round:
			{
				glm::dvec2 norm0 = ( mDistance / nextLen ) * glm::dvec2( -nextTan.y, nextTan.x );
				glm::dvec2 arcNorm = -norm0;
				if( mDistance > 0 ) {
					roundJoinRev( mOutput, mTolerance, corner, arcNorm, -angle );
				}
				else {
					roundJoin( mOutput, mTolerance, corner, arcNorm, angle );
				}
				break;
			}
		case Join::Bevel:
			{
				// Line from current position to start of next segment
				glm::dvec2 nextStart = offsetPoint( corner, nextTan );
				mOutput.lineTo( nextStart );
				break;
			}
		case Join::Miter:
			{
				double absDist = std::abs( mDistance );
				if( absDist <= 0.0 || ! std::isfinite( absDist ) ) {
					mOutput.lineTo( offsetPoint( corner, nextTan ) );
					break;
				}

				// Compute miter point (intersection of offset lines)
				glm::dvec2 miterPt = computeIntersection( corner, prevTan, nextTan );

				// Check miter limit: ratio of miter length to offset distance
				glm::dvec2 prevEnd = offsetPoint( corner, prevTan );
				double	   miterLen = glm::length( miterPt - prevEnd );
				double	   miterRatio = miterLen / absDist;

				if( std::isfinite( miterRatio ) && miterRatio <= mMiterLimit ) {
					// Within limit: draw to miter point, then to next segment start
					mOutput.lineTo( miterPt );
					glm::dvec2 nextStart = offsetPoint( corner, nextTan );
					mOutput.lineTo( nextStart );
				}
				else {
					// Exceeds limit: fall back to bevel
					glm::dvec2 nextStart = offsetPoint( corner, nextTan );
					mOutput.lineTo( nextStart );
				}
				break;
			}
	}
}

void OffsetContext::flushPending( const glm::dvec2& nextTan )
{
	if( ! mHasPending )
		return;

	bool isLine = mPendingCubicOffset.empty();

	// Compute join parameters
	double prevLen = glm::length( mPendingTan );
	double nextLen = glm::length( nextTan );

	if( ! std::isfinite( prevLen ) || prevLen < 1e-9 || ! std::isfinite( nextLen ) || nextLen < 1e-9 ) {
		// Degenerate tangent - just emit to natural endpoint
		if( isLine ) {
			mOutput.lineTo( offsetPoint( mPendingEndPt, mPendingTan ) );
		}
		else {
			// Emit cubic offset (skip initial moveTo)
			bool first = true;
			for( const auto& el : mPendingCubicOffset ) {
				if( first && el.type == Path2d::MOVETO ) {
					first = false;
					continue;
				}
				switch( el.type ) {
					case Path2d::LINETO:
						mOutput.lineTo( el.p1 );
						break;
					case Path2d::CUBICTO:
						mOutput.curveTo( el.p1, el.p2, el.p3 );
						break;
					default:
						break;
				}
			}
		}
		return;
	}

	glm::dvec2 prevTanNorm = mPendingTan / prevLen;
	glm::dvec2 nextTanNorm = nextTan / nextLen;

	double cross = prevTanNorm.x * nextTanNorm.y - prevTanNorm.y * nextTanNorm.x;
	double dot = glm::dot( prevTanNorm, nextTanNorm );

	// Check if nearly parallel (no join needed)
	bool parallel = std::abs( cross ) < 1e-6 && dot > 0;

	// Convex vs concave
	bool   isConvex = cross * mDistance < 0;
	double angle = std::atan2( cross, dot );

	if( isLine ) {
		if( parallel || isConvex ) {
			// Emit line to natural endpoint
			mOutput.lineTo( offsetPoint( mPendingEndPt, mPendingTan ) );
		}
		else {
			// Concave: emit line to intersection point
			glm::dvec2 intersection = computeIntersection( mPendingEndPt, mPendingTan, nextTan );
			mOutput.lineTo( intersection );
		}
	}
	else {
		// For cubics, emit the offset geometry
		// Note: For concave corners, we'd ideally trim the cubic at the intersection,
		// but for simplicity we emit as-is (endpoint adjustment is imperfect for curves)
		bool first = true;
		for( const auto& el : mPendingCubicOffset ) {
			if( first && el.type == Path2d::MOVETO ) {
				first = false;
				continue;
			}
			switch( el.type ) {
				case Path2d::LINETO:
					mOutput.lineTo( el.p1 );
					break;
				case Path2d::CUBICTO:
					mOutput.curveTo( el.p1, el.p2, el.p3 );
					break;
				default:
					break;
			}
		}
	}

	// Emit join for convex corner (after the line/curve, before next segment)
	if( ! parallel && isConvex ) {
		emitJoin( mPendingEndPt, mPendingTan, nextTan, angle );
	}
}

void OffsetContext::closeSubpath()
{
	if( ! mHaveFirst || ! mHasPending ) {
		if( mHaveFirst )
			mOutput.closePath();
		mHasPending = false;
		mHaveFirst = false;
		return;
	}

	// Handle the closing segment (from current point back to subpath start)
	glm::dvec2 closingTan = mSubpathStart - mCurrentPt;
	if( glm::length( closingTan ) > 1e-9 ) {
		// Flush pending with closing segment's tangent
		flushPending( closingTan );

		// Now the closing segment becomes pending (as a line)
		mHasPending = true;
		mPendingCubicOffset.clear();
		mPendingEndPt = mSubpathStart;
		mPendingTan = closingTan;
	}

	// Final join: flush closing segment with first segment's tangent
	flushPending( mFirstTan );

	// Update the initial MOVETO to match where we ended up
	// This ensures closePath() connects correctly
	auto& els = mOutput.elements();

	// Get the current endpoint
	glm::dvec2 currentPt{ 0.0 };
	for( auto it = els.rbegin(); it != els.rend(); ++it ) {
		if( it->type == Path2d::LINETO ) {
			currentPt = it->p1;
			break;
		}
		else if( it->type == Path2d::QUADTO ) {
			currentPt = it->p2;
			break;
		}
		else if( it->type == Path2d::CUBICTO ) {
			currentPt = it->p3;
			break;
		}
		else if( it->type == Path2d::MOVETO ) {
			currentPt = it->p1;
			break;
		}
	}

	// Update the moveTo
	for( auto& el : els ) {
		if( el.type == Path2d::MOVETO ) {
			el.p1 = currentPt;
			break;
		}
	}

	mOutput.closePath();
	mHasPending = false;
	mHaveFirst = false;
}

void OffsetContext::processElement( const PathEl& el )
{
	switch( el.type ) {
		case Path2d::MOVETO:
			finish();
			mSubpathStart = el.p1;
			mCurrentPt = el.p1;
			mHasPending = false;
			mHaveFirst = false;
			break;

		case Path2d::LINETO:
			{
				if( ! isFinite( mCurrentPt ) || ! isFinite( el.p1 ) )
					break;
				glm::dvec2 tangent = el.p1 - mCurrentPt;
				double	   tanLen = glm::length( tangent );
				if( ! std::isfinite( tanLen ) || tanLen < 1e-9 )
					break;

				if( ! mHaveFirst ) {
					// First segment - emit moveTo at natural offset start
					mOutput.moveTo( offsetPoint( mCurrentPt, tangent ) );
					mFirstTan = tangent;
					mHaveFirst = true;
				}
				else {
					// Flush previous segment with this tangent
					flushPending( tangent );
				}

				// Store this line as pending
				mHasPending = true;
				mPendingCubicOffset.clear();
				mPendingEndPt = el.p1;
				mPendingTan = tangent;
				mCurrentPt = el.p1;
				break;
			}

		case Path2d::QUADTO:
			{
				if( ! isFinite( mCurrentPt ) || ! isFinite( el.p1 ) || ! isFinite( el.p2 ) )
					break;
				glm::dvec2 q[3] = { mCurrentPt, el.p1, el.p2 };
				glm::dvec2 c[4];
				raiseQuadraticToCubic( q, c );
				CubicBezD cubic( c[0], c[1], c[2], c[3] );
				if( isPoint( cubic ) )
					break;

				glm::dvec2 tan0 = startTangent( cubic );
				glm::dvec2 endTan = endTangent( cubic );

				if( ! mHaveFirst ) {
					mOutput.moveTo( offsetPoint( mCurrentPt, tan0 ) );
					mFirstTan = tan0;
					mHaveFirst = true;
				}
				else
					flushPending( tan0 );

				// Compute and store cubic offset
				mPendingCubicOffset.clear();
				offsetCubic( cubic, mDistance, mTolerance, mPendingCubicOffset );

				mHasPending = true;
				mPendingEndPt = el.p2;
				mPendingTan = endTan;
				mCurrentPt = el.p2;
				break;
			}

		case Path2d::CUBICTO:
			{
				if( ! isFinite( mCurrentPt ) || ! isFinite( el.p1 ) || ! isFinite( el.p2 ) || ! isFinite( el.p3 ) )
					break;
				CubicBezD cubic( mCurrentPt, el.p1, el.p2, el.p3 );
				if( isPoint( cubic ) )
					break;

				glm::dvec2 tan0 = startTangent( cubic );
				glm::dvec2 endTan = endTangent( cubic );

				if( ! mHaveFirst ) {
					mOutput.moveTo( offsetPoint( mCurrentPt, tan0 ) );
					mFirstTan = tan0;
					mHaveFirst = true;
				}
				else
					flushPending( tan0 );

				// Compute and store cubic offset
				mPendingCubicOffset.clear();
				offsetCubic( cubic, mDistance, mTolerance, mPendingCubicOffset );

				mHasPending = true;
				mPendingEndPt = el.p3;
				mPendingTan = endTan;
				mCurrentPt = el.p3;
				break;
			}

		case Path2d::CLOSE:
			closeSubpath();
			break;
	}
}

void OffsetContext::finish()
{
	// For open paths, just emit the pending segment to its natural endpoint
	if( ! mHasPending )
		return;

	if( mPendingCubicOffset.empty() ) {
		// Line
		mOutput.lineTo( offsetPoint( mPendingEndPt, mPendingTan ) );
	}
	else {
		// Cubic
		bool first = true;
		for( const auto& el : mPendingCubicOffset ) {
			if( first && el.type == Path2d::MOVETO ) {
				first = false;
				continue;
			}
			switch( el.type ) {
				case Path2d::LINETO:
					mOutput.lineTo( el.p1 );
					break;
				case Path2d::CUBICTO:
					mOutput.curveTo( el.p1, el.p2, el.p3 );
					break;
				default:
					break;
			}
		}
	}
	mHasPending = false;
	mHaveFirst = false;
}

Path2d Path2d::calcOffset( float distance, Join join, float miterLimit, float tolerance, bool removeSelfIntersections ) const
{
	if( ! std::isfinite( distance ) )
		return Path2d();

	for( const auto& pt : mPoints ) {
		if( ! std::isfinite( pt.x ) || ! std::isfinite( pt.y ) )
			return Path2d();
	}

	double safeTolerance = ( std::isfinite( tolerance ) && tolerance > 0.0f ) ? static_cast<double>( tolerance ) : 0.25;
	double safeMiterLimit = std::isfinite( miterLimit ) ? static_cast<double>( miterLimit ) : 4.0;

	BezPathD bezPath = toDoublePrecision( *this );

	OffsetContext ctx( static_cast<double>( distance ), join, safeMiterLimit, safeTolerance );
	for( const auto& el : bezPath )
		ctx.processElement( el );
	ctx.finish();

	if( ! allElementsFiniteFloatRange( ctx.output() ) )
		return Path2d();

	Path2d result = bezPathToPath2d( ctx.output() );

	if( removeSelfIntersections ) {
		result = result.removeSelfIntersections();
		for( const auto& pt : result.getPoints() ) {
			if( ! std::isfinite( pt.x ) || ! std::isfinite( pt.y ) )
				return Path2d();
		}
	}

	return result;
}

Shape2d Path2d::calcStroke( const StrokeStyle& style, float tolerance ) const
{
	for( const auto& pt : mPoints ) {
		if( ! std::isfinite( pt.x ) || ! std::isfinite( pt.y ) ) {
			return Shape2d();
		}
	}

	BezPathD bezPath = toDoublePrecision( *this );

	BezPathD result = strokeInternal( bezPath, style, static_cast<double>( tolerance ) );

	return bezPathToShape2d( result );
}

Shape2d Path2d::calcDashed( float dashOffset, const std::vector<float>& pattern ) const
{
	BezPathD				  bezPath = toDoublePrecision( *this );
	std::vector<StrokePathEl> dashed = dashInternal( bezPath, dashOffset, pattern );

	BezPathD result;
	result.reserve( dashed.size() );
	for( const auto& sel : dashed ) {
		result.elements().push_back( sel.el );
	}

	return bezPathToShape2d( result );
}

Shape2d Shape2d::calcOffset( float distance, Join join, float miterLimit, float tolerance, bool removeSelfIntersections ) const
{
	Shape2d result;
	for( const auto& contour : mContours )
		result.appendContour( contour.calcOffset( distance, join, miterLimit, tolerance, removeSelfIntersections ) );

	return result;
}

Shape2d Shape2d::calcStroke( const StrokeStyle& style, float tolerance ) const
{
	Shape2d result;
	for( const auto& contour : mContours ) {
		Shape2d strokeContour = contour.calcStroke( style, tolerance );
		result.append( strokeContour );
	}
	return result;
}

Shape2d Shape2d::calcDashed( float dashOffset, const std::vector<float>& pattern ) const
{
	Shape2d result;
	for( const auto& contour : mContours ) {
		Shape2d dashContour = contour.calcDashed( dashOffset, pattern );
		result.append( dashContour );
	}
	return result;
}

} // namespace cinder
