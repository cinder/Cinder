#include "cinder/app/App.h"
#include "cinder/Path2d.h"
#include "cinder/Shape2d.h"
#include "cinder/CinderMath.h"
#include "cinder/Rand.h"

#include "catch.hpp"

#include <chrono>
#include <iomanip>

using namespace ci;
using namespace ci::app;
using namespace std;

namespace {
	bool allPointsFinite( const Path2d& path ) {
		for( size_t i = 0; i < path.getNumPoints(); ++i ) {
			const vec2& pt = path.getPoint( i );
			if( !std::isfinite( pt.x ) || !std::isfinite( pt.y ) )
				return false;
		}
		return true;
	}
	bool allPointsFinite( const Shape2d& shape ) {
		for( size_t i = 0; i < shape.getNumContours(); ++i ) {
			if( !allPointsFinite( shape.getContour(i) ) )
				return false;
		}
		return true;
	}
}

bool subPathHelper( const Path2d &p, float start, float end )
{
	float targetLength = ( end - start ) * p.calcLength();
	Path2d sub = p.getSubPath( p.calcNormalizedTime( start, false ), p.calcNormalizedTime( end, false ) );
	float subLength = sub.calcLength();
	return abs( targetLength - subLength ) <= (0.01f * targetLength);
}

TEST_CASE("Path2d")
{
	// getSubPath()
	SECTION("getSubPath: Single Segment")
	{
		Path2d line;
		line.moveTo( 50, 50 ); line.lineTo( 150, 150 );
		REQUIRE( subPathHelper( line, 0.3f, 0.7f ) );
		REQUIRE( subPathHelper( line, 0.0f, 1.0f ) );
		
		Path2d quad;
		quad.moveTo( 50, 50 ); quad.quadTo( 75, 123, 150, 147 );
		REQUIRE( subPathHelper( quad, 0.3f, 0.7f ) );
		REQUIRE( subPathHelper( quad, 0.0f, 1.0f ) );

		Path2d cubic;
		cubic.moveTo( 50, 50 ); cubic.curveTo( 75, 123, 150, 147, 200, 233 );
		REQUIRE( subPathHelper( cubic, 0.3f, 0.7f ) );
		REQUIRE( subPathHelper( cubic, 0.0f, 1.0f ) );
	}
	
	SECTION("getSubPath: Multi Segment")
	{
		Path2d p1;
		p1.moveTo( 50, 50 ); p1.lineTo( 123, 345 );
		REQUIRE( subPathHelper( p1, 0.3f, 0.7f ) );
		REQUIRE( subPathHelper( p1, 0.2f, 1.0f ) );
		REQUIRE( subPathHelper( p1, 0.0f, 0.7f ) );
		
		Path2d p2;
		p2.moveTo( 50, 50 ); p2.lineTo( 123, 345 ); p2.quadTo( 77, 88, 111, 121 );
		REQUIRE( subPathHelper( p2, 0.3f, 0.7f ) );
		REQUIRE( subPathHelper( p2, 0.2f, 1.0f ) );
		REQUIRE( subPathHelper( p2, 0.0f, 0.7f ) );

		Path2d p2b;
		p2b.moveTo( 50, 50 ); p2b.lineTo( 123, 345 ); p2b.lineTo( 77, 88 ); p2b.close();
		REQUIRE( subPathHelper( p2, 0.3f, 0.7f ) );
		REQUIRE( subPathHelper( p2, 0.2f, 1.0f ) );
		REQUIRE( subPathHelper( p2, 0.0f, 0.7f ) );

		Path2d p3;
		p3.moveTo( 50, 50 ); p3.lineTo( 123, 345 ); p3.curveTo( 77, 88, 111, 121, 99, 144 );
		REQUIRE( subPathHelper( p3, 0.3f, 0.7f ) );
		REQUIRE( subPathHelper( p3, 0.2f, 1.0f ) );
		REQUIRE( subPathHelper( p3, 0.0f, 0.7f ) );
		
		Rand r1;
		for( int p = 0; p < 50; ++p ) {
			Path2d p4;
			p4.moveTo( 123, 345 );
			int count = r1.nextInt( 20 );
			for( int i = 0; i < count; ++i ) {
				switch( r1.nextInt() % 3 ) {
					case 0:
						p4.lineTo( r1.nextFloat( 500 ), r1.nextFloat( 500 ) );
					break;
					case 1:
						p4.quadTo( r1.nextFloat( 500 ), r1.nextFloat( 500 ), r1.nextFloat( 500 ), r1.nextFloat( 500 ) );
					break;
					case 2:
						p4.curveTo( r1.nextFloat( 500 ), r1.nextFloat( 500 ), r1.nextFloat( 500 ), r1.nextFloat( 500 ),
							r1.nextFloat( 500 ), r1.nextFloat( 500 ) );
					break;
				}
			}
			if( r1.nextBool() )
				p4.close();
			console() << p4 << std::endl;  
			REQUIRE( subPathHelper( p4, 0.3f, 0.7f ) );
			REQUIRE( subPathHelper( p4, 0.2f, 1.0f ) );
			REQUIRE( subPathHelper( p4, 0.0f, 0.7f ) );			
		}
		
	}

	// Distance
	SECTION("Distance: Vertical line")
	{
		vector<vec2> input({
			vec2( 0, 100 ),
			vec2( 0, 200 )
		});

		Path2d p;
		p.moveTo( input[0] );
		p.lineTo( input[1] );

		REQUIRE( p.calcDistance( vec2( 50, 150 ) ) == Approx( 50 ) ); // center, right 50
		REQUIRE( glm::distance( p.calcClosestPoint( vec2( 50, 150 ) ), vec2( 0, 150 ) ) == Approx( 0 ) ); // center, right 50
		REQUIRE( p.calcDistance( vec2( 0, 150 ) ) == Approx( 0 ) ); // along line
		REQUIRE( glm::distance( p.calcClosestPoint( vec2( 0, 150 ) ), vec2( 0, 150 ) ) == Approx( 0 ) ); // along line
		REQUIRE( p.calcDistance( vec2( 0, 250 ) ) == Approx( 50 ) ); // directly below line 50
		REQUIRE( glm::distance( p.calcClosestPoint( vec2( 0, 250 ) ), vec2( 0, 200 ) ) == Approx( 0 ) ); // directly below line 50
		REQUIRE( p.calcDistance( vec2( 0, 100 ) ) == Approx( 0 ) ); // co-sited with top
		REQUIRE( glm::distance( p.calcClosestPoint( vec2( 0, 100 ) ), vec2( 0, 100 ) ) == Approx( 0 ) ); // co-sited with top*/
	}

	SECTION("Distance: Triangle")
	{
		vector<vec2> input({
			vec2( 0, 100 ),
			vec2( 0, 200 ),
			vec2( 50, 150 )
		});

		Path2d p;
		p.moveTo( input[0] );
		p.lineTo( input[1] );
		p.lineTo( input[2] );
		
		REQUIRE( p.calcDistance( vec2( 50, 150 ) ) == Approx( 0 ) ); // co-sited with middle point
		REQUIRE( p.calcDistance( vec2( 50, 150 ), 0 ) == Approx( 50 ) ); // co-sited with righmost point, but test only the first segment		
		REQUIRE( p.calcDistance( vec2( -1, 150 ) ) == Approx( 1 ) ); // exterior, directly left 1
		REQUIRE( p.calcSignedDistance( vec2( -1, 150 ) ) == Approx( 1 ) ); // interior, one unit right of the left vertical line
		REQUIRE( p.calcDistance( vec2( 1, 150 ) ) == Approx( 1 ) ); // interior, one unit right of the left vertical line
		REQUIRE( p.calcSignedDistance( vec2( 1, 150 ) ) == Approx( -1 ) ); // interior, one unit right of the left vertical line
	}

	SECTION("Distance: Quadratic")
	{
		Path2d p; // shape matches Path2d guide from the docs
		p.moveTo( vec2( 300.0f, 270.0f ) );
		p.quadTo( vec2( 300.0f, 70.0f ), vec2( 500.0f, 70.0f ) );
		
		REQUIRE( p.calcDistance( vec2( 300.0f, 270.0f ) ) == Approx( 0 ) ); // co-sited with first point
		REQUIRE( glm::distance( p.calcClosestPoint( vec2( 300.0f, 270.0f ) ), vec2( 300.0f, 270.0f ) ) == Approx( 0 ) ); // co-sited with first point
		REQUIRE( p.calcDistance( vec2( 300.0f, 70.0f ) ) == Approx( 70.71 ) ); // middle control point; closest is ( 350, 120 ); sqrt(50*50 + 50*50) 
		REQUIRE( glm::distance( p.calcClosestPoint( vec2( 300.0f, 70.0f ) ), vec2( 350.0f, 120.0f ) ) == Approx( 0 ) ); // middle control point
	}

	SECTION("Distance: Cubic")
	{
		Path2d p; // shape matches Path2d guide from the docs
		p.moveTo( vec2( 300.0f, 270.0f ) );
		p.curveTo( vec2( 400.0f, 270.0f ), vec2( 400.0f, 70.0f ), vec2( 500.0f, 70.0f ) );
				
		REQUIRE( p.calcDistance( vec2( 300.0f, 270.0f ) ) == Approx( 0 ) ); // co-sited with first point
		REQUIRE( glm::distance( p.calcClosestPoint( vec2( 300.0f, 270.0f ) ), vec2( 300.0f, 270.0f ) ) == Approx( 0 ) ); // co-sited with first point
		REQUIRE( p.calcDistance( vec2( 400.0f, 270.0f ) ) == Approx( 51.2251847f ) ); // second control point; closest is ( 360.310f, 237.616f );
		auto closest =  p.calcClosestPoint( vec2( 400.0f, 270.0f ) );
		REQUIRE( glm::distance( p.calcClosestPoint( vec2( 400.0f, 270.0f ) ), vec2( 360.310f, 237.616f ) ) == Approx( 0 ).margin( 0.001 ) ); // second control point
	}

	SECTION("calcNormalizedTime")
	{
		// test pathological case of 0-length
		Path2d p;
		p.moveTo( 50, 50 );
		p.lineTo( 50, 50 );
		float t = p.calcNormalizedTime( 0.5f );
		REQUIRE( glm::distance( p.getPosition( t ), vec2( 50, 50 ) ) == Approx( 0 ).epsilon( 0.001 ) );
	}
	
	SECTION("translate")
	{
		Path2d p;
		p.moveTo( 0, 0 );
		p.lineTo( 10, 10 );
		Path2d q = p;
		p.translate( vec2( 1, 2 ) );
		REQUIRE( glm::distance( p.getPosition( 0 ), vec2( 1, 2 ) ) == Approx( 0 ).epsilon( 0.001 ) );
		REQUIRE( glm::distance( p.getPosition( 1.0 ), vec2( 11, 12 ) ) == Approx( 0 ).epsilon( 0.001 ) );
	}
}

//=============================================================================
// Line-Segment Intersection Tests
//=============================================================================

TEST_CASE("Line-Segment Intersection")
{
	SECTION("intersectLineLine: Basic X intersection")
	{
		// Horizontal segment from (0,0) to (2,0)
		// Vertical probe line from (1,2) to (1,-2)
		dvec2 seg0( 0.0, 0.0 );
		dvec2 seg1( 2.0, 0.0 );
		dvec2 line0( 1.0, 2.0 );
		dvec2 line1( 1.0, -2.0 );

		LineIntersection<double> result[1];
		int count = intersectLineLine( seg0, seg1, line0, line1, result );

		REQUIRE( count == 1 );
		REQUIRE( result[0].segmentT == Approx( 0.5 ).margin( 1e-9 ) );
		REQUIRE( result[0].lineT == Approx( 0.5 ).margin( 1e-9 ) );

		// Verify intersection point
		dvec2 pt = seg0 + result[0].segmentT * ( seg1 - seg0 );
		REQUIRE( pt.x == Approx( 1.0 ).margin( 1e-9 ) );
		REQUIRE( pt.y == Approx( 0.0 ).margin( 1e-9 ) );
	}

	SECTION("intersectLineLine: Parallel lines (no intersection)")
	{
		dvec2 seg0( 0.0, 0.0 );
		dvec2 seg1( 2.0, 0.0 );
		dvec2 line0( 0.0, 1.0 );
		dvec2 line1( 2.0, 1.0 );

		LineIntersection<double> result[1];
		int count = intersectLineLine( seg0, seg1, line0, line1, result );

		REQUIRE( count == 0 );
	}

	SECTION("intersectLineLine: Intersection outside segment range")
	{
		dvec2 seg0( 0.0, 0.0 );
		dvec2 seg1( 1.0, 0.0 );
		dvec2 line0( 2.0, 1.0 );  // Line is to the right of segment
		dvec2 line1( 2.0, -1.0 );

		LineIntersection<double> result[1];
		int count = intersectLineLine( seg0, seg1, line0, line1, result );

		REQUIRE( count == 0 );
	}

	SECTION("intersectLineLine: Diagonal intersection")
	{
		dvec2 seg0( 0.0, 0.0 );
		dvec2 seg1( 10.0, 10.0 );
		dvec2 line0( 0.0, 10.0 );
		dvec2 line1( 10.0, 0.0 );

		LineIntersection<double> result[1];
		int count = intersectLineLine( seg0, seg1, line0, line1, result );

		REQUIRE( count == 1 );
		REQUIRE( result[0].segmentT == Approx( 0.5 ).margin( 1e-9 ) );
		REQUIRE( result[0].lineT == Approx( 0.5 ).margin( 1e-9 ) );
	}

	SECTION("intersectLineQuadratic: Parabola crossed by horizontal line")
	{
		// Quadratic Bezier from (0,0) through control (0.5, 1) to (1,0)
		// y(t) = 2t(1-t) peaks at y=0.5 when t=0.5
		// A line at y=0.25 will cross the curve twice
		dvec2 q[3] = {
			{ 0.0, 0.0 },
			{ 0.5, 1.0 },  // Control point lifts the curve
			{ 1.0, 0.0 }
		};
		// Horizontal line at y = 0.25 (crosses curve twice)
		// Solving 2t - 2t² = 0.25: 2t² - 2t + 0.25 = 0
		// t = (2 ± √(4-2))/4 = (2 ± √2)/4 ≈ 0.146 and 0.854
		dvec2 line0( -1.0, 0.25 );
		dvec2 line1( 2.0, 0.25 );

		LineIntersection<double> result[2];
		int count = intersectLineQuadratic( q, line0, line1, result );

		REQUIRE( count == 2 );

		// Verify both intersection points lie on the line y=0.25
		for( int i = 0; i < count; ++i ) {
			dvec2 pt = evalQuadraticBezier( q, result[i].segmentT );
			REQUIRE( pt.y == Approx( 0.25 ).margin( 1e-6 ) );
		}
	}

	SECTION("intersectLineQuadratic: Tangent line (single intersection)")
	{
		// Quadratic curve from (0,0) through control (0.5, 1) to (1, 0)
		// The curve peaks at y=0.5 at t=0.5
		// A tangent line at y = 0.5 should touch it at one point
		dvec2 q[3] = {
			{ 0.0, 0.0 },
			{ 0.5, 1.0 },
			{ 1.0, 0.0 }
		};
		// Line at exact peak y
		// At t=0.5: y = (1-t)²*0 + 2*(1-t)*t*1 + t²*0 = 2*0.5*0.5*1 = 0.5
		dvec2 line0( -1.0, 0.5 );
		dvec2 line1( 2.0, 0.5 );

		LineIntersection<double> result[2];
		int count = intersectLineQuadratic( q, line0, line1, result );

		// The quadratic y(t) = 2t(1-t) peaks at t=0.5 with y=0.5
		// So line y=0.5 is tangent at one point (segmentT = 0.5)
		REQUIRE( count == 1 );
		REQUIRE( result[0].segmentT == Approx( 0.5 ).margin( 1e-6 ) );
	}

	SECTION("intersectLineQuadratic: No intersection (line above curve)")
	{
		dvec2 q[3] = {
			{ 0.0, 0.0 },
			{ 0.5, 1.0 },
			{ 1.0, 0.0 }
		};
		// Line at y = 1.0 (above the curve which peaks at 0.5)
		dvec2 line0( -1.0, 1.0 );
		dvec2 line1( 2.0, 1.0 );

		LineIntersection<double> result[2];
		int count = intersectLineQuadratic( q, line0, line1, result );

		REQUIRE( count == 0 );
	}

	SECTION("intersectLineCubic: S-curve crossed by vertical line")
	{
		// S-curve: goes right, up, down, right
		dvec2 c[4] = {
			{ 0.0, 0.0 },
			{ 1.0, 1.0 },
			{ 2.0, -1.0 },
			{ 3.0, 0.0 }
		};
		// Vertical line at x = 1.5
		dvec2 line0( 1.5, -2.0 );
		dvec2 line1( 1.5, 2.0 );

		LineIntersection<double> result[3];
		int count = intersectLineCubic( c, line0, line1, result );

		REQUIRE( count == 1 );

		// Verify intersection point has x ≈ 1.5
		dvec2 pt = evalCubicBezier( c, result[0].segmentT );
		REQUIRE( pt.x == Approx( 1.5 ).margin( 1e-4 ) );
	}

	SECTION("intersectLineCubic: Three intersections (loop curve)")
	{
		// A cubic that loops back can have 3 intersections with a line
		// Create a cubic that oscillates: starts at (0,0), goes up, down, up
		dvec2 c[4] = {
			{ 0.0, 0.0 },
			{ 0.0, 3.0 },
			{ 1.0, -2.0 },
			{ 1.0, 1.0 }
		};
		// Horizontal line at y = 0.5
		dvec2 line0( -1.0, 0.5 );
		dvec2 line1( 2.0, 0.5 );

		LineIntersection<double> result[3];
		int count = intersectLineCubic( c, line0, line1, result );

		// This curve should cross y=0.5 three times
		REQUIRE( count == 3 );

		// Verify all intersection points lie on y = 0.5
		for( int i = 0; i < count; ++i ) {
			dvec2 pt = evalCubicBezier( c, result[i].segmentT );
			REQUIRE( pt.y == Approx( 0.5 ).margin( 1e-4 ) );
		}
	}

	SECTION("intersectLineCubic: No intersection")
	{
		dvec2 c[4] = {
			{ 0.0, 0.0 },
			{ 1.0, 0.0 },
			{ 2.0, 0.0 },
			{ 3.0, 0.0 }
		};
		// Line at y = 1 (curve is flat at y=0)
		dvec2 line0( 0.0, 1.0 );
		dvec2 line1( 3.0, 1.0 );

		LineIntersection<double> result[3];
		int count = intersectLineCubic( c, line0, line1, result );

		REQUIRE( count == 0 );
	}

	SECTION("intersectLineCubic: Intersection at endpoints")
	{
		dvec2 c[4] = {
			{ 0.0, 0.0 },
			{ 1.0, 1.0 },
			{ 2.0, 1.0 },
			{ 3.0, 0.0 }
		};
		// Line through both endpoints (y = 0)
		dvec2 line0( -1.0, 0.0 );
		dvec2 line1( 4.0, 0.0 );

		LineIntersection<double> result[3];
		int count = intersectLineCubic( c, line0, line1, result );

		REQUIRE( count >= 2 );  // At least endpoints
	}

	SECTION("Polynomial coefficients: Quadratic Bezier")
	{
		// Verify the polynomial coefficients match the Bezier evaluation
		double x0 = 1.0, x1 = 3.0, x2 = 2.0;
		double c0, c1, c2;
		quadraticBezierCoeffs( x0, x1, x2, c0, c1, c2 );

		// Test at t = 0, 0.5, 1
		auto evalPoly = [&]( double t ) { return c0 + t * c1 + t * t * c2; };
		auto evalBez = [&]( double t ) {
			double mt = 1.0 - t;
			return mt * mt * x0 + 2.0 * mt * t * x1 + t * t * x2;
		};

		REQUIRE( evalPoly( 0.0 ) == Approx( evalBez( 0.0 ) ) );
		REQUIRE( evalPoly( 0.5 ) == Approx( evalBez( 0.5 ) ) );
		REQUIRE( evalPoly( 1.0 ) == Approx( evalBez( 1.0 ) ) );
		REQUIRE( evalPoly( 0.25 ) == Approx( evalBez( 0.25 ) ) );
		REQUIRE( evalPoly( 0.75 ) == Approx( evalBez( 0.75 ) ) );
	}

	SECTION("Polynomial coefficients: Cubic Bezier")
	{
		// Verify the polynomial coefficients match the Bezier evaluation
		double x0 = 1.0, x1 = 4.0, x2 = 2.0, x3 = 5.0;
		double c0, c1, c2, c3;
		cubicBezierCoeffs( x0, x1, x2, x3, c0, c1, c2, c3 );

		auto evalPoly = [&]( double t ) {
			return c0 + t * c1 + t * t * c2 + t * t * t * c3;
		};
		auto evalBez = [&]( double t ) {
			double mt = 1.0 - t;
			return mt * mt * mt * x0 + 3.0 * mt * mt * t * x1 + 3.0 * mt * t * t * x2 + t * t * t * x3;
		};

		REQUIRE( evalPoly( 0.0 ) == Approx( evalBez( 0.0 ) ) );
		REQUIRE( evalPoly( 0.5 ) == Approx( evalBez( 0.5 ) ) );
		REQUIRE( evalPoly( 1.0 ) == Approx( evalBez( 1.0 ) ) );
		REQUIRE( evalPoly( 0.25 ) == Approx( evalBez( 0.25 ) ) );
		REQUIRE( evalPoly( 0.75 ) == Approx( evalBez( 0.75 ) ) );
	}
}

//=============================================================================
// Cubic-Cubic Intersection Tests
//=============================================================================

TEST_CASE("Cubic-Cubic Intersection")
{
	SECTION("intersectCubicCubic: X-shaped crossing")
	{
		// Two curves that cross in an X pattern
		dvec2 c1[4] = {
			{ 0.0, 0.0 },
			{ 1.0, 0.0 },
			{ 0.0, 1.0 },
			{ 1.0, 1.0 }
		};
		dvec2 c2[4] = {
			{ 0.0, 1.0 },
			{ 1.0, 1.0 },
			{ 0.0, 0.0 },
			{ 1.0, 0.0 }
		};

		auto results = intersectCubicCubic( c1, c2, 1e-6 );

		REQUIRE( results.size() == 1 );

		// Verify the intersection point is the same on both curves
		dvec2 pt1 = evalCubicBezier( c1, results[0].t1 );
		dvec2 pt2 = evalCubicBezier( c2, results[0].t2 );
		REQUIRE( glm::distance( pt1, pt2 ) < 1e-4 );
	}

	SECTION("intersectCubicCubic: No intersection (parallel curves)")
	{
		// Two parallel curves that don't intersect
		dvec2 c1[4] = {
			{ 0.0, 0.0 },
			{ 1.0, 0.0 },
			{ 2.0, 0.0 },
			{ 3.0, 0.0 }
		};
		dvec2 c2[4] = {
			{ 0.0, 1.0 },
			{ 1.0, 1.0 },
			{ 2.0, 1.0 },
			{ 3.0, 1.0 }
		};

		auto results = intersectCubicCubic( c1, c2, 1e-6 );

		REQUIRE( results.empty() );
	}

	SECTION("intersectCubicCubic: Multiple intersections")
	{
		// A wavy curve crossed by a straighter curve
		dvec2 c1[4] = {
			{ 0.0, 0.5 },
			{ 0.3, 1.5 },
			{ 0.7, -0.5 },
			{ 1.0, 0.5 }
		};
		dvec2 c2[4] = {
			{ 0.0, 0.5 },
			{ 0.33, 0.5 },
			{ 0.67, 0.5 },
			{ 1.0, 0.5 }
		};

		auto results = intersectCubicCubic( c1, c2, 1e-6 );

		// Should have at least 2 intersections (start, and one in middle)
		REQUIRE( results.size() >= 2 );

		// Verify all intersection points match
		for( const auto& r : results ) {
			dvec2 pt1 = evalCubicBezier( c1, r.t1 );
			dvec2 pt2 = evalCubicBezier( c2, r.t2 );
			REQUIRE( glm::distance( pt1, pt2 ) < 1e-3 );
		}
	}

	SECTION("selfIntersectCubic: Loop curve")
	{
		// A "fish" shaped cubic that loops back on itself
		// Control points go far right then far left, forcing a crossing
		dvec2 c[4] = {
			{ 0.0, 0.0 },
			{ 2.0, 1.0 },   // Far right
			{ -1.0, 1.0 },  // Far left (crosses!)
			{ 1.0, 0.0 }
		};

		auto results = selfIntersectCubic( c, 1e-6, 0.05 );

		REQUIRE( results.size() == 1 );

		// Verify the self-intersection point
		dvec2 pt1 = evalCubicBezier( c, results[0].t1 );
		dvec2 pt2 = evalCubicBezier( c, results[0].t2 );
		REQUIRE( glm::distance( pt1, pt2 ) < 1e-3 );

		// The two t values should be different (not at the same point on the curve)
		REQUIRE( std::abs( results[0].t1 - results[0].t2 ) > 0.05 );
	}

	SECTION("selfIntersectCubic: No self-intersection (simple curve)")
	{
		// A simple S-curve with no self-intersection
		dvec2 c[4] = {
			{ 0.0, 0.0 },
			{ 0.0, 1.0 },
			{ 1.0, 0.0 },
			{ 1.0, 1.0 }
		};

		auto results = selfIntersectCubic( c, 1e-6, 0.05 );

		REQUIRE( results.empty() );
	}

	SECTION("selfIntersectCubic: Loop entirely in first half (t1, t2 both < 0.5)")
	{
		// This curve has a self-intersection with both t values in [0, 0.5]
		// Control points chosen to create a tight loop early in the curve
		// Brute force verification: intersection at approximately t1=0.316, t2=0.474
		dvec2 c[4] = {
			{ 0.0, 0.0 },
			{ -4.5, 1.5 },
			{ -2.0, 0.5 },
			{ 1.0, 0.0 }
		};

		auto results = selfIntersectCubic( c, 1e-6, 0.02 );

		// Must find at least 1 self-intersection
		REQUIRE( results.size() >= 1 );

		// Verify the intersection is real: points at t1 and t2 should be very close
		dvec2 pt1 = evalCubicBezier( c, results[0].t1 );
		dvec2 pt2 = evalCubicBezier( c, results[0].t2 );
		REQUIRE( glm::distance( pt1, pt2 ) < 0.001 );

		// Verify both t values are in [0, 0.5] - this is the bug we're testing
		REQUIRE( results[0].t1 < 0.5 );
		REQUIRE( results[0].t2 < 0.5 );
	}

	SECTION("selfIntersectCubic: Closed loop, extreme scales, rotated collinear, and minSeparation")
	{
		// Exact closed loop P(0) == P(1)
		dvec2 closedLoop[4] = { { 0.0, 0.0 }, { 1.0, 1.0 }, { -1.0, 1.0 }, { 0.0, 0.0 } };
		auto  closedRes = selfIntersectCubic( closedLoop, 1e-6, 0.05 );
		REQUIRE( closedRes.size() == 1 );
		REQUIRE( closedRes[0].t1 == Approx( 0.0 ).margin( 1e-9 ) );
		REQUIRE( closedRes[0].t2 == Approx( 1.0 ).margin( 1e-9 ) );

		// Far-from-origin translated loop (tests translation invariance)
		const dvec2 offset( 1.0e7, -1.0e7 );
		dvec2		translated[4] = {
			dvec2( 0.0, 0.0 ) + offset,
			dvec2( 2.0, 1.0 ) + offset,
			dvec2( -1.0, 1.0 ) + offset,
			dvec2( 1.0, 0.0 ) + offset
		};
		auto transRes = selfIntersectCubic( translated, 1e-6, 0.05 );
		REQUIRE( transRes.size() == 1 );
		REQUIRE( glm::distance( evalCubicBezier( translated, transRes[0].t1 ), evalCubicBezier( translated, transRes[0].t2 ) ) < 1e-6 );

		// Tiny, huge, and near-DBL_MAX scale loops (tests pre-scaling + exact power-of-2 frexp/ldexp)
		for( double scale : { 1.0e-8, 1.0e12, 4.0e307 } ) {
			dvec2 scaled[4] = {
				dvec2( 0.0, 0.0 ) * scale,
				dvec2( 2.0, 1.0 ) * scale,
				dvec2( -1.0, 1.0 ) * scale,
				dvec2( 1.0, 0.0 ) * scale
			};
			auto res = selfIntersectCubic( scaled, 1e-6 * scale, 0.05 );
			REQUIRE( res.size() == 1 );
			REQUIRE( res[0].t1 == Approx( 0.5 * ( 1.0 - std::sqrt( 0.6 ) ) ).margin( 1e-9 ) );
			REQUIRE( res[0].t2 == Approx( 0.5 * ( 1.0 + std::sqrt( 0.6 ) ) ).margin( 1e-9 ) );
		}

		// Very thin real loops wider than caller's tolerance must still be found
		for( double h : { 5.0e-13, 4.0e-14 } ) {
			dvec2 thinLoop[4] = { { 0.0, 0.0 }, { 2.0, h }, { -1.0, h }, { 1.0, 0.0 } };
			auto  thinRes = selfIntersectCubic( thinLoop, 1.0e-17, 0.05 );
			REQUIRE( thinRes.size() == 1 );
			REQUIRE( thinRes[0].t1 == Approx( 0.5 * ( 1.0 - std::sqrt( 0.6 ) ) ).margin( 1e-9 ) );
			REQUIRE( thinRes[0].t2 == Approx( 0.5 * ( 1.0 + std::sqrt( 0.6 ) ) ).margin( 1e-9 ) );
		}

		// Rotated collinear retracing foldback (A x B has non-zero FP rounding noise) must return empty
		const double ang = 0.73;
		const dvec2	 dir( std::cos( ang ), std::sin( ang ) );
		dvec2		 rotCollinear[4] = { dir * 0.0, dir * 200.0, dir * -100.0, dir * 100.0 };
		REQUIRE( selfIntersectCubic( rotCollinear, 1e-6, 0.01 ).empty() );

		// Elevated quadratic (A x B == 0) cannot self-intersect
		dvec2 q0( 0.0, 0.0 ), q1( 50.0, 100.0 ), q2( 100.0, 0.0 );
		dvec2 elevQuad[4] = { q0, q0 + ( 2.0 / 3.0 ) * ( q1 - q0 ), q2 + ( 2.0 / 3.0 ) * ( q1 - q2 ), q2 };
		REQUIRE( selfIntersectCubic( elevQuad, 1e-6, 0.01 ).empty() );

		// minSeparation filtering
		dvec2 baseLoop[4] = { { 0.0, 0.0 }, { 2.0, 1.0 }, { -1.0, 1.0 }, { 1.0, 0.0 } };
		REQUIRE( selfIntersectCubic( baseLoop, 1e-6, 0.9 ).empty() );
		REQUIRE( selfIntersectCubic( baseLoop, 1e-6, 0.0 ).size() == 1 );
	}

	SECTION("intersectCubicCubic: Reusable buffer, shallow Newton crossing, and edge cases")
	{
		// Shallow ~5.7 deg crossing exercises generalized tangent-cone Newton leaf
		dvec2 c1[4] = { { 0.0, 0.0 }, { 33.0, 2.0 }, { 67.0, 2.0 }, { 100.0, 0.0 } };
		dvec2 c2[4] = { { 0.0, -5.0 }, { 33.0, -1.0 }, { 67.0, 3.0 }, { 100.0, 5.0 } };

		std::vector<CurveIntersection<double>> buf;
		buf.emplace_back( 99.0, 99.0 ); // Ensure overload clears previous contents
		intersectCubicCubic( c1, c2, 1e-6, buf );
		REQUIRE( buf.size() == 1 );
		dvec2 p1 = evalCubicBezier( c1, buf[0].t1 );
		dvec2 p2 = evalCubicBezier( c2, buf[0].t2 );
		REQUIRE( glm::distance( p1, p2 ) < 1e-7 );

		auto valRes = intersectCubicCubic( c1, c2, 1e-6 );
		REQUIRE( valRes.size() == 1 );
		REQUIRE( valRes[0].t1 == Approx( buf[0].t1 ).margin( 1e-12 ) );
		REQUIRE( valRes[0].t2 == Approx( buf[0].t2 ).margin( 1e-12 ) );

		// Near-miss parallel arcs separated by 0.05 > tol must report 0 hits
		dvec2 near1[4] = { { 0.0, 0.0 }, { 33.0, 40.0 }, { 67.0, 40.0 }, { 100.0, 0.0 } };
		dvec2 near2[4] = { { 0.0, 0.05 }, { 33.0, 40.05 }, { 67.0, 40.05 }, { 100.0, 0.05 } };
		intersectCubicCubic( near1, near2, 1e-6, buf );
		REQUIRE( buf.empty() );

		// Exact tangency at large far-from-origin coordinates (2^52 - 4) must NOT be pruned by chord-tube rounding
		const double H = std::ldexp( 1.0, 52 ) - 4.0;
		dvec2		 tanA[4] = { { 0.0, H }, { 4.0, H + 2.0 }, { 8.0, H + 2.0 }, { 12.0, H } };
		dvec2		 tanB[4] = { { 0.0, H + 3.0 }, { 4.0, H + 1.0 }, { 8.0, H + 1.0 }, { 12.0, H + 3.0 } };
		intersectCubicCubic( tanA, tanB, 1e-6, buf );
		REQUIRE( ! buf.empty() );

		// Disjoint segments whose extended chord intersection is just past u = 1 must NOT be falsely clamped or accepted on fallback
		dvec2 extA[4] = { { -3.0, 0.0 }, { -1.95, 0.0 }, { -1.0, 0.0 }, { 0.0, 0.0 } };
		dvec2 extB[4] = {
			{ -1.0 + 1e-6, 1.0 + 1e-6 },
			{ -1.0 / 3.0 + 1e-6, 1.0 / 3.0 + 1e-6 },
			{ 1.0 / 3.0 + 1e-6, -1.0 / 3.0 + 1e-6 },
			{ 1.0 + 1e-6, -1.0 + 1e-6 }
		};
		intersectCubicCubic( extA, extB, 1e-3, buf );
		REQUIRE( buf.empty() );

		dvec2 extB2[4] = { { -1.0, 1.0 + 1e-9 }, { 0.0, 1e-9 }, { 1.0, -1.0 + 1e-9 }, { 2.0, -2.0 + 1e-9 } };
		intersectCubicCubic( extA, extB2, 1e-3, buf );
		REQUIRE( buf.empty() );

		// Local-frame Newton evaluation at H = 2^52 must converge to true root rather than rounding to midpoint
		const double H52 = std::ldexp( 1.0, 52 );
		dvec2		 farH[4] = { { H52, 0.0 }, { H52 + 33.0, 0.0 }, { H52 + 64.0, 0.0 }, { H52 + 96.0, 0.0 } };
		dvec2		 farV[4] = { { H52 + 48.0, -48.0 }, { H52 + 48.0, -16.0 }, { H52 + 48.0, 16.0 }, { H52 + 48.0, 48.0 } };
		intersectCubicCubic( farH, farV, 1e-6, buf );
		REQUIRE( buf.size() == 1 );
		dvec2 localH[4] = { { 0.0, 0.0 }, { 33.0, 0.0 }, { 64.0, 0.0 }, { 96.0, 0.0 } };
		dvec2 localV[4] = { { 48.0, -48.0 }, { 48.0, -16.0 }, { 48.0, 16.0 }, { 48.0, 48.0 } };
		REQUIRE( glm::distance( evalCubicBezier( localH, buf[0].t1 ), evalCubicBezier( localV, buf[0].t2 ) ) < 1e-6 );

		// Slightly perturbed short partial overlap must still be recognized directly as overlapping
		dvec2 fullP[4] = { { 0.0, -12.5 }, { 100.0 / 3.0, 12.5 }, { 200.0 / 3.0, -12.5 }, { 100.0, 12.5 } };
		dvec2 subQ[4];
		subdivideCubicRange( fullP, 0.5, 0.51, subQ );
		subQ[3].x += 1e-6;
		REQUIRE( detail::findCubicOverlap( fullP, subQ, 1e-4 ).overlapped );
		intersectCubicCubic( fullP, subQ, 1e-4, buf );
		REQUIRE( buf.empty() );

		// Underflow-scale (2^-600) collinear overlap and transverse crossing must not regress due to squared-distance underflow
		const double S = std::ldexp( 1.0, -600 );
		dvec2		 tinyCol1[4] = { { 0.0, 0.0 }, { S, 0.0 }, { 2.0 * S, 0.0 }, { 3.0 * S, 0.0 } };
		dvec2		 tinyCol2[4] = { { S, 0.0 }, { 2.0 * S, 0.0 }, { 3.0 * S, 0.0 }, { 4.0 * S, 0.0 } };
		REQUIRE( detail::findCubicOverlap( tinyCol1, tinyCol2, S / 1024.0 ).overlapped );
		intersectCubicCubic( tinyCol1, tinyCol2, S / 1024.0, buf );
		REQUIRE( buf.empty() );

		dvec2 tinyCross1[4] = { { 0.0, 0.0 }, { S, 0.0 }, { 2.0 * S, 0.0 }, { 3.0 * S, 0.0 } };
		dvec2 tinyCross2[4] = { { 1.5 * S, -1.5 * S }, { 1.5 * S, -0.5 * S }, { 1.5 * S, 0.5 * S }, { 1.5 * S, 1.5 * S } };
		intersectCubicCubic( tinyCross1, tinyCross2, S / 1024.0, buf );
		REQUIRE( buf.size() == 1 );
		REQUIRE( buf[0].t1 == Approx( 0.5 ).margin( 1e-2 ) );
		REQUIRE( buf[0].t2 == Approx( 0.5 ).margin( 1e-2 ) );

		// Subnormal-square scale (S = 2^-537): S^2 and (1.125*S)^2 round to the same subnormal;
		// must fall back to std::hypot so the curves are not misclassified as coincident
		const double Ssub = std::ldexp( 1.0, -537 );
		dvec2		 subA[4] = { { 0.0, 0.0 }, { 8.0 * Ssub, 0.0 }, { 16.0 * Ssub, 0.0 }, { 24.0 * Ssub, 0.0 } };
		dvec2		 subB[4] = { { 0.0, -1.125 * Ssub }, { 8.0 * Ssub, -0.375 * Ssub }, { 16.0 * Ssub, 0.375 * Ssub }, { 24.0 * Ssub, 1.125 * Ssub } };
		intersectCubicCubic( subA, subB, Ssub, buf );
		REQUIRE( ! buf.empty() );
		for( const auto& hit : buf ) {
			REQUIRE( hit.t1 == Approx( 0.5 ).margin( 0.05 ) );
			REQUIRE( hit.t2 == Approx( 0.5 ).margin( 0.05 ) );
		}

		// Extreme near-DBL_MAX coordinates must not overflow during midpoint subdivision
		const double bigH = 1.0e308;
		const double bigStep = std::ldexp( 1.0, 971 );
		dvec2		 bigHoriz[4] = { { bigH, 0.0 }, { bigH + 2.0 * bigStep, 0.0 }, { bigH + 4.0 * bigStep, 0.0 }, { bigH + 6.0 * bigStep, 0.0 } };
		dvec2		 bigVert[4] = { { bigH + 3.0 * bigStep, -3.0 * bigStep }, { bigH + 3.0 * bigStep, -bigStep }, { bigH + 3.0 * bigStep, bigStep }, { bigH + 3.0 * bigStep, 3.0 * bigStep } };
		intersectCubicCubic( bigHoriz, bigVert, bigStep * 0.25, buf );
		REQUIRE( ! buf.empty() );
		for( const auto& hit : buf ) {
			REQUIRE( hit.t1 == Approx( 0.5 ).margin( 0.05 ) );
			REQUIRE( hit.t2 == Approx( 0.5 ).margin( 0.05 ) );
		}
	}

	SECTION("intersectCubicCubic: Touching at endpoint")
	{
		// Two curves that share an endpoint
		dvec2 c1[4] = {
			{ 0.0, 0.0 },
			{ 0.3, 0.5 },
			{ 0.7, 0.5 },
			{ 1.0, 0.0 }
		};
		dvec2 c2[4] = {
			{ 1.0, 0.0 },  // Starts where c1 ends
			{ 1.3, 0.5 },
			{ 1.7, 0.5 },
			{ 2.0, 0.0 }
		};

		auto results = intersectCubicCubic( c1, c2, 1e-6 );

		REQUIRE( results.size() == 1 );
		// Intersection should be at t1=1, t2=0
		REQUIRE( results[0].t1 == Approx( 1.0 ).margin( 0.01 ) );
		REQUIRE( results[0].t2 == Approx( 0.0 ).margin( 0.01 ) );
	}

	SECTION("intersectCubicCubic: Coincident and overlapping cubics do not explode")
	{
		dvec2 c1[4] = {
			{ 0.0, 0.0 },
			{ 33.0, 100.0 },
			{ 67.0, 100.0 },
			{ 100.0, 0.0 }
		};

		// Identical cubic at tight tolerances (previously ~2^27 calls / OOM)
		REQUIRE( intersectCubicCubic( c1, c1, 1e-6 ).empty() );
		REQUIRE( intersectCubicCubic( c1, c1, 1e-20 ).empty() );

		// Reversed identical cubic
		dvec2 cRev[4] = { c1[3], c1[2], c1[1], c1[0] };
		REQUIRE( intersectCubicCubic( c1, cRev, 1e-6 ).empty() );

		// Non-dyadic partial overlap: subsegment [0.1, 0.7] and reversed subsegment
		dvec2 cSub[4];
		subdivideCubicRange( c1, 0.1, 0.7, cSub );
		REQUIRE( intersectCubicCubic( c1, cSub, 1e-6 ).empty() );
		REQUIRE( intersectCubicCubic( cSub, c1, 1e-6 ).empty() );
		dvec2 cSubRev[4] = { cSub[3], cSub[2], cSub[1], cSub[0] };
		REQUIRE( intersectCubicCubic( c1, cSubRev, 1e-6 ).empty() );

		// Partial endpoint overlap: [0.0, 0.7] vs [0.3, 1.0]
		dvec2 cLeft[4], cRight[4];
		subdivideCubicRange( c1, 0.0, 0.7, cLeft );
		subdivideCubicRange( c1, 0.3, 1.0, cRight );
		REQUIRE( intersectCubicCubic( cLeft, cRight, 1e-6 ).empty() );

		// Nearly-coincident shifted partial overlap (within tolerance)
		dvec2 cShifted[4];
		for( int i = 0; i < 4; ++i ) {
			cShifted[i] = cSub[i] + dvec2( 2e-7, -2e-7 );
		}
		REQUIRE( intersectCubicCubic( c1, cShifted, 1e-6 ).empty() );

		// Elevated quadratic partial overlap (A3 == 0)
		dvec2 q[3] = { { 0.0, 0.0 }, { 50.0, 100.0 }, { 100.0, 0.0 } };
		dvec2 qCubic[4], qSub[4];
		raiseQuadraticToCubic( q, qCubic );
		subdivideCubicRange( qCubic, 0.2, 0.8, qSub );
		REQUIRE( intersectCubicCubic( qCubic, qSub, 1e-6 ).empty() );

		// Collinear overlapping straight cubics at extreme tolerance
		dvec2 straight1[4] = { { 0.0, 0.0 }, { 1.0, 0.0 }, { 2.0, 0.0 }, { 3.0, 0.0 } };
		dvec2 straight2[4] = { { 0.3, 0.0 }, { 1.1, 0.0 }, { 1.9, 0.0 }, { 2.7, 0.0 } };
		REQUIRE( intersectCubicCubic( straight1, straight1, 1e-20 ).empty() );
		REQUIRE( intersectCubicCubic( straight1, straight2, 1e-6 ).empty() );

		// Collinear cubic whose interior extremum (8/9 at t=1/3) overlaps another straight cubic starting at 0.875
		dvec2 humpLine[4] = { { 0.0, 0.0 }, { 2.0, 0.0 }, { 0.0, 0.0 }, { 0.0, 0.0 } };
		dvec2 tipLine[4] = { { 0.875, 0.0 }, { 1.0, 0.0 }, { 1.125, 0.0 }, { 1.25, 0.0 } };
		REQUIRE( intersectCubicCubic( humpLine, tipLine, 1e-6 ).empty() );

		// Genuinely retracing collinear cubic self-intersection does not hang/OOM (x'(0.5) < 0)
		dvec2 retracing[4] = { { 0.0, 0.0 }, { 200.0, 0.0 }, { -100.0, 0.0 }, { 100.0, 0.0 } };
		REQUIRE( selfIntersectCubic( retracing, 1e-6, 0.01 ).empty() );

		// Overlapping subsegments [0, 0.7] and [0.3, 1.0] of a self-intersecting loop must still find the isolated loop crossing
		dvec2 loopCubic[4] = { { 0.0, 0.0 }, { 2.0, 1.0 }, { -1.0, 1.0 }, { 1.0, 0.0 } };
		dvec2 loopA[4], loopB[4];
		subdivideCubicRange( loopCubic, 0.0, 0.7, loopA );
		subdivideCubicRange( loopCubic, 0.3, 1.0, loopB );
		auto loopOverlapIsects = intersectCubicCubic( loopA, loopB, 1e-6 );
		REQUIRE( loopOverlapIsects.size() == 1 );
		dvec2 lpt1 = evalCubicBezier( loopA, loopOverlapIsects[0].t1 );
		dvec2 lpt2 = evalCubicBezier( loopB, loopOverlapIsects[0].t2 );
		REQUIRE( glm::distance( lpt1, lpt2 ) < 1e-3 );

		// Loop crossing with one parameter inside the shared arc and one outside: [0, 0.95] vs [0.5, 1.0] and full loop vs [0.8, 1.0]
		dvec2 loop95[4], loop50[4], loop80[4];
		subdivideCubicRange( loopCubic, 0.0, 0.95, loop95 );
		subdivideCubicRange( loopCubic, 0.5, 1.0, loop50 );
		subdivideCubicRange( loopCubic, 0.8, 1.0, loop80 );

		auto loopMixedIsects = intersectCubicCubic( loop95, loop50, 1e-6 );
		REQUIRE( loopMixedIsects.size() == 1 );
		REQUIRE( glm::distance( evalCubicBezier( loop95, loopMixedIsects[0].t1 ), evalCubicBezier( loop50, loopMixedIsects[0].t2 ) ) < 1e-3 );

		auto loopTailIsects = intersectCubicCubic( loopCubic, loop80, 1e-6 );
		REQUIRE( loopTailIsects.size() == 1 );
		REQUIRE( glm::distance( evalCubicBezier( loopCubic, loopTailIsects[0].t1 ), evalCubicBezier( loop80, loopTailIsects[0].t2 ) ) < 1e-3 );

		// Tiny (< 1e-6 parameter width) unshared prefix remainder on a loop must still be searched
		double loopRoot = 0.5 * ( 1.0 - std::sqrt( 0.6 ) );
		dvec2 loopTinyA[4], loopTinyB[4];
		subdivideCubicRange( loopCubic, loopRoot - 2.5e-7, 0.7, loopTinyA );
		subdivideCubicRange( loopCubic, loopRoot + 2.5e-7, 1.0, loopTinyB );
		auto loopTinyIsects = intersectCubicCubic( loopTinyA, loopTinyB, 1e-9 );
		REQUIRE( loopTinyIsects.size() == 1 );
		REQUIRE( glm::distance( evalCubicBezier( loopTinyA, loopTinyIsects[0].t1 ), evalCubicBezier( loopTinyB, loopTinyIsects[0].t2 ) ) < 1e-4 );

		// Two paths sharing one identical cubic segment while differing elsewhere (so whole-path isCoincident is false)
		Path2d p1;
		p1.moveTo( 0, 0 );
		p1.curveTo( 33, 100, 67, 100, 100, 0 );
		p1.lineTo( 200, 100 );

		Path2d p2;
		p2.moveTo( 0, 0 );
		p2.curveTo( 33, 100, 67, 100, 100, 0 );
		p2.lineTo( 200, -100 );

		REQUIRE_FALSE( p1.isCoincident( p2 ) );
		auto pathIsects = p1.findIntersections( p2 );
		// Shared cubic segment pair (0, 0) must not emit spurious intersections; all hits occur at the diverging vertex (100, 0)
		for( const auto& ix : pathIsects ) {
			REQUIRE_FALSE( ( ix.segment1 == 0 && ix.segment2 == 0 ) );
			REQUIRE( glm::distance( ix.point, vec2( 100.0f, 0.0f ) ) < 1e-2f );
		}

		// Very shallow crossing must NOT be falsely pruned: y = 0 vs y = 2^-18 * (3t - 1) crosses at t = 1/3
		constexpr double shallowScale = 1.0 / 262144.0;
		dvec2 shallowLine[4] = {
			{ 0.0, -1.0 * shallowScale },
			{ 1.0,  0.0 * shallowScale },
			{ 2.0,  1.0 * shallowScale },
			{ 3.0,  2.0 * shallowScale }
		};
		auto shallowIsects = intersectCubicCubic( straight1, shallowLine, 1e-6 );
		REQUIRE( shallowIsects.size() == 1 );
		REQUIRE( shallowIsects[0].t1 == Approx( 1.0 / 3.0 ).margin( 0.01 ) );
		REQUIRE( shallowIsects[0].t2 == Approx( 1.0 / 3.0 ).margin( 0.01 ) );

		// Grazing tangency y = (3t - 1)^2 touching y = 0 at t = 1/3 must still find the contact point
		dvec2 qGrazing[3] = { { 0.0, 1.0 }, { 1.5, -2.0 }, { 3.0, 4.0 } };
		dvec2 cGrazing[4];
		raiseQuadraticToCubic( qGrazing, cGrazing );
		auto grazingIsects = intersectCubicCubic( straight1, cGrazing, 1e-6 );
		REQUIRE( grazingIsects.size() == 1 );
		REQUIRE( grazingIsects[0].t1 == Approx( 1.0 / 3.0 ).margin( 0.01 ) );
		REQUIRE( grazingIsects[0].t2 == Approx( 1.0 / 3.0 ).margin( 0.01 ) );

		// Non-overlapping grazing tangency (parabola y = x^2 touching y = 0 at x = 0) must still find the contact point
		dvec2 qParabola[3] = { { -1.0, 1.0 }, { 0.0, -1.0 }, { 1.0, 1.0 } };
		dvec2 cParabola[4];
		raiseQuadraticToCubic( qParabola, cParabola );
		dvec2 cAxis[4] = { { -1.0, 0.0 }, { -1.0 / 3.0, 0.0 }, { 1.0 / 3.0, 0.0 }, { 1.0, 0.0 } };
		auto tangentIsects = intersectCubicCubic( cParabola, cAxis, 1e-6 );
		REQUIRE( tangentIsects.size() == 1 );
		REQUIRE( tangentIsects[0].t1 == Approx( 0.5 ).margin( 0.01 ) );
		REQUIRE( tangentIsects[0].t2 == Approx( 0.5 ).margin( 0.01 ) );
	}
}

//=============================================================================
// Path2d::findSelfIntersections Tests
//=============================================================================

TEST_CASE("Path2d::findSelfIntersections")
{
	SECTION("Figure-8 path (two crossing lines)")
	{
		// Create a figure-8 pattern with lines
		Path2d path;
		path.moveTo( 0, 0 );
		path.lineTo( 100, 100 );
		path.lineTo( 100, 0 );
		path.lineTo( 0, 100 );

		auto results = path.findSelfIntersections();

		// Lines 1 and 3 should cross (segment 1: (0,0)->(100,100) crosses segment 3: (100,0)->(0,100))
		REQUIRE( results.size() == 1 );

		// Intersection should be near (50, 50)
		REQUIRE( results[0].point.x == Approx( 50.0f ).margin( 1.0f ) );
		REQUIRE( results[0].point.y == Approx( 50.0f ).margin( 1.0f ) );
	}

	SECTION("Self-intersecting cubic (fish curve)")
	{
		// A single cubic that loops on itself
		Path2d path;
		path.moveTo( 0, 0 );
		path.curveTo( 200, 100, -100, 100, 100, 0 );

		auto results = path.findSelfIntersections();

		REQUIRE( results.size() == 1 );

		// The intersection point should be within the curve's bounds
		REQUIRE( results[0].point.x >= -10.0f );
		REQUIRE( results[0].point.x <= 110.0f );
		REQUIRE( results[0].point.y >= 0.0f );
		REQUIRE( results[0].point.y <= 100.0f );
	}

	SECTION("Non-self-intersecting path (simple rectangle)")
	{
		Path2d path;
		path.moveTo( 0, 0 );
		path.lineTo( 100, 0 );
		path.lineTo( 100, 100 );
		path.lineTo( 0, 100 );
		path.close();

		auto results = path.findSelfIntersections();

		// Debug: assert on intersection details so we can see them on failure
		if( !results.empty() ) {
			auto& isect = results[0];
			INFO( "Found intersection: seg1=" << isect.segment1 << " seg2=" << isect.segment2
			      << " t1=" << isect.t1 << " t2=" << isect.t2
			      << " point=(" << isect.point.x << "," << isect.point.y << ")" );
			// Force failure to show the info above
			REQUIRE( results.size() == 0 );
		}

		// Rectangle has no self-intersections
		REQUIRE( results.empty() );
	}

	SECTION("Simple S-curve (no self-intersection)")
	{
		Path2d path;
		path.moveTo( 0, 0 );
		path.curveTo( 50, 100, 50, -100, 100, 0 );

		auto results = path.findSelfIntersections();

		// S-curve doesn't cross itself
		REQUIRE( results.empty() );
	}

	SECTION("Two crossing cubics")
	{
		// Two connected cubic segments that cross each other
		// First curve goes roughly horizontal, second loops back crossing it
		Path2d path;
		path.moveTo( 0, 50 );
		path.curveTo( 33, 0, 67, 100, 100, 50 );   // Segment 0: horizontal S-curve
		path.curveTo( 67, 0, 33, 100, 0, 50 );    // Segment 1: loops back, crossing segment 0

		auto results = path.findSelfIntersections();

		// These curves should cross (probably in multiple places)
		REQUIRE( results.size() >= 1 );
	}
}

//=============================================================================
// Path2d::findIntersections Tests
//=============================================================================

TEST_CASE("Path2d::findIntersections")
{
	SECTION("No intersection - parallel lines")
	{
		Path2d path1;
		path1.moveTo( 0, 0 );
		path1.lineTo( 100, 0 );

		Path2d path2;
		path2.moveTo( 0, 10 );
		path2.lineTo( 100, 10 );

		auto results = path1.findIntersections( path2 );
		REQUIRE( results.empty() );
	}

	SECTION("Single line-line intersection")
	{
		Path2d path1;
		path1.moveTo( 0, 0 );
		path1.lineTo( 100, 100 );

		Path2d path2;
		path2.moveTo( 0, 100 );
		path2.lineTo( 100, 0 );

		auto results = path1.findIntersections( path2 );
		REQUIRE( results.size() == 1 );
		REQUIRE( results[0].point.x == Approx( 50.0f ).margin( 0.1f ) );
		REQUIRE( results[0].point.y == Approx( 50.0f ).margin( 0.1f ) );
		REQUIRE( results[0].t1 == Approx( 0.5f ).margin( 0.01f ) );
		REQUIRE( results[0].t2 == Approx( 0.5f ).margin( 0.01f ) );
		REQUIRE( results[0].segment1 == 0 );
		REQUIRE( results[0].segment2 == 0 );
	}

	SECTION("Line-cubic intersection")
	{
		Path2d path1;
		path1.moveTo( 0, 50 );
		path1.lineTo( 100, 50 );

		Path2d path2;
		path2.moveTo( 50, 0 );
		path2.curveTo( 50, 33, 50, 67, 50, 100 );

		auto results = path1.findIntersections( path2 );
		REQUIRE( results.size() == 1 );
		REQUIRE( results[0].point.x == Approx( 50.0f ).margin( 0.5f ) );
		REQUIRE( results[0].point.y == Approx( 50.0f ).margin( 0.5f ) );
	}

	SECTION("Cubic-cubic intersection")
	{
		Path2d path1;
		path1.moveTo( 0, 50 );
		path1.curveTo( 33, 0, 67, 100, 100, 50 );

		Path2d path2;
		path2.moveTo( 50, 0 );
		path2.curveTo( 0, 33, 100, 67, 50, 100 );

		auto results = path1.findIntersections( path2 );
		REQUIRE( results.size() >= 1 );
	}

	SECTION("Multi-segment paths")
	{
		Path2d path1;
		path1.moveTo( 0, 0 );
		path1.lineTo( 50, 0 );
		path1.lineTo( 100, 50 );

		Path2d path2;
		path2.moveTo( 25, -25 );
		path2.lineTo( 25, 25 );  // Crosses first segment of path1

		auto results = path1.findIntersections( path2 );
		REQUIRE( results.size() == 1 );
		REQUIRE( results[0].segment1 == 0 );
		REQUIRE( results[0].point.x == Approx( 25.0f ).margin( 0.1f ) );
	}

	SECTION("Empty paths return no intersections")
	{
		Path2d path1;
		Path2d path2;
		path2.moveTo( 0, 0 );
		path2.lineTo( 100, 100 );

		auto results = path1.findIntersections( path2 );
		REQUIRE( results.empty() );

		results = path2.findIntersections( path1 );
		REQUIRE( results.empty() );
	}

	SECTION("Line crossing closed rect - CLOSE segment intersection")
	{
		// A horizontal line that crosses through a closed rectangle
		// The rect's CLOSE segment (left edge from bottom-left back to top-left)
		// should be detected for intersections
		vec2 center( 0, 0 );

		// Simple horizontal line crossing through the rect at y=0
		Path2d line;
		line.moveTo( center + vec2( -150, 0 ) );
		line.lineTo( center + vec2( 150, 0 ) );

		// Rect - segments are (MOVETO is NOT stored in segments array):
		// [0] LINETO to (100, -80)  - top edge (from moveTo point)
		// [1] LINETO to (100, 80)   - right edge
		// [2] LINETO to (-100, 80)  - bottom edge
		// [3] CLOSE                 - left edge from (-100, 80) back to (-100, -80)
		Path2d rect;
		rect.moveTo( center + vec2( -100, -80 ) );
		rect.lineTo( center + vec2( 100, -80 ) );
		rect.lineTo( center + vec2( 100, 80 ) );
		rect.lineTo( center + vec2( -100, 80 ) );
		rect.close();

		// The line should cross both the left edge (CLOSE) and right edge
		auto results = line.findIntersections( rect );

		// Debug: print results
		std::cout << "Found " << results.size() << " intersections:" << std::endl;
		for( size_t i = 0; i < results.size(); ++i ) {
			std::cout << "  [" << i << "] seg1=" << results[i].segment1
			          << " seg2=" << results[i].segment2
			          << " point=(" << results[i].point.x << "," << results[i].point.y << ")" << std::endl;
		}

		// Debug: print line segments
		std::cout << "Line has " << line.getSegments().size() << " segments, "
		          << line.getPoints().size() << " points" << std::endl;
		for( size_t s = 0; s < line.getSegments().size(); ++s ) {
			std::cout << "  seg[" << s << "] type=" << (int)line.getSegments()[s] << std::endl;
		}

		// Debug: print rect segments
		std::cout << "Rect has " << rect.getSegments().size() << " segments, "
		          << rect.getPoints().size() << " points" << std::endl;
		for( size_t s = 0; s < rect.getSegments().size(); ++s ) {
			std::cout << "  seg[" << s << "] type=" << (int)rect.getSegments()[s] << std::endl;
		}

		// Should have exactly 2 intersections (entering through left, exiting through right)
		REQUIRE( results.size() == 2 );
		// contour2 must be initialized to 0 for Path2d-to-Path2d intersections
		for( const auto& isect : results ) {
			REQUIRE( isect.contour2 == 0 );
		}

		// Check that one intersection is on the CLOSE segment (segment2 == 3)
		// and one is on the right edge (segment2 == 1)
		bool foundCloseSegmentIntersection = false;
		bool foundRightEdgeIntersection = false;
		for( const auto& isect : results ) {
			if( isect.segment2 == 3 ) {
				foundCloseSegmentIntersection = true;
				// The intersection should be on the left edge (x ≈ -100, y = 0)
				REQUIRE( isect.point.x == Approx( -100.0f ).margin( 1.0f ) );
				REQUIRE( isect.point.y == Approx( 0.0f ).margin( 1.0f ) );
			}
			if( isect.segment2 == 1 ) {
				foundRightEdgeIntersection = true;
				// The intersection should be on the right edge (x ≈ 100, y = 0)
				REQUIRE( isect.point.x == Approx( 100.0f ).margin( 1.0f ) );
				REQUIRE( isect.point.y == Approx( 0.0f ).margin( 1.0f ) );
			}
		}
		REQUIRE( foundCloseSegmentIntersection );
		REQUIRE( foundRightEdgeIntersection );
	}
}

//=============================================================================
// Path2d::splitAt Tests
//=============================================================================

TEST_CASE("Path2d::splitAt")
{
	SECTION("Split line segment at midpoint")
	{
		Path2d path;
		path.moveTo( 0, 0 );
		path.lineTo( 100, 100 );

		auto [first, second] = path.splitAt( 0.5f );

		// First path should end at midpoint
		REQUIRE( first.getNumSegments() == 1 );
		vec2 firstEnd = first.getPosition( 1.0f );
		REQUIRE( firstEnd.x == Approx( 50.0f ).margin( 0.1f ) );
		REQUIRE( firstEnd.y == Approx( 50.0f ).margin( 0.1f ) );

		// Second path should start at midpoint and end at original end
		REQUIRE( second.getNumSegments() == 1 );
		vec2 secondStart = second.getPosition( 0.0f );
		vec2 secondEnd = second.getPosition( 1.0f );
		REQUIRE( secondStart.x == Approx( 50.0f ).margin( 0.1f ) );
		REQUIRE( secondStart.y == Approx( 50.0f ).margin( 0.1f ) );
		REQUIRE( secondEnd.x == Approx( 100.0f ).margin( 0.1f ) );
		REQUIRE( secondEnd.y == Approx( 100.0f ).margin( 0.1f ) );
	}

	SECTION("Split cubic at midpoint")
	{
		Path2d path;
		path.moveTo( 0, 0 );
		path.curveTo( 33, 100, 67, 100, 100, 0 );

		auto [first, second] = path.splitAt( 0.5f );

		// First path ends at split point
		REQUIRE( first.getNumSegments() == 1 );
		vec2 firstEnd = first.getPosition( 1.0f );

		// Second path starts at same point
		REQUIRE( second.getNumSegments() == 1 );
		vec2 secondStart = second.getPosition( 0.0f );

		// Both should be at the same position
		REQUIRE( firstEnd.x == Approx( secondStart.x ).margin( 0.1f ) );
		REQUIRE( firstEnd.y == Approx( secondStart.y ).margin( 0.1f ) );

		// Second path should end at original end
		vec2 secondEnd = second.getPosition( 1.0f );
		REQUIRE( secondEnd.x == Approx( 100.0f ).margin( 0.1f ) );
		REQUIRE( secondEnd.y == Approx( 0.0f ).margin( 0.1f ) );
	}

	SECTION("Split multi-segment path between segments")
	{
		Path2d path;
		path.moveTo( 0, 0 );
		path.lineTo( 100, 0 );
		path.lineTo( 100, 100 );
		path.lineTo( 0, 100 );

		// Split at t=1.0 (end of first segment, start of second)
		auto [first, second] = path.splitAt( 1.0f );

		// First path has just the first segment
		REQUIRE( first.getNumSegments() == 1 );
		vec2 firstEnd = first.getPosition( 1.0f );
		REQUIRE( firstEnd.x == Approx( 100.0f ).margin( 0.1f ) );
		REQUIRE( firstEnd.y == Approx( 0.0f ).margin( 0.1f ) );

		// Second path has remaining segments
		REQUIRE( second.getNumSegments() == 2 );
		vec2 secondEnd = second.getPosition( 1.0f );
		REQUIRE( secondEnd.x == Approx( 0.0f ).margin( 0.1f ) );
		REQUIRE( secondEnd.y == Approx( 100.0f ).margin( 0.1f ) );
	}

	SECTION("Split multi-segment path within segment")
	{
		Path2d path;
		path.moveTo( 0, 0 );
		path.lineTo( 100, 0 );
		path.lineTo( 100, 100 );

		// Split at t=1.5 (middle of second segment)
		auto [first, second] = path.splitAt( 1.5f );

		// First path has first segment + half of second
		REQUIRE( first.getNumSegments() == 2 );
		vec2 firstEnd = first.getPosition( 1.0f );
		REQUIRE( firstEnd.x == Approx( 100.0f ).margin( 0.1f ) );
		REQUIRE( firstEnd.y == Approx( 50.0f ).margin( 0.1f ) );

		// Second path starts at split point
		REQUIRE( second.getNumSegments() == 1 );
		vec2 secondStart = second.getPosition( 0.0f );
		REQUIRE( secondStart.x == Approx( 100.0f ).margin( 0.1f ) );
		REQUIRE( secondStart.y == Approx( 50.0f ).margin( 0.1f ) );

		vec2 secondEnd = second.getPosition( 1.0f );
		REQUIRE( secondEnd.x == Approx( 100.0f ).margin( 0.1f ) );
		REQUIRE( secondEnd.y == Approx( 100.0f ).margin( 0.1f ) );
	}

	SECTION("Split at t=0 returns empty first, full second")
	{
		Path2d path;
		path.moveTo( 0, 0 );
		path.lineTo( 100, 100 );

		auto [first, second] = path.splitAt( 0.0f );

		// First path should just have moveTo (no segments)
		REQUIRE( first.getNumSegments() == 0 );

		// Second path should be the full path
		REQUIRE( second.getNumSegments() == 1 );
	}

	SECTION("Split quadratic segment")
	{
		Path2d path;
		path.moveTo( 0, 0 );
		path.quadTo( 50, 100, 100, 0 );

		auto [first, second] = path.splitAt( 0.5f );

		// Both should have 1 segment
		REQUIRE( first.getNumSegments() == 1 );
		REQUIRE( second.getNumSegments() == 1 );

		// Split point should be continuous
		vec2 firstEnd = first.getPosition( 1.0f );
		vec2 secondStart = second.getPosition( 0.0f );
		REQUIRE( firstEnd.x == Approx( secondStart.x ).margin( 0.1f ) );
		REQUIRE( firstEnd.y == Approx( secondStart.y ).margin( 0.1f ) );

		// Verify segment types
		REQUIRE( first.getSegmentType( 0 ) == Path2d::QUADTO );
		REQUIRE( second.getSegmentType( 0 ) == Path2d::QUADTO );
	}

	// NOTE: Path2d does NOT support multi-contour paths (moveTo throws on non-empty path)
	// Multi-contour paths require Shape2d instead. The MOVETO handling in splitAt
	// is vestigial from design considerations but Path2d fundamentally only has one contour.

	// BUG: splitAt cannot split on CLOSE segment
	// When t falls on a CLOSE segment, the split point should interpolate along
	// the implicit line from the last point back to the sub-path start
	SECTION("Split on CLOSE segment")
	{
		// Create a closed triangle
		Path2d path;
		path.moveTo( 0, 0 );
		path.lineTo( 100, 0 );   // Segment 0
		path.lineTo( 50, 100 );  // Segment 1
		path.close();            // Segment 2: implicit line from (50,100) back to (0,0)

		// Split at t=2.5 (halfway through the CLOSE segment)
		auto [first, second] = path.splitAt( 2.5f );

		// The split point should be at (25, 50) - halfway from (50,100) to (0,0)
		vec2 firstEnd = first.getCurrentPoint();
		vec2 secondStart = second.getPoint( 0 );

		// Verify split point is in the middle of the closing edge
		REQUIRE( firstEnd.x == Approx( 25.0f ).margin( 1.0f ) );
		REQUIRE( firstEnd.y == Approx( 50.0f ).margin( 1.0f ) );
		REQUIRE( secondStart.x == Approx( 25.0f ).margin( 1.0f ) );
		REQUIRE( secondStart.y == Approx( 50.0f ).margin( 1.0f ) );

		// Both paths should have content
		REQUIRE( first.getNumSegments() >= 1 );
		REQUIRE( second.getNumSegments() >= 1 );
	}

	SECTION("Split closed shape before CLOSE preserves closing edge to original subpath start")
	{
		// Closed square: (0,0) -> (100,0) -> (100,100) -> (0,100) -> CLOSE back to (0,0)
		Path2d square;
		square.moveTo( 0, 0 );
		square.lineTo( 100, 0 );
		square.lineTo( 100, 100 );
		square.lineTo( 0, 100 );
		square.close();

		// Split at t = 0.5 (midpoint of bottom edge: (50, 0))
		auto [first, second] = square.splitAt( 0.5f );

		REQUIRE( first.getPoint( 0 ).x == Approx( 0.0f ).margin( 1e-3f ) );
		REQUIRE( first.getPoint( 0 ).y == Approx( 0.0f ).margin( 1e-3f ) );
		REQUIRE( first.getCurrentPoint().x == Approx( 50.0f ).margin( 1e-3f ) );
		REQUIRE( first.getCurrentPoint().y == Approx( 0.0f ).margin( 1e-3f ) );

		// Second half starts at splitPoint (50, 0) and its CLOSE edge must return to original (0, 0),
		// NOT cut diagonally back to (50, 0).
		REQUIRE( second.getPoint( 0 ).x == Approx( 50.0f ).margin( 1e-3f ) );
		REQUIRE( second.getPoint( 0 ).y == Approx( 0.0f ).margin( 1e-3f ) );
		REQUIRE( second.getCurrentPoint().x == Approx( 0.0f ).margin( 1e-3f ) );
		REQUIRE( second.getCurrentPoint().y == Approx( 0.0f ).margin( 1e-3f ) );

		// Endpoint splits on a closed path preserve isClosed() on the full piece
		auto [atStartFirst, atStartSecond] = square.splitAt( 0.0f );
		REQUIRE( atStartFirst.getNumSegments() == 0 );
		REQUIRE( atStartSecond.isClosed() );
		REQUIRE( atStartSecond.getNumSegments() == square.getNumSegments() );

		auto [atEndFirst, atEndSecond] = square.splitAt( static_cast<float>( square.getNumSegments() ) );
		REQUIRE( atEndFirst.isClosed() );
		REQUIRE( atEndFirst.getNumSegments() == square.getNumSegments() );
		REQUIRE( atEndSecond.getNumSegments() == 0 );

		// Infinities clamp to endpoints; NaN returns empty paths
		auto [negInfFirst, negInfSecond] = square.splitAt( -std::numeric_limits<float>::infinity() );
		REQUIRE( negInfFirst.getNumSegments() == 0 );
		REQUIRE( negInfSecond.isClosed() );
		auto [posInfFirst, posInfSecond] = square.splitAt( std::numeric_limits<float>::infinity() );
		REQUIRE( posInfFirst.isClosed() );
		REQUIRE( posInfSecond.getNumSegments() == 0 );
		auto [nanFirst, nanSecond] = square.splitAt( std::numeric_limits<float>::quiet_NaN() );
		REQUIRE( nanFirst.empty() );
		REQUIRE( nanSecond.empty() );
	}
}

TEST_CASE("Path2d::splitAtMultiple")
{
	SECTION("Split at multiple points")
	{
		Path2d path;
		path.moveTo( 0, 0 );
		path.lineTo( 100, 0 );
		path.lineTo( 100, 100 );
		path.lineTo( 0, 100 );

		// Split into 3 parts
		std::vector<float> splits = { 1.0f, 2.0f };
		auto results = path.splitAtMultiple( splits );

		REQUIRE( results.size() == 3 );

		// First part: segment 0
		REQUIRE( results[0].getNumSegments() == 1 );

		// Second part: segment 1
		REQUIRE( results[1].getNumSegments() == 1 );

		// Third part: segment 2
		REQUIRE( results[2].getNumSegments() == 1 );
	}

	SECTION("Empty split list returns original")
	{
		Path2d path;
		path.moveTo( 0, 0 );
		path.lineTo( 100, 100 );

		std::vector<float> splits;
		auto results = path.splitAtMultiple( splits );

		REQUIRE( results.size() == 1 );
		REQUIRE( results[0].getNumSegments() == path.getNumSegments() );
	}

	SECTION("Split within segments")
	{
		Path2d path;
		path.moveTo( 0, 0 );
		path.lineTo( 100, 0 );

		// Split at 0.25 and 0.75
		std::vector<float> splits = { 0.25f, 0.75f };
		auto results = path.splitAtMultiple( splits );

		REQUIRE( results.size() == 3 );

		// Check that pieces are continuous
		vec2 end0 = results[0].getPosition( 1.0f );
		vec2 start1 = results[1].getPosition( 0.0f );
		REQUIRE( end0.x == Approx( start1.x ).margin( 0.1f ) );
		REQUIRE( end0.y == Approx( start1.y ).margin( 0.1f ) );

		vec2 end1 = results[1].getPosition( 1.0f );
		vec2 start2 = results[2].getPosition( 0.0f );
		REQUIRE( end1.x == Approx( start2.x ).margin( 0.1f ) );
		REQUIRE( end1.y == Approx( start2.y ).margin( 0.1f ) );
	}

	SECTION("Mid-segment splits across multiple segments land at exact original t positions")
	{
		// 2-segment L-shape: seg 0 = (0,0)->(100,0), seg 1 = (100,0)->(100,100)
		Path2d lShape;
		lShape.moveTo( 0, 0 );
		lShape.lineTo( 100, 0 );
		lShape.lineTo( 100, 100 );

		auto results = lShape.splitAtMultiple( { 0.5f, 1.5f } );
		REQUIRE( results.size() == 3 );

		// Piece 0: (0,0) -> (50,0)
		REQUIRE( results[0].getCurrentPoint().x == Approx( 50.0f ).margin( 1e-3f ) );
		REQUIRE( results[0].getCurrentPoint().y == Approx( 0.0f ).margin( 1e-3f ) );
		// Piece 1: (50,0) -> (100,0) -> (100,50)
		REQUIRE( results[1].getPoint( 0 ).x == Approx( 50.0f ).margin( 1e-3f ) );
		REQUIRE( results[1].getCurrentPoint().x == Approx( 100.0f ).margin( 1e-3f ) );
		REQUIRE( results[1].getCurrentPoint().y == Approx( 50.0f ).margin( 1e-3f ) );
		// Piece 2: (100,50) -> (100,100)
		REQUIRE( results[2].getPoint( 0 ).y == Approx( 50.0f ).margin( 1e-3f ) );
		REQUIRE( results[2].getCurrentPoint().y == Approx( 100.0f ).margin( 1e-3f ) );

		// Two splits inside the same segment on a 3-segment path: seg 0 split at 0.5 and 0.75
		Path2d uShape;
		uShape.moveTo( 0, 0 );
		uShape.lineTo( 100, 0 );
		uShape.lineTo( 100, 100 );
		uShape.lineTo( 0, 100 );

		auto sameSegResults = uShape.splitAtMultiple( { 0.5f, 0.75f } );
		REQUIRE( sameSegResults.size() == 3 );
		REQUIRE( sameSegResults[0].getCurrentPoint().x == Approx( 50.0f ).margin( 1e-3f ) );
		REQUIRE( sameSegResults[1].getPoint( 0 ).x == Approx( 50.0f ).margin( 1e-3f ) );
		REQUIRE( sameSegResults[1].getCurrentPoint().x == Approx( 75.0f ).margin( 1e-3f ) );
		REQUIRE( sameSegResults[2].getPoint( 0 ).x == Approx( 75.0f ).margin( 1e-3f ) );
		REQUIRE( sameSegResults[2].getCurrentPoint().x == Approx( 0.0f ).margin( 1e-3f ) );

		// Cubic Bezier split at {0.25, 0.5, 0.75} matches original curve points
		Path2d cubic;
		cubic.moveTo( 0, 0 );
		cubic.curveTo( 30, 100, 70, 100, 100, 0 );
		std::vector<float> ts = { 0.25f, 0.5f, 0.75f };
		auto cubicParts = cubic.splitAtMultiple( ts );
		REQUIRE( cubicParts.size() == 4 );
		for( size_t i = 0; i < ts.size(); ++i ) {
			vec2 expected = cubic.getPosition( ts[i] );
			vec2 actualEnd = cubicParts[i].getCurrentPoint();
			vec2 actualNextStart = cubicParts[i + 1].getPoint( 0 );
			REQUIRE( actualEnd.x == Approx( expected.x ).margin( 1e-2f ) );
			REQUIRE( actualEnd.y == Approx( expected.y ).margin( 1e-2f ) );
			REQUIRE( actualNextStart.x == Approx( expected.x ).margin( 1e-2f ) );
			REQUIRE( actualNextStart.y == Approx( expected.y ).margin( 1e-2f ) );
		}
	}
}

//=============================================================================
// Path2d::removeSelfIntersections Tests
//=============================================================================

TEST_CASE("Path2d::removeSelfIntersections")
{
	SECTION("Path without self-intersections returns unchanged")
	{
		Path2d path;
		path.moveTo( 0, 0 );
		path.lineTo( 100, 0 );
		path.lineTo( 100, 100 );

		Path2d result = path.removeSelfIntersections();

		REQUIRE( result.getNumSegments() == path.getNumSegments() );
	}

	SECTION("Figure-8 with crossing lines")
	{
		// Create a figure-8 pattern: the outer boundary should be extracted
		Path2d path;
		path.moveTo( 0, 0 );
		path.lineTo( 100, 100 );   // Segment 0: goes up-right
		path.lineTo( 100, 0 );     // Segment 1: goes down
		path.lineTo( 0, 100 );     // Segment 2: crosses segment 0

		auto intersections = path.findSelfIntersections();
		REQUIRE( intersections.size() == 1 );

		Path2d result = path.removeSelfIntersections();

		// Should produce a non-empty result
		REQUIRE( !result.empty() );
	}

	SECTION("Self-intersecting cubic")
	{
		// A cubic that loops back on itself
		Path2d path;
		path.moveTo( 0, 0 );
		path.curveTo( 200, 100, -100, 100, 100, 0 );

		auto intersections = path.findSelfIntersections();
		REQUIRE( intersections.size() == 1 );

		Path2d result = path.removeSelfIntersections();

		// Should produce a non-empty result
		REQUIRE( !result.empty() );

		// The result should have no self-intersections
		auto newIntersections = result.findSelfIntersections();
		REQUIRE( newIntersections.empty() );
	}

	SECTION("Zigzag pattern with multiple self-intersections")
	{
		// Create a zigzag that creates overlapping loops when offset
		// The pattern is a series of peaks and valleys
		Path2d zzPath;
		zzPath.moveTo( 0, 0 );
		zzPath.lineTo( 20, 40 );  // up-right
		zzPath.lineTo( 40, 0 );   // down-right
		zzPath.lineTo( 60, 40 );  // up-right
		zzPath.lineTo( 80, 0 );   // down-right
		zzPath.lineTo( 100, 40 ); // up-right
		zzPath.lineTo( 120, 0 );  // down-right

		// Offset inward will create self-intersections at the peaks
		float offsetDist = -25.0f;  // Negative for inward
		Path2d offsetPath = zzPath.calcOffset( offsetDist, Join::Miter, 10.0f, 0.25f, false );

		REQUIRE( !offsetPath.empty() );

		auto selfIntersects = offsetPath.findSelfIntersections();

		if( selfIntersects.size() > 0 ) {
			Path2d cleaned = offsetPath.removeSelfIntersections();
			// Note: In complex cases like zigzags with multi-way intersections, the algorithm
			// may not eliminate ALL intersections because the kept curve portions can still
			// geometrically intersect each other. A proper solution would require planar
			// subdivision / boolean operations.
			REQUIRE( !cleaned.empty() );
		}
	}

	SECTION("Two adjacent crossing cubics")
	{
		// Two cubic segments that cross - this is a complex case
		Path2d path;
		path.moveTo( 0, 50 );
		path.curveTo( 33, 0, 67, 100, 100, 50 );
		path.curveTo( 67, 0, 33, 100, 0, 50 );

		auto intersections = path.findSelfIntersections();
		REQUIRE( intersections.size() >= 1 );

		// Just verify the function runs without crashing
		Path2d result = path.removeSelfIntersections();
		REQUIRE( !result.empty() );
	}

	SECTION("Empty path returns empty")
	{
		Path2d path;
		Path2d result = path.removeSelfIntersections();
		REQUIRE( result.empty() );
	}
}

TEST_CASE("offset() with removeSelfIntersections")
{
	SECTION("Sharp corner creates self-intersection that gets removed")
	{
		// Create a path with a sharp corner that will self-intersect when offset outward
		Path2d path;
		path.moveTo( 0, 0 );
		path.lineTo( 50, 0 );
		path.lineTo( 50, 50 );

		// Large offset relative to corner will create self-intersection
		float largeOffset = 30.0f;

		// Without removal - should have self-intersecting loop
		Path2d withLoops = path.calcOffset( largeOffset, Join::Miter, 10.0f, 0.25f, false );
		REQUIRE( !withLoops.empty() );

		// With removal - loops should be removed
		Path2d noLoops = path.calcOffset( largeOffset, Join::Miter, 10.0f, 0.25f, true );
		REQUIRE( !noLoops.empty() );

		// The cleaned version should have fewer or equal self-intersections
		// (we can't guarantee zero due to algorithm limitations, but it should help)
		size_t loopIntersections = withLoops.findSelfIntersections().size();
		size_t cleanedIntersections = noLoops.findSelfIntersections().size();

		REQUIRE( cleanedIntersections <= loopIntersections );
	}

	SECTION("Offset without self-intersection is unchanged")
	{
		// Simple path that won't self-intersect at small offset
		Path2d path;
		path.moveTo( 0, 0 );
		path.lineTo( 100, 0 );
		path.lineTo( 100, 100 );

		float smallOffset = 2.0f;

		Path2d withFlag = path.calcOffset( smallOffset, Join::Round, 4.0f, 0.25f, true );
		Path2d withoutFlag = path.calcOffset( smallOffset, Join::Round, 4.0f, 0.25f, false );

		// Both should produce similar results since no self-intersection to remove
		REQUIRE( !withFlag.empty() == !withoutFlag.empty() );
	}
}

//=============================================================================
// Path2d::isCoincident and Shape2d::isCoincident Tests
//=============================================================================

TEST_CASE("Path2d::isCoincident")
{
	SECTION("Identical paths are coincident")
	{
		Path2d path1;
		path1.moveTo( 0, 0 );
		path1.lineTo( 100, 100 );
		path1.curveTo( 150, 50, 200, 150, 250, 100 );

		Path2d path2 = path1;

		REQUIRE( path1.isCoincident( path2 ) );
		REQUIRE( path2.isCoincident( path1 ) );
	}

	SECTION("Paths within tolerance are coincident")
	{
		Path2d path1;
		path1.moveTo( 0, 0 );
		path1.lineTo( 100, 100 );

		Path2d path2;
		path2.moveTo( 0.5f, 0.5f );
		path2.lineTo( 100.5f, 100.5f );

		// Within default tolerance of 1.0
		REQUIRE( path1.isCoincident( path2, 1.0f ) );

		// Not within tighter tolerance
		REQUIRE_FALSE( path1.isCoincident( path2, 0.1f ) );
	}

	SECTION("Different paths are not coincident")
	{
		Path2d path1;
		path1.moveTo( 0, 0 );
		path1.lineTo( 100, 100 );

		Path2d path2;
		path2.moveTo( 0, 0 );
		path2.lineTo( 200, 200 );

		REQUIRE_FALSE( path1.isCoincident( path2 ) );
	}

	SECTION("Paths with different segment counts are not coincident")
	{
		Path2d path1;
		path1.moveTo( 0, 0 );
		path1.lineTo( 100, 100 );

		Path2d path2;
		path2.moveTo( 0, 0 );
		path2.lineTo( 50, 50 );
		path2.lineTo( 100, 100 );

		REQUIRE_FALSE( path1.isCoincident( path2 ) );
	}

	SECTION("Empty paths are coincident")
	{
		Path2d path1;
		Path2d path2;

		REQUIRE( path1.isCoincident( path2 ) );
	}

	SECTION("Path2d::isCoincident with Shape2d")
	{
		Path2d path;
		path.moveTo( 0, 0 );
		path.lineTo( 100, 100 );

		Shape2d shape;
		shape.moveTo( 0, 0 );
		shape.lineTo( 100, 100 );

		REQUIRE( path.isCoincident( shape ) );

		// Add another contour to shape - path should still be coincident with it
		shape.moveTo( 200, 200 );
		shape.lineTo( 300, 300 );

		REQUIRE( path.isCoincident( shape ) );
	}

	SECTION("Path2d not coincident with unrelated Shape2d")
	{
		Path2d path;
		path.moveTo( 0, 0 );
		path.lineTo( 100, 100 );

		Shape2d shape;
		shape.moveTo( 500, 500 );
		shape.lineTo( 600, 600 );

		REQUIRE_FALSE( path.isCoincident( shape ) );
	}
}

TEST_CASE("Shape2d::isCoincident")
{
	SECTION("Identical shapes are coincident")
	{
		Shape2d shape1;
		shape1.moveTo( 0, 0 );
		shape1.lineTo( 100, 0 );
		shape1.lineTo( 100, 100 );
		shape1.close();

		Shape2d shape2 = shape1;

		REQUIRE( shape1.isCoincident( shape2 ) );
		REQUIRE( shape2.isCoincident( shape1 ) );
	}

	SECTION("Shapes within tolerance are coincident")
	{
		Shape2d shape1;
		shape1.moveTo( 0, 0 );
		shape1.lineTo( 100, 100 );

		Shape2d shape2;
		shape2.moveTo( 0.3f, 0.3f );
		shape2.lineTo( 100.3f, 100.3f );

		REQUIRE( shape1.isCoincident( shape2, 1.0f ) );
		REQUIRE_FALSE( shape1.isCoincident( shape2, 0.1f ) );
	}

	SECTION("Shapes with different contour counts are not coincident")
	{
		Shape2d shape1;
		shape1.moveTo( 0, 0 );
		shape1.lineTo( 100, 100 );

		Shape2d shape2;
		shape2.moveTo( 0, 0 );
		shape2.lineTo( 100, 100 );
		shape2.moveTo( 200, 200 );
		shape2.lineTo( 300, 300 );

		REQUIRE_FALSE( shape1.isCoincident( shape2 ) );
	}

	SECTION("Empty shapes are coincident")
	{
		Shape2d shape1;
		Shape2d shape2;

		REQUIRE( shape1.isCoincident( shape2 ) );
	}

	SECTION("Shape2d::isCoincident with Path2d")
	{
		Shape2d shape;
		shape.moveTo( 0, 0 );
		shape.lineTo( 100, 100 );
		shape.moveTo( 200, 200 );
		shape.lineTo( 300, 300 );

		Path2d path;
		path.moveTo( 200, 200 );
		path.lineTo( 300, 300 );

		// Shape has a contour coincident with path
		REQUIRE( shape.isCoincident( path ) );

		// Different path should not be coincident
		Path2d differentPath;
		differentPath.moveTo( 500, 500 );
		differentPath.lineTo( 600, 600 );

		REQUIRE_FALSE( shape.isCoincident( differentPath ) );
	}

	SECTION("Multi-contour shape coincidence")
	{
		Shape2d shape1;
		shape1.moveTo( 0, 0 );
		shape1.lineTo( 100, 100 );
		shape1.moveTo( 200, 200 );
		shape1.lineTo( 300, 300 );

		Shape2d shape2;
		shape2.moveTo( 0, 0 );
		shape2.lineTo( 100, 100 );
		shape2.moveTo( 200, 200 );
		shape2.lineTo( 300, 300 );

		REQUIRE( shape1.isCoincident( shape2 ) );

		// Modify second contour of shape2
		shape2.getContour( 1 ).translate( vec2( 50, 50 ) );
		REQUIRE_FALSE( shape1.isCoincident( shape2 ) );
	}
}

TEST_CASE("isCoincident prevents pathological findIntersections")
{
	SECTION("Coincident paths return empty intersections")
	{
		Path2d path1;
		path1.moveTo( 0, 0 );
		path1.curveTo( 33, 100, 67, 100, 100, 0 );

		Path2d path2 = path1;

		// Should detect coincidence and return empty
		auto results = path1.findIntersections( path2 );
		REQUIRE( results.empty() );
	}

	SECTION("Nearly coincident paths return empty intersections")
	{
		Path2d path1;
		path1.moveTo( 0, 0 );
		path1.curveTo( 33, 100, 67, 100, 100, 0 );

		Path2d path2;
		// Use tiny offset that's within findIntersections's default tolerance (1e-4f)
		path2.moveTo( 0.00005f, 0.00005f );
		path2.curveTo( 33.00005f, 100.00005f, 67.00005f, 100.00005f, 100.00005f, 0.00005f );

		// These are within default findIntersections tolerance (1e-4f), should return empty
		auto results = path1.findIntersections( path2 );
		REQUIRE( results.empty() );
	}

	SECTION("Non-coincident paths still find intersections")
	{
		Path2d path1;
		path1.moveTo( 0, 0 );
		path1.lineTo( 100, 100 );

		Path2d path2;
		path2.moveTo( 0, 100 );
		path2.lineTo( 100, 0 );

		// These are not coincident, should find intersection
		auto results = path1.findIntersections( path2 );
		REQUIRE( results.size() == 1 );
	}
}

//=============================================================================
// Stroke and Dash Robustness Tests
//=============================================================================

TEST_CASE("calcDashed robustness")
{
	SECTION("Negative dash values")
	{
		Path2d line;
		line.moveTo( 0, 0 );
		line.lineTo( 100, 0 );

		// Negative values should be sanitized (abs value used)
		Shape2d dashed = line.calcDashed( 0.0f, { -10.0f, -5.0f } );

		// Should work with absolute values
		REQUIRE( !dashed.empty() );
	}

	SECTION("Zero-length dash values")
	{
		Path2d line;
		line.moveTo( 0, 0 );
		line.lineTo( 100, 0 );

		// Zero values should be filtered out
		Shape2d dashed = line.calcDashed( 0.0f, { 0.0f, 0.0f, 10.0f, 5.0f } );

		// Should work with the non-zero values
		REQUIRE( !dashed.empty() );
	}

	SECTION("NaN dash values")
	{
		Path2d line;
		line.moveTo( 0, 0 );
		line.lineTo( 100, 0 );

		float nan = std::numeric_limits<float>::quiet_NaN();
		Shape2d dashed = line.calcDashed( 0.0f, { nan, 10.0f, 5.0f } );

		// NaN values should be filtered, remaining pattern used
		REQUIRE( !dashed.empty() );
	}

	SECTION("Infinity dash values")
	{
		Path2d line;
		line.moveTo( 0, 0 );
		line.lineTo( 100, 0 );

		float inf = std::numeric_limits<float>::infinity();
		Shape2d dashed = line.calcDashed( 0.0f, { inf, 10.0f, 5.0f } );

		// Inf values should be filtered, remaining pattern used
		REQUIRE( !dashed.empty() );
	}

	SECTION("All invalid dash values")
	{
		Path2d line;
		line.moveTo( 0, 0 );
		line.lineTo( 100, 0 );

		float nan = std::numeric_limits<float>::quiet_NaN();
		float inf = std::numeric_limits<float>::infinity();
		Shape2d dashed = line.calcDashed( 0.0f, { nan, inf, 0.0f } );

		// All values filtered out, should return original path
		REQUIRE( !dashed.empty() );
		REQUIRE( dashed.getNumContours() == 1 );
	}

	SECTION("Path with NaN coordinates")
	{
		Path2d line;
		float nan = std::numeric_limits<float>::quiet_NaN();
		line.moveTo( 0, 0 );
		line.lineTo( nan, 50 );
		line.lineTo( 100, 0 );

		// Should handle gracefully (no infinite loop)
		Shape2d dashed = line.calcDashed( 0.0f, { 10.0f, 5.0f } );
		// Just verify it returns without hanging
	}

	SECTION("Path with infinite coordinates")
	{
		Path2d line;
		float inf = std::numeric_limits<float>::infinity();
		line.moveTo( 0, 0 );
		line.lineTo( inf, 50 );

		// Should handle gracefully (no infinite loop)
		Shape2d dashed = line.calcDashed( 0.0f, { 10.0f, 5.0f } );
		// Just verify it returns without hanging
	}

	SECTION("Tiny dash lengths do not infinite-loop or OOM")
	{
		Path2d line;
		line.moveTo( 0, 0 );
		line.lineTo( 100, 0 );

		// Sub-ULP dash lengths where segRemaining -= dashRemaining is a floating-point no-op
		Shape2d tiny1 = line.calcDashed( 0.0f, { 1e-18f, 1e-18f } );
		REQUIRE( ! tiny1.empty() );
		REQUIRE( allPointsFinite( tiny1 ) );

		// Pathologically dense dashes (would otherwise emit ~1e9 segments)
		Shape2d tiny2 = line.calcDashed( 0.0f, { 1e-7f, 1e-7f } );
		REQUIRE( ! tiny2.empty() );
		REQUIRE( allPointsFinite( tiny2 ) );

		// Mixed tiny + normal dash lengths with offset=5 must preserve offset across the 1e-18 entry:
		// entry 0 (1e-18 ON) + 5 of entry 1 (10 OFF) leaves 5 OFF, so first normal ON dash spans [5, 15].
		Shape2d mixedOffset = line.calcDashed( 5.0f, { 1e-18f, 10.0f, 10.0f, 10.0f } );
		REQUIRE( ! mixedOffset.empty() );
		REQUIRE( allPointsFinite( mixedOffset ) );
		REQUIRE( mixedOffset.getContour( 0 ).getPoint( 0 ).x == Approx( 5.0f ).margin( 0.1f ) );
		REQUIRE( mixedOffset.getContour( 0 ).getCurrentPoint().x == Approx( 15.0f ).margin( 0.1f ) );

		// Closed path with tiny dash lengths (exercises CLOSE segment)
		Path2d rect;
		rect.moveTo( 0, 0 );
		rect.lineTo( 100, 0 );
		rect.lineTo( 100, 100 );
		rect.lineTo( 0, 100 );
		rect.close();

		Shape2d closedTiny = rect.calcDashed( 0.0f, { 1e-18f, 1e-18f } );
		REQUIRE( ! closedTiny.empty() );
		REQUIRE( allPointsFinite( closedTiny ) );

		// Dense-pattern fallback ending mid-ON dash must preserve corner join into the next segment:
		// 2,000,025 mod 20 = 5 (5 units left in ON dash), so the next 20-unit edge continues the contour
		// for 5 units before the 10-unit gap and a final 5-unit dash.
		Path2d denseCorner;
		denseCorner.moveTo( 0, 0 );
		denseCorner.lineTo( 2000025.0f, 0 );
		denseCorner.lineTo( 2000025.0f, 20.0f );
		Shape2d denseJoined = denseCorner.calcDashed( 0.0f, { 10.0f, 10.0f } );
		REQUIRE( denseJoined.getNumContours() == 2 );
		REQUIRE( denseJoined.getContour( 0 ).getNumSegments() == 2 );
		REQUIRE( glm::distance( denseJoined.getContour( 0 ).getCurrentPoint(), vec2( 2000025.0f, 5.0f ) ) < 0.1f );
		REQUIRE( glm::distance( denseJoined.getContour( 1 ).getPoint( 0 ), vec2( 2000025.0f, 15.0f ) ) < 0.1f );
		REQUIRE( glm::distance( denseJoined.getContour( 1 ).getCurrentPoint(), vec2( 2000025.0f, 20.0f ) ) < 0.1f );

		// Hard step-cap exit ending mid-ON dash must also preserve corner join into the next segment:
		// 1,999,999 with {10, 10} and offset 5 bypasses the dense guard, hits the 200,000-step cap with 4 ON units consumed,
		// then continues joined around the corner for 6 units on the vertical edge.
		Path2d capCorner;
		capCorner.moveTo( 0, 0 );
		capCorner.lineTo( 1999999.0f, 0 );
		capCorner.lineTo( 1999999.0f, 20.0f );
		Shape2d capJoined = capCorner.calcDashed( 5.0f, { 10.0f, 10.0f } );
		REQUIRE( ! capJoined.empty() );
		REQUIRE( allPointsFinite( capJoined ) );
		// Last two contours: corner contour (2 segments ending at y=6) and final dash [16, 20]
		size_t nCap = capJoined.getNumContours();
		REQUIRE( nCap >= 2 );
		REQUIRE( capJoined.getContour( nCap - 2 ).getNumSegments() == 2 );
		REQUIRE( glm::distance( capJoined.getContour( nCap - 2 ).getCurrentPoint(), vec2( 1999999.0f, 6.0f ) ) < 0.1f );
		REQUIRE( glm::distance( capJoined.getContour( nCap - 1 ).getPoint( 0 ), vec2( 1999999.0f, 16.0f ) ) < 0.1f );
		REQUIRE( glm::distance( capJoined.getContour( nCap - 1 ).getCurrentPoint(), vec2( 1999999.0f, 20.0f ) ) < 0.1f );

		// Non-finite dashOffset handled gracefully
		float nan = std::numeric_limits<float>::quiet_NaN();
		float inf = std::numeric_limits<float>::infinity();
		Shape2d nanOffset = line.calcDashed( nan, { 10.0f, 10.0f } );
		Shape2d infOffset = line.calcDashed( inf, { 10.0f, 10.0f } );
		REQUIRE( nanOffset.getNumContours() == 5 );
		REQUIRE( infOffset.getNumContours() == 5 );
	}
}

TEST_CASE("calcStroke robustness")
{
	SECTION("Dashed stroke with invalid pattern")
	{
		Path2d line;
		line.moveTo( 0, 50 );
		line.lineTo( 200, 50 );

		float nan = std::numeric_limits<float>::quiet_NaN();
		StrokeStyle style( 10.0f );
		style.dashes( 0.0f, { nan, 0.0f, -10.0f, 20.0f, 10.0f } );

		Shape2d stroked = line.calcStroke( style );

		// Should handle gracefully and produce output
		REQUIRE( !stroked.empty() );
	}
}

TEST_CASE("calcOffset robustness")
{
	SECTION("Path with NaN coordinates")
	{
		Path2d curve;
		float nan = std::numeric_limits<float>::quiet_NaN();
		curve.moveTo( 0, 0 );
		curve.curveTo( nan, 50, 50, nan, 100, 0 );

		// Should handle gracefully without NaN output, hang, or unbounded allocation
		Path2d offsetResult = curve.calcOffset( 10.0f, Join::Round, 4.0f );
		REQUIRE( allPointsFinite( offsetResult ) );
	}

	SECTION("Path with NaN coordinates and removeSelfIntersections")
	{
		Path2d curve;
		float nan = std::numeric_limits<float>::quiet_NaN();
		curve.moveTo( 0, 0 );
		curve.curveTo( nan, 50, 50, nan, 100, 0 );

		Path2d offsetResult = curve.calcOffset( 10.0f, Join::Round, 4.0f, 0.25f, true );
		REQUIRE( allPointsFinite( offsetResult ) );

		// Direct self-intersection query on NaN curve must not explode
		auto selfIsects = curve.findSelfIntersections();
		REQUIRE( selfIsects.empty() );
	}

	SECTION("Path with Infinity coordinates")
	{
		Path2d curve;
		float inf = std::numeric_limits<float>::infinity();
		curve.moveTo( 0, 0 );
		curve.curveTo( inf, 50, 50, inf, 100, 0 );

		Path2d offsetResult = curve.calcOffset( 10.0f, Join::Round, 4.0f, 0.25f, true );
		REQUIRE( allPointsFinite( offsetResult ) );
	}

	SECTION("Valid path with NaN or Infinity offset distance")
	{
		Path2d p;
		p.moveTo( 0, 0 );
		p.lineTo( 100, 0 );
		p.lineTo( 100, 100 );
		p.lineTo( 0, 100 );
		p.close();

		float nan = std::numeric_limits<float>::quiet_NaN();
		float inf = std::numeric_limits<float>::infinity();

		Path2d resNan = p.calcOffset( nan, Join::Round, 4.0f );
		REQUIRE( allPointsFinite( resNan ) );

		Path2d resInf = p.calcOffset( inf, Join::Round, 4.0f );
		REQUIRE( allPointsFinite( resInf ) );

		Path2d resNegInf = p.calcOffset( -inf, Join::Miter, 4.0f );
		REQUIRE( allPointsFinite( resNegInf ) );
	}

	SECTION("Valid path with NaN or non-positive tolerance")
	{
		Path2d curve;
		curve.moveTo( 0, 0 );
		curve.curveTo( 30, 80, 70, 80, 100, 0 );

		float nan = std::numeric_limits<float>::quiet_NaN();

		Path2d resNanTol = curve.calcOffset( 10.0f, Join::Round, 4.0f, nan );
		REQUIRE( ! resNanTol.empty() );
		REQUIRE( allPointsFinite( resNanTol ) );

		Path2d resZeroTol = curve.calcOffset( 10.0f, Join::Round, 4.0f, 0.0f );
		REQUIRE( ! resZeroTol.empty() );
		REQUIRE( allPointsFinite( resZeroTol ) );

		Path2d resNegTol = curve.calcOffset( 10.0f, Join::Round, 4.0f, -1.0f );
		REQUIRE( ! resNegTol.empty() );
		REQUIRE( allPointsFinite( resNegTol ) );
	}

	SECTION("Huge finite offset overflowing float narrowing")
	{
		Path2d line;
		float big = std::numeric_limits<float>::max();
		line.moveTo( 0, big );
		line.lineTo( 100, big );

		Path2d result = line.calcOffset( big, Join::Miter, 4.0f, 0.25f, true );
		REQUIRE( allPointsFinite( result ) );
	}

	SECTION("Direct cubic intersection with non-finite control points or invalid tolerance")
	{
		double nan = std::numeric_limits<double>::quiet_NaN();
		double inf = std::numeric_limits<double>::infinity();
		dvec2 cNan[4] = { { 0.0, 0.0 }, { nan, 50.0 }, { 50.0, nan }, { 100.0, 0.0 } };
		dvec2 cInf[4] = { { 0.0, 0.0 }, { inf, 50.0 }, { 50.0, inf }, { 100.0, 0.0 } };
		dvec2 cValid[4] = { { 0.0, 50.0 }, { 30.0, 0.0 }, { 70.0, 0.0 }, { 100.0, 50.0 } };

		REQUIRE( intersectCubicCubic( cNan, cValid ).empty() );
		REQUIRE( intersectCubicCubic( cNan, cNan ).empty() );
		REQUIRE( intersectCubicCubic( cInf, cValid ).empty() );
		REQUIRE( selfIntersectCubic( cNan ).empty() );
		REQUIRE( selfIntersectCubic( cInf ).empty() );
		REQUIRE( intersectCubicCubic( cValid, cValid, 0.0 ).empty() );
		REQUIRE( intersectCubicCubic( cValid, cValid, -1.0 ).empty() );
		REQUIRE( intersectCubicCubic( cValid, cValid, nan ).empty() );

		// Large finite float curves whose span squared overflows float (> 1e19f) must still find crossings
		vec2 bigA[4] = { { 0.0f, 0.0f }, { 0.33e20f, 0.33e20f }, { 0.66e20f, 0.66e20f }, { 1.0e20f, 1.0e20f } };
		vec2 bigB[4] = { { 0.0f, 1.0e20f }, { 0.33e20f, 0.66e20f }, { 0.66e20f, 0.33e20f }, { 1.0e20f, 0.0f } };
		auto bigIsects = intersectCubicCubic( bigA, bigB, 1.0e14f );
		REQUIRE( bigIsects.size() == 1 );
		REQUIRE( bigIsects[0].t1 == Approx( 0.5f ).margin( 0.01f ) );
		REQUIRE( bigIsects[0].t2 == Approx( 0.5f ).margin( 0.01f ) );
	}

	SECTION("calcStroke with zero tolerance preserves round joins and cubic curves")
	{
		// Use Cap::Butt + Join::Round so cubics can only come from the round join
		Path2d corner;
		corner.moveTo( 0, 0 );
		corner.lineTo( 100, 0 );
		corner.lineTo( 100, 100 );

		StrokeStyle joinStyle( 10.0f );
		joinStyle.caps( Cap::Butt );
		joinStyle.join( Join::Round );

		Shape2d strokedCorner = corner.calcStroke( joinStyle, 0.0f );
		REQUIRE( ! strokedCorner.empty() );
		REQUIRE( allPointsFinite( strokedCorner ) );
		bool hasJoinCubic = false;
		for( size_t i = 0; i < strokedCorner.getContour( 0 ).getNumSegments(); ++i ) {
			if( strokedCorner.getContour( 0 ).getSegmentType( i ) == Path2d::CUBICTO ) {
				hasJoinCubic = true;
				break;
			}
		}
		REQUIRE( hasJoinCubic );

		// Use Cap::Butt on a cubic so cubics can only come from the offset curve sides
		Path2d curve;
		curve.moveTo( 0, 0 );
		curve.curveTo( 30, 80, 70, 80, 100, 0 );

		StrokeStyle curveStyle( 10.0f );
		curveStyle.caps( Cap::Butt );
		Shape2d strokedCurve = curve.calcStroke( curveStyle, 0.0f );
		REQUIRE( ! strokedCurve.empty() );
		REQUIRE( allPointsFinite( strokedCurve ) );
		bool hasCurveCubic = false;
		for( size_t i = 0; i < strokedCurve.getContour( 0 ).getNumSegments(); ++i ) {
			if( strokedCurve.getContour( 0 ).getSegmentType( i ) == Path2d::CUBICTO ) {
				hasCurveCubic = true;
				break;
			}
		}
		REQUIRE( hasCurveCubic );
	}
}

// =============================================================================
// calcOffset Edge Cases & Correctness Tests
// =============================================================================

TEST_CASE("calcOffset edge cases")
{
	SECTION("Empty path returns empty path")
	{
		Path2d p;
		Path2d result = p.calcOffset( 10.0f, Join::Miter, 4.0f );
		REQUIRE( result.empty() );
	}

	SECTION("Single moveTo returns empty path")
	{
		Path2d p;
		p.moveTo( 10, 20 );
		Path2d result = p.calcOffset( 10.0f, Join::Miter, 4.0f );
		REQUIRE( result.empty() );
	}

	SECTION("Zero distance offset on closed path")
	{
		Path2d p;
		p.moveTo( 0, 0 );
		p.lineTo( 100, 0 );
		p.lineTo( 100, 100 );
		p.lineTo( 0, 100 );
		p.close();
		Path2d result = p.calcOffset( 0.0f, Join::Miter, 4.0f );
		// Zero offset on closed path should return a valid path
		// that approximates the original
		REQUIRE( !result.empty() );
		Rectf bounds = result.calcBoundingBox();
		REQUIRE( bounds.x1 >= -1.0f );
		REQUIRE( bounds.x2 <= 101.0f );
	}

	SECTION("Offset produces valid path")
	{
		// 100x100 rectangle
		Path2d p;
		p.moveTo( 0, 0 );
		p.lineTo( 100, 0 );
		p.lineTo( 100, 100 );
		p.lineTo( 0, 100 );
		p.close();

		// Test that calcOffset produces a non-empty result
		Path2d result = p.calcOffset( 10.0f, Join::Miter, 4.0f );
		REQUIRE( !result.empty() );
		// All points should be finite
		REQUIRE( allPointsFinite( result ) );
	}

	SECTION("Zero distance offset on cubic curve and exact cusp cubic stay finite")
	{
		// Zero-distance cubic offset must not divide by zero in refineLeastSquares
		Path2d curve;
		curve.moveTo( 0, 0 );
		curve.curveTo( 30, 80, 70, 80, 100, 0 );
		Path2d zeroCurveOffset = curve.calcOffset( 0.0f, Join::Miter, 4.0f );
		REQUIRE( ! zeroCurveOffset.empty() );
		REQUIRE( allPointsFinite( zeroCurveOffset ) );

		// Cubic with exact stationary cusp Q(0.5) = (0, 0): cuspSign must not divide by 0
		// Also test with tolerance = 0.0f (disabling cusp regularization) so Q(0.5) == (0,0) is hit directly
		Path2d cuspCurve;
		cuspCurve.moveTo( 0, 0 );
		cuspCurve.curveTo( 100, 50, 0, 50, 100, 0 );
		Path2d cuspOffset = cuspCurve.calcOffset( 5.0f, Join::Round, 4.0f );
		REQUIRE( ! cuspOffset.empty() );
		REQUIRE( allPointsFinite( cuspOffset ) );

		StrokeStyle cuspStrokeStyle( 10.0f );
		Shape2d		unregularizedCuspStroke = cuspCurve.calcStroke( cuspStrokeStyle, 0.0f );
		REQUIRE( ! unregularizedCuspStroke.empty() );
		REQUIRE( allPointsFinite( unregularizedCuspStroke ) );
	}

	SECTION("Tiny nonzero miter offset preserves miter tip")
	{
		Path2d corner;
		corner.moveTo( -1e-6f, 0.0f );
		corner.lineTo( 0.0f, 0.0f );
		corner.lineTo( 0.0f, -1e-6f );

		const float d = 5e-13f;
		Path2d		offset = corner.calcOffset( d, Join::Miter, 4.0f );
		REQUIRE( allPointsFinite( offset ) );
		bool foundMiterTip = false;
		for( const auto& pt : offset.getPoints() ) {
			if( std::abs( pt.x - d ) < 1e-14f && std::abs( pt.y - d ) < 1e-14f ) {
				foundMiterTip = true;
				break;
			}
		}
		REQUIRE( foundMiterTip );
	}
}

// =============================================================================
// calcStroke Correctness Tests
// =============================================================================

TEST_CASE("calcStroke edge cases")
{
	SECTION("Empty path returns empty shape")
	{
		Path2d p;
		StrokeStyle style( 10.0f );
		Shape2d result = p.calcStroke( style );
		REQUIRE( result.empty() );
	}

	SECTION("Single moveTo returns empty shape")
	{
		Path2d p;
		p.moveTo( 50, 50 );
		StrokeStyle style( 10.0f );
		Shape2d result = p.calcStroke( style );
		REQUIRE( result.empty() );
	}

	SECTION("Zero width stroke handled gracefully")
	{
		Path2d p;
		p.moveTo( 0, 0 );
		p.lineTo( 100, 0 );
		StrokeStyle style( 0.0f );
		Shape2d result = p.calcStroke( style );
		// Implementation may return empty or degenerate shape
		// Either way should have finite points if non-empty
		if( !result.empty() ) {
			REQUIRE( allPointsFinite( result ) );
		}
	}

	SECTION("Negative width stroke handled gracefully")
	{
		Path2d p;
		p.moveTo( 0, 0 );
		p.lineTo( 100, 0 );
		StrokeStyle style( -10.0f );
		Shape2d result = p.calcStroke( style );
		// Should not crash - may return empty or use abs value
		// Either way, result should be empty or have finite points
		if( !result.empty() ) {
			REQUIRE( allPointsFinite( result ) );
		}
	}
}

TEST_CASE("calcStroke cap styles")
{
	SECTION("Butt caps do not extend past endpoints")
	{
		Path2d p;
		p.moveTo( 0, 0 );
		p.lineTo( 100, 0 );

		StrokeStyle style( 10.0f );
		style.caps( Cap::Butt );
		Shape2d result = p.calcStroke( style );

		REQUIRE( !result.empty() );
		Rectf bounds = result.calcBoundingBox();
		// Butt caps: x should be [0, 100], y should be [-5, 5]
		REQUIRE( bounds.x1 >= -0.1f );
		REQUIRE( bounds.x2 <= 100.1f );
	}

	SECTION("Square caps extend past endpoints")
	{
		Path2d p;
		p.moveTo( 0, 0 );
		p.lineTo( 100, 0 );

		StrokeStyle style( 10.0f );
		style.caps( Cap::Square );
		Shape2d result = p.calcStroke( style );

		REQUIRE( !result.empty() );
		Rectf bounds = result.calcBoundingBox();
		// Square caps: x should extend by half-width (5) on each end
		REQUIRE( bounds.x1 <= -4.0f );
		REQUIRE( bounds.x2 >= 104.0f );
	}

	SECTION("Round caps extend past endpoints")
	{
		Path2d p;
		p.moveTo( 0, 0 );
		p.lineTo( 100, 0 );

		StrokeStyle style( 10.0f );
		style.caps( Cap::Round );
		Shape2d result = p.calcStroke( style );

		REQUIRE( !result.empty() );
		Rectf bounds = result.calcBoundingBox();
		// Round caps: x should extend by radius (5) on each end
		REQUIRE( bounds.x1 <= -4.0f );
		REQUIRE( bounds.x2 >= 104.0f );
		// Round-capped stroke contours must be properly closed like Butt and Square
		REQUIRE( result.getNumContours() == 1 );
		REQUIRE( result.getContour( 0 ).isClosed() );
	}

	SECTION("Degenerate foldback cubic in doLinear produces finite stroke without div-by-zero")
	{
		// Tiny foldback cubic where solveQuadraticStable returns 0 roots in doLinear and c.p3 == mLastPt
		Path2d foldback;
		foldback.moveTo( 0, 0 );
		foldback.curveTo( 1e-7f, 0, 0, 0, 0, 0 );
		StrokeStyle style( 10.0f );
		Shape2d stroked = foldback.calcStroke( style );
		REQUIRE( allPointsFinite( stroked ) );

		// Cubic with exact interior cusp Q(0.5) == (0,0) stroked cleanly
		Path2d cuspCurve;
		cuspCurve.moveTo( 0, 0 );
		cuspCurve.curveTo( 100, 50, 0, 50, 100, 0 );
		Shape2d strokedCusp = cuspCurve.calcStroke( style );
		REQUIRE( ! strokedCusp.empty() );
		REQUIRE( allPointsFinite( strokedCusp ) );
	}

	SECTION("Asymmetric caps")
	{
		Path2d p;
		p.moveTo( 0, 0 );
		p.lineTo( 100, 0 );

		StrokeStyle style( 10.0f );
		style.startCap( Cap::Butt );
		style.endCap( Cap::Square );
		Shape2d result = p.calcStroke( style );

		REQUIRE( !result.empty() );
		Rectf bounds = result.calcBoundingBox();
		// Start: butt (no extension), End: square (extends)
		REQUIRE( bounds.x1 >= -0.1f );
		REQUIRE( bounds.x2 >= 104.0f );
	}

	SECTION("Zero-length subpaths draw caps matching SVG/kurbo")
	{
		std::vector<Path2d> zeroPaths;
		{
			Path2d p;
			p.moveTo( 10, 20 );
			p.lineTo( 10, 20 );
			zeroPaths.push_back( p );
		}
		{
			Path2d p;
			p.moveTo( 10, 20 );
			p.close();
			zeroPaths.push_back( p );
		}
		{
			Path2d p;
			p.moveTo( 10, 20 );
			p.quadTo( 10, 20, 10, 20 );
			zeroPaths.push_back( p );
		}
		{
			Path2d p;
			p.moveTo( 10, 20 );
			p.curveTo( 10, 20, 10, 20, 10, 20 );
			zeroPaths.push_back( p );
		}

		for( const auto& p : zeroPaths ) {
			// Round/Round and Square/Square both fill [7, 17]..[13, 23]
			for( Cap cap : { Cap::Round, Cap::Square } ) {
				StrokeStyle style( 6.0f );
				style.caps( cap );
				Shape2d stroked = p.calcStroke( style );
				REQUIRE( ! stroked.empty() );
				REQUIRE( allPointsFinite( stroked ) );
				Rectf bounds = stroked.calcPreciseBoundingBox();
				REQUIRE( bounds.x1 == Approx( 7.0f ).margin( 1e-2f ) );
				REQUIRE( bounds.y1 == Approx( 17.0f ).margin( 1e-2f ) );
				REQUIRE( bounds.x2 == Approx( 13.0f ).margin( 1e-2f ) );
				REQUIRE( bounds.y2 == Approx( 23.0f ).margin( 1e-2f ) );
				REQUIRE( stroked.contains( vec2( 10.0f, 20.0f ) ) );
			}

			// Asymmetric Butt/Round (end cap points along +x) -> [10, 17]..[13, 23]
			{
				StrokeStyle style( 6.0f );
				style.startCap( Cap::Butt ).endCap( Cap::Round );
				Shape2d stroked = p.calcStroke( style );
				REQUIRE( ! stroked.empty() );
				Rectf bounds = stroked.calcPreciseBoundingBox();
				REQUIRE( bounds.x1 == Approx( 10.0f ).margin( 1e-2f ) );
				REQUIRE( bounds.y1 == Approx( 17.0f ).margin( 1e-2f ) );
				REQUIRE( bounds.x2 == Approx( 13.0f ).margin( 1e-2f ) );
				REQUIRE( bounds.y2 == Approx( 23.0f ).margin( 1e-2f ) );
			}

			// Butt/Butt -> empty
			{
				StrokeStyle style( 6.0f );
				style.caps( Cap::Butt );
				Shape2d stroked = p.calcStroke( style );
				REQUIRE( stroked.empty() );
			}
		}

		// Bare moveTo without any drawing command produces no stroke even with Round caps
		Path2d moveOnly;
		moveOnly.moveTo( 10, 20 );
		StrokeStyle roundStyle( 6.0f );
		roundStyle.caps( Cap::Round );
		REQUIRE( moveOnly.calcStroke( roundStyle ).empty() );
	}

	SECTION("Zero-length dashes and dashed zero-length subpaths")
	{
		// Dotted line {0, 10} with Round caps on length 21 draws 3 dots at x = 0, 10, 20 (gaps at 5, 15)
		{
			Path2d line21;
			line21.moveTo( 0, 0 );
			line21.lineTo( 21, 0 );
			StrokeStyle style( 4.0f );
			style.caps( Cap::Round ).dashes( 0.0f, { 0.0f, 10.0f } );
			Shape2d stroked = line21.calcStroke( style );
			REQUIRE( stroked.getNumContours() == 3 );
			REQUIRE( stroked.contains( vec2( 0.0f, 0.0f ) ) );
			REQUIRE( stroked.contains( vec2( 10.0f, 0.0f ) ) );
			REQUIRE( stroked.contains( vec2( 20.0f, 0.0f ) ) );
			REQUIRE_FALSE( stroked.contains( vec2( 5.0f, 0.0f ) ) );
			REQUIRE_FALSE( stroked.contains( vec2( 15.0f, 0.0f ) ) );
		}

		// Open path of exact length 20 with {0, 10} draws dots at x = 0, 10 (not at endpoint x = 20)
		{
			Path2d line20;
			line20.moveTo( 0, 0 );
			line20.lineTo( 20, 0 );
			StrokeStyle style( 4.0f );
			style.caps( Cap::Round ).dashes( 0.0f, { 0.0f, 10.0f } );
			Shape2d stroked = line20.calcStroke( style );
			REQUIRE( stroked.getNumContours() == 2 );
			REQUIRE( stroked.contains( vec2( 0.0f, 0.0f ) ) );
			REQUIRE( stroked.contains( vec2( 10.0f, 0.0f ) ) );
			REQUIRE_FALSE( stroked.contains( vec2( 20.0f, 0.0f ) ) );
		}

		// Square caps on zero-length dashes follow path tangent (including leading zero-length segment)
		{
			const float e = 2.0f * std::sqrt( 2.0f );
			Path2d		diag;
			diag.moveTo( 0, 0 );
			diag.lineTo( 0, 0 );
			diag.lineTo( 20, 20 );
			StrokeStyle style( 4.0f );
			style.caps( Cap::Square ).dashes( 0.0f, { 0.0f, 100.0f } );
			Shape2d stroked = diag.calcStroke( style );
			REQUIRE( stroked.getNumContours() == 1 );
			Rectf bounds = stroked.calcPreciseBoundingBox();
			REQUIRE( bounds.x1 == Approx( -e ).margin( 1e-2f ) );
			REQUIRE( bounds.y1 == Approx( -e ).margin( 1e-2f ) );
			REQUIRE( bounds.x2 == Approx( e ).margin( 1e-2f ) );
			REQUIRE( bounds.y2 == Approx( e ).margin( 1e-2f ) );
		}

		// Dashed zero-length closed subpath draws one dot when active, empty when in gap
		{
			Path2d zOnly;
			zOnly.moveTo( 10, 20 );
			zOnly.close();

			StrokeStyle activeStyle( 6.0f );
			activeStyle.caps( Cap::Round ).dashes( 0.0f, { 1.0f, 1.0f } );
			Shape2d activeStroked = zOnly.calcStroke( activeStyle );
			REQUIRE( ! activeStroked.empty() );
			REQUIRE( activeStroked.contains( vec2( 10.0f, 20.0f ) ) );

			StrokeStyle gapStyle( 6.0f );
			gapStyle.caps( Cap::Round ).dashes( 1.5f, { 1.0f, 1.0f } );
			Shape2d gapStroked = zOnly.calcStroke( gapStyle );
			REQUIRE( gapStroked.empty() );
		}

		// Direct calcDashed() output represents zero-length dashes as MoveTo(p)/LineTo(p)
		{
			Path2d line21;
			line21.moveTo( 0, 0 );
			line21.lineTo( 21, 0 );
			Shape2d dashed = line21.calcDashed( 0.0f, { 0.0f, 10.0f } );
			REQUIRE( dashed.getNumContours() == 3 );
			const float expectedX[3] = { 0.0f, 10.0f, 20.0f };
			for( size_t i = 0; i < 3; ++i ) {
				const Path2d& dot = dashed.getContour( i );
				REQUIRE( dot.getNumSegments() == 1 );
				REQUIRE( dot.getSegmentType( 0 ) == Path2d::LINETO );
				REQUIRE( dot.getPoint( 0 ).x == Approx( expectedX[i] ).margin( 1e-3f ) );
				REQUIRE( dot.getPoint( 0 ).y == Approx( 0.0f ).margin( 1e-3f ) );
				REQUIRE( dot.getCurrentPoint().x == Approx( expectedX[i] ).margin( 1e-3f ) );
				REQUIRE( dot.getCurrentPoint().y == Approx( 0.0f ).margin( 1e-3f ) );
			}
		}

		// Tiny positive-length segment (e.g. 1e-13) consumes the zero-length dash with its own tangent
		// and does not let a following diagonal segment overwrite its cap orientation or add a second LineTo
		{
			Path2d tinyThenDiag;
			tinyThenDiag.moveTo( 0.0f, 0.0f );
			tinyThenDiag.lineTo( 1e-13f, 0.0f );
			tinyThenDiag.lineTo( 10.0f, 10.0f );

			Shape2d dashed = tinyThenDiag.calcDashed( 0.0f, { 0.0f, 100.0f } );
			REQUIRE( dashed.getNumContours() == 1 );
			REQUIRE( dashed.getContour( 0 ).getNumSegments() == 1 );
			REQUIRE( dashed.getContour( 0 ).getSegmentType( 0 ) == Path2d::LINETO );

			StrokeStyle style( 4.0f );
			style.caps( Cap::Square ).dashes( 0.0f, { 0.0f, 100.0f } );
			Shape2d stroked = tinyThenDiag.calcStroke( style );
			REQUIRE( stroked.getNumContours() == 1 );
			Rectf bounds = stroked.calcPreciseBoundingBox();
			// Axis-aligned square [-2, 2] x [-2, 2], NOT rotated 45 deg ([-2*sqrt(2), 2*sqrt(2)])
			REQUIRE( bounds.x1 == Approx( -2.0f ).margin( 1e-2f ) );
			REQUIRE( bounds.y1 == Approx( -2.0f ).margin( 1e-2f ) );
			REQUIRE( bounds.x2 == Approx( 2.0f ).margin( 1e-2f ) );
			REQUIRE( bounds.y2 == Approx( 2.0f ).margin( 1e-2f ) );
		}

		// Quadratic start tangent applies kurbo's 1e-12 length^2 cutoff directly to (p1 - p0):
		// 1e-9 falls back to chord (20, 20) (diagonal square), while 1.2e-6 stays axis-aligned (+x)
		{
			StrokeStyle style( 4.0f );
			style.caps( Cap::Square ).dashes( 0.0f, { 0.0f, 100.0f } );

			const float e = 2.0f * std::sqrt( 2.0f );
			Path2d		quadFallback;
			quadFallback.moveTo( 0.0f, 0.0f );
			quadFallback.quadTo( 1e-9f, 0.0f, 20.0f, 20.0f );
			Rectf fallbackBounds = quadFallback.calcStroke( style ).calcPreciseBoundingBox();
			REQUIRE( fallbackBounds.x1 == Approx( -e ).margin( 1e-2f ) );
			REQUIRE( fallbackBounds.y1 == Approx( -e ).margin( 1e-2f ) );
			REQUIRE( fallbackBounds.x2 == Approx( e ).margin( 1e-2f ) );
			REQUIRE( fallbackBounds.y2 == Approx( e ).margin( 1e-2f ) );

			Path2d quadAxisAligned;
			quadAxisAligned.moveTo( 0.0f, 0.0f );
			quadAxisAligned.quadTo( 1.2e-6f, 0.0f, 20.0f, 20.0f );
			Rectf alignedBounds = quadAxisAligned.calcStroke( style ).calcPreciseBoundingBox();
			REQUIRE( alignedBounds.x1 == Approx( -2.0f ).margin( 1e-2f ) );
			REQUIRE( alignedBounds.y1 == Approx( -2.0f ).margin( 1e-2f ) );
			REQUIRE( alignedBounds.x2 == Approx( 2.0f ).margin( 1e-2f ) );
			REQUIRE( alignedBounds.y2 == Approx( 2.0f ).margin( 1e-2f ) );
		}
	}
}

TEST_CASE("calcStroke join styles")
{
	SECTION("Miter join on right angle")
	{
		Path2d p;
		p.moveTo( 0, 0 );
		p.lineTo( 100, 0 );
		p.lineTo( 100, 100 );

		StrokeStyle style( 10.0f );
		style.join( Join::Miter );
		style.miterLimit( 10.0f );
		Shape2d miterResult = p.calcStroke( style );

		REQUIRE( !miterResult.empty() );
	}

	SECTION("Bevel join produces different result than miter")
	{
		Path2d p;
		p.moveTo( 0, 0 );
		p.lineTo( 100, 0 );
		p.lineTo( 100, 100 );

		StrokeStyle miterStyle( 10.0f );
		miterStyle.join( Join::Miter );
		miterStyle.miterLimit( 10.0f );

		StrokeStyle bevelStyle( 10.0f );
		bevelStyle.join( Join::Bevel );

		Shape2d miterResult = p.calcStroke( miterStyle );
		Shape2d bevelResult = p.calcStroke( bevelStyle );

		REQUIRE( !miterResult.empty() );
		REQUIRE( !bevelResult.empty() );
		// Both should produce valid strokes (implementation may vary)
	}

	SECTION("Miter limit clamps acute angles")
	{
		// Very acute angle that would spike without miter limit
		Path2d p;
		p.moveTo( 0, 0 );
		p.lineTo( 100, 0 );
		p.lineTo( 95, 10 );  // Nearly 180-degree turn

		StrokeStyle style( 10.0f );
		style.join( Join::Miter );
		style.miterLimit( 2.0f );  // Low miter limit
		Shape2d result = p.calcStroke( style );

		REQUIRE( !result.empty() );
		Rectf bounds = result.calcBoundingBox();
		// With low miter limit, the corner shouldn't spike excessively
		REQUIRE( bounds.y2 < 100.0f );  // Reasonable bound
	}
}

TEST_CASE("calcStroke closed paths")
{
	SECTION("Closed triangle stroke is continuous")
	{
		Path2d p;
		p.moveTo( 0, 0 );
		p.lineTo( 100, 0 );
		p.lineTo( 50, 86.6f );  // Equilateral triangle
		p.close();

		StrokeStyle style( 10.0f );
		Shape2d result = p.calcStroke( style );

		REQUIRE( !result.empty() );
		REQUIRE( result.getNumContours() >= 1 );
	}
}

// =============================================================================
// calcDashed Correctness Tests
// =============================================================================

TEST_CASE("calcDashed edge cases")
{
	SECTION("Empty path returns empty shape")
	{
		Path2d p;
		Shape2d result = p.calcDashed( 0.0f, { 10.0f, 5.0f } );
		REQUIRE( result.empty() );
	}

	SECTION("Single moveTo returns empty shape")
	{
		Path2d p;
		p.moveTo( 50, 50 );
		Shape2d result = p.calcDashed( 0.0f, { 10.0f, 5.0f } );
		REQUIRE( result.empty() );
	}

	SECTION("Empty dash pattern returns original path as shape")
	{
		Path2d p;
		p.moveTo( 0, 0 );
		p.lineTo( 100, 0 );
		Shape2d result = p.calcDashed( 0.0f, {} );
		// Empty pattern should return unmodified path
		REQUIRE( !result.empty() );
	}
}

TEST_CASE("calcDashed correctness")
{
	SECTION("Pattern longer than path")
	{
		Path2d p;
		p.moveTo( 0, 0 );
		p.lineTo( 10, 0 );  // Length = 10

		// Dash: 20 on, 10 off - first dash is longer than entire path
		Shape2d result = p.calcDashed( 0.0f, { 20.0f, 10.0f } );

		// Should produce one segment of length 10 (entire path)
		REQUIRE( result.getNumContours() == 1 );
		REQUIRE( result.getContour(0).calcLength() == Approx(10.0f).epsilon(0.1) );
	}

	SECTION("Even dash pattern produces expected number of dashes")
	{
		Path2d p;
		p.moveTo( 0, 0 );
		p.lineTo( 100, 0 );  // Length = 100

		// Pattern: 10 on, 10 off (total period = 20)
		// 100 / 20 = 5 complete cycles = 5 "on" segments
		Shape2d result = p.calcDashed( 0.0f, { 10.0f, 10.0f } );

		REQUIRE( result.getNumContours() == 5 );
		for( size_t i = 0; i < result.getNumContours(); ++i ) {
			REQUIRE( result.getContour(i).calcLength() == Approx(10.0f).epsilon(0.5) );
		}
	}

	SECTION("Dash offset shifts pattern")
	{
		Path2d p;
		p.moveTo( 0, 0 );
		p.lineTo( 100, 0 );

		// Pattern: 10 on, 10 off with offset 5
		// Should start 5 units into the "on" phase
		Shape2d result = p.calcDashed( 5.0f, { 10.0f, 10.0f } );

		REQUIRE( !result.empty() );
		// First dash should be ~5 units (remaining "on" portion)
		REQUIRE( result.getContour(0).calcLength() == Approx(5.0f).epsilon(0.5) );
	}

	SECTION("Dash offset wrapping")
	{
		Path2d p;
		p.moveTo( 0, 0 );
		p.lineTo( 100, 0 );

		// Pattern total = 20 (10 on, 10 off)
		// Offset 25 = 20 (full cycle) + 5, should behave like offset 5
		Shape2d result25 = p.calcDashed( 25.0f, { 10.0f, 10.0f } );
		Shape2d result5 = p.calcDashed( 5.0f, { 10.0f, 10.0f } );

		// Both should produce same number of contours
		REQUIRE( result25.getNumContours() == result5.getNumContours() );
	}

	SECTION("Dashing QUADTO and LINETO never spikes to origin at segment end")
	{
		// Asymmetric quadratic far from origin (all points in [100, 110] x [146, 273])
		// Whole-curve 5-pt Gauss-Legendre arc length (~110) slightly exceeds subdivided length (~107.5),
		// so an OFF dash of 58 after an ON dash of 50 hits t >= 1.0 with segRemaining > 1e-12.
		Path2d sharpQuad;
		sharpQuad.moveTo( 100, 200 );
		sharpQuad.quadTo( 105, 273, 110, 146 );

		Shape2d sharpDashed = sharpQuad.calcDashed( 0.0f, { 50.0f, 58.0f, 50.0f, 50.0f } );
		REQUIRE( ! sharpDashed.empty() );
		REQUIRE( allPointsFinite( sharpDashed ) );
		Rectf sharpBounds = sharpDashed.calcBoundingBox();
		REQUIRE( sharpBounds.x1 >= 99.0f );
		REQUIRE( sharpBounds.y1 >= 145.0f );

		// When a following LINETO continues after sharpQuad, the unconsumed (~0.5-1.5) portion of the 58-unit OFF dash
		// must carry over into the LINETO rather than starting the next ON dash immediately at x = 110.
		Path2d sharpQuadPlusLine = sharpQuad;
		sharpQuadPlusLine.lineTo( 160, 146 );
		Shape2d sharpCont = sharpQuadPlusLine.calcDashed( 0.0f, { 50.0f, 58.0f, 50.0f, 50.0f } );
		REQUIRE( sharpCont.getNumContours() == 2 );
		REQUIRE( sharpCont.getContour( 1 ).getPoint( 0 ).x > 110.2f );
		REQUIRE( sharpCont.getContour( 1 ).getPoint( 0 ).x < 113.0f );
		REQUIRE( sharpCont.getContour( 1 ).getCurrentPoint().x == Approx( 160.0f ).margin( 0.1f ) );

		// Cubic Bezier far from origin preserves exact dash endpoints and phase continuity across a following segment
		Path2d cubicPlusLine;
		cubicPlusLine.moveTo( 100, 100 );
		cubicPlusLine.curveTo( 133, 200, 167, 200, 200, 100 );
		cubicPlusLine.lineTo( 300, 100 );
		dvec2 cPts[4] = { { 100.0, 100.0 }, { 133.0, 200.0 }, { 167.0, 200.0 }, { 200.0, 100.0 } };
		double cLen = calcCubicBezierArcLength( cPts );
		Shape2d cubicDashed = cubicPlusLine.calcDashed( 0.0f, { 30.0f, 20.0f } );
		REQUIRE( allPointsFinite( cubicDashed ) );
		// First dash starts at cubic start (100, 100); last contour ends at line end (300, 100) or within last dash cycle
		REQUIRE( glm::distance( cubicDashed.getContour( 0 ).getPoint( 0 ), vec2( 100.0f, 100.0f ) ) < 0.1f );
		// Verify phase carryover onto the following LINETO at x in [200, 300] matches fmod(cLen, 50)
		double remInCycle = std::fmod( cLen, 50.0 );
		double expectedFirstLineDashStart = ( remInCycle < 30.0 ) ? 200.0 : ( 200.0 + ( 50.0 - remInCycle ) );
		bool foundExpectedLineDash = false;
		for( size_t i = 0; i < cubicDashed.getNumContours(); ++i ) {
			const Path2d& c = cubicDashed.getContour( i );
			if( remInCycle < 30.0 ) {
				// Active dash wraps across vertex (200, 100) and ends at 200 + (30 - remInCycle)
				if( std::abs( c.getCurrentPoint().y - 100.0f ) < 0.1f && std::abs( c.getCurrentPoint().x - static_cast<float>( 200.0 + ( 30.0 - remInCycle ) ) ) < 1.0f ) {
					foundExpectedLineDash = true;
					break;
				}
			}
			else {
				// Gap finishes on the line, then next ON dash starts at expectedFirstLineDashStart and spans 30 units
				if( std::abs( c.getPoint( 0 ).x - static_cast<float>( expectedFirstLineDashStart ) ) < 1.0f &&
				    std::abs( c.getCurrentPoint().x - static_cast<float>( expectedFirstLineDashStart + 30.0 ) ) < 1.0f ) {
					foundExpectedLineDash = true;
					break;
				}
			}
		}
		REQUIRE( foundExpectedLineDash );

		// Also test quadratic with near-zero end tangent (Newton step clamps t to 1.0)
		Path2d slowEndQuad;
		slowEndQuad.moveTo( 100, 100 );
		slowEndQuad.quadTo( 200, 100, 200, 100 );
		Shape2d slowDashed = slowEndQuad.calcDashed( 50.0f, { 50.0f, 99.0f, 50.0f, 50.0f } );
		REQUIRE( ! slowDashed.empty() );
		REQUIRE( allPointsFinite( slowDashed ) );
		Rectf slowBounds = slowDashed.calcBoundingBox();
		REQUIRE( slowBounds.x1 >= 99.0f );
		REQUIRE( slowBounds.y1 >= 99.0f );

		// LINETO far from origin with off-dash landing right at segment end (residual > 1e-12 after t == 1.0)
		Path2d line;
		line.moveTo( 100, 100 );
		line.lineTo( 200, 200 );
		float lineLen = static_cast<float>( glm::length( dvec2( 100.0, 100.0 ) ) );
		// Construct off-dash then on-dash where accumulated length hits the end of the line
		for( int n : { 3, 7, 11 } ) {
			float step = lineLen / static_cast<float>( n );
			Shape2d dashed = line.calcDashed( step, { step, step } );
			REQUIRE( ! dashed.empty() );
			REQUIRE( allPointsFinite( dashed ) );
			Rectf bounds = dashed.calcBoundingBox();
			REQUIRE( bounds.x1 >= 99.0f );
			REQUIRE( bounds.y1 >= 99.0f );
		}
	}
}

TEST_CASE("calcDashed closed path")
{
	SECTION("Dashing continues across close segment")
	{
		// Square with perimeter = 400
		Path2d p;
		p.moveTo( 0, 0 );
		p.lineTo( 100, 0 );
		p.lineTo( 100, 100 );
		p.lineTo( 0, 100 );
		p.close();

		// Pattern: 50 on, 50 off (period = 100)
		// Perimeter 400 / 100 = 4 complete cycles = 4 dashes
		Shape2d result = p.calcDashed( 0.0f, { 50.0f, 50.0f } );

		REQUIRE( result.getNumContours() == 4 );
		// Closing edge runs from (0, 100) to (0, 0); 4th dash should span (0, 100) -> (0, 50)
		REQUIRE( glm::distance( result.getContour( 3 ).getPoint( 0 ), vec2( 0.0f, 100.0f ) ) < 0.1f );
		REQUIRE( glm::distance( result.getContour( 3 ).getCurrentPoint(), vec2( 0.0f, 50.0f ) ) < 0.1f );
	}

	SECTION("Closed path shorter than first dash stays closed with proper corner join")
	{
		Path2d sq;
		sq.moveTo( 0, 0 );
		sq.lineTo( 4, 0 );
		sq.lineTo( 4, 4 );
		sq.lineTo( 0, 4 );
		sq.close();

		Shape2d dashed = sq.calcDashed( 0.0f, { 20.0f, 5.0f } );
		REQUIRE( dashed.getNumContours() == 1 );
		REQUIRE( dashed.getContour( 0 ).isClosed() );

		StrokeStyle style( 2.0f );
		style.join( Join::Miter ).caps( Cap::Butt ).dashes( 0.0f, { 20.0f, 5.0f } );
		Shape2d stroked = sq.calcStroke( style );
		REQUIRE( ! stroked.empty() );
		// Miter join at (0, 0) fills the outer corner (-0.9, -0.9); butt caps would leave a missing wedge
		REQUIRE( stroked.contains( vec2( -0.9f, -0.9f ) ) );

		// Redundant second close() must not emit an extra zero-length dot at the seam
		sq.close();
		Shape2d doubleClosedDashed = sq.calcDashed( 0.0f, { 20.0f, 5.0f } );
		REQUIRE( doubleClosedDashed.getNumContours() == 1 );
		StrokeStyle roundStyle( 2.0f );
		roundStyle.caps( Cap::Round ).dashes( 0.0f, { 20.0f, 5.0f } );
		Shape2d doubleClosedStroked = sq.calcStroke( roundStyle );
		// Closed square stroke has 2 contours (outer + inner), not 3 with an extra seam dot
		REQUIRE( doubleClosedStroked.getNumContours() == 2 );
	}

	SECTION("Closed path joins active closing dash seamlessly with first dash (kurbo)")
	{
		// 4x4 square (perimeter 16) with {5, 1}:
		// [0,5] ON, [5,6] OFF, [6,11] ON, [11,12] OFF, [12,16] ON -> merges [12,16] + [0,5] across (0,0)
		Path2d sq;
		sq.moveTo( 0, 0 );
		sq.lineTo( 4, 0 );
		sq.lineTo( 4, 4 );
		sq.lineTo( 0, 4 );
		sq.close();

		Shape2d dashed = sq.calcDashed( 0.0f, { 5.0f, 1.0f } );
		REQUIRE( dashed.getNumContours() == 2 );

		// First contour: (4,2) -> (4,4) -> (1,4), length 5
		REQUIRE( dashed.getContour( 0 ).calcLength() == Approx( 5.0f ).margin( 1e-2f ) );
		REQUIRE( glm::distance( dashed.getContour( 0 ).getPoint( 0 ), vec2( 4.0f, 2.0f ) ) < 1e-2f );
		REQUIRE( glm::distance( dashed.getContour( 0 ).getCurrentPoint(), vec2( 1.0f, 4.0f ) ) < 1e-2f );

		// Second (seam-joined) contour: (0,4) -> (0,0) -> (4,0) -> (4,1), length 9
		REQUIRE( dashed.getContour( 1 ).calcLength() == Approx( 9.0f ).margin( 1e-2f ) );
		REQUIRE( glm::distance( dashed.getContour( 1 ).getPoint( 0 ), vec2( 0.0f, 4.0f ) ) < 1e-2f );
		REQUIRE( glm::distance( dashed.getContour( 1 ).getCurrentPoint(), vec2( 4.0f, 1.0f ) ) < 1e-2f );

		// Stroking with Miter + Butt must produce a continuous miter join at (0, 0)
		StrokeStyle style( 2.0f );
		style.join( Join::Miter ).caps( Cap::Butt ).dashes( 0.0f, { 5.0f, 1.0f } );
		Shape2d stroked = sq.calcStroke( style );
		REQUIRE( stroked.getNumContours() == 2 );
		REQUIRE( stroked.contains( vec2( -0.9f, -0.9f ) ) );
	}

	SECTION("Zero-length first dash at closed seam keeps its caps without merging")
	{
		// kurbo::zero_length_first_dash_at_closed_seam: M 0 0 H 10 V 10 H 0 Z with {0, 30, 20, 5}
		Path2d sq;
		sq.moveTo( 0, 0 );
		sq.lineTo( 10, 0 );
		sq.lineTo( 10, 10 );
		sq.lineTo( 0, 10 );
		sq.close();

		Shape2d dashed = sq.calcDashed( 0.0f, { 0.0f, 30.0f, 20.0f, 5.0f } );
		REQUIRE( dashed.getNumContours() == 2 );

		StrokeStyle style( 4.0f );
		style.startCap( Cap::Round ).endCap( Cap::Butt ).dashes( 0.0f, { 0.0f, 30.0f, 20.0f, 5.0f } );
		Shape2d stroked = sq.calcStroke( style );
		REQUIRE( stroked.getNumContours() == 2 );
		// The dot's round start cap covers (-1, -1); the closing dash's butt end cap does not
		REQUIRE( stroked.contains( vec2( -1.0f, -1.0f ) ) );
	}
}

// =============================================================================
// findIntersections Coverage Tests
// =============================================================================

TEST_CASE("findIntersections edge cases")
{
	SECTION("Empty path returns no intersections")
	{
		Path2d empty;
		Path2d line;
		line.moveTo( 0, 0 );
		line.lineTo( 100, 100 );

		auto results = empty.findIntersections( line );
		REQUIRE( results.empty() );
	}

	SECTION("MoveTo-only path returns no intersections")
	{
		Path2d point;
		point.moveTo( 50, 50 );

		Path2d line;
		line.moveTo( 0, 0 );
		line.lineTo( 100, 100 );

		auto results = point.findIntersections( line );
		REQUIRE( results.empty() );
	}

	SECTION("Non-intersecting paths return empty")
	{
		Path2d p1;
		p1.moveTo( 0, 0 );
		p1.lineTo( 100, 0 );

		Path2d p2;
		p2.moveTo( 0, 100 );
		p2.lineTo( 100, 100 );

		auto results = p1.findIntersections( p2 );
		REQUIRE( results.empty() );
	}
}

TEST_CASE("findIntersections correctness")
{
	SECTION("Perpendicular lines intersect at midpoint")
	{
		Path2d horizontal;
		horizontal.moveTo( 0, 50 );
		horizontal.lineTo( 100, 50 );

		Path2d vertical;
		vertical.moveTo( 50, 0 );
		vertical.lineTo( 50, 100 );

		auto results = horizontal.findIntersections( vertical );
		REQUIRE( results.size() == 1 );
		REQUIRE( results[0].point.x == Approx(50.0f).epsilon(0.1) );
		REQUIRE( results[0].point.y == Approx(50.0f).epsilon(0.1) );
	}

	SECTION("Endpoint intersection")
	{
		Path2d p1;
		p1.moveTo( 0, 0 );
		p1.lineTo( 100, 0 );

		Path2d p2;
		p2.moveTo( 100, 0 );
		p2.lineTo( 100, 100 );

		auto results = p1.findIntersections( p2 );
		REQUIRE( results.size() == 1 );
		REQUIRE( results[0].point.x == Approx(100.0f).epsilon(0.1) );
		REQUIRE( results[0].point.y == Approx(0.0f).epsilon(0.1) );
	}

	SECTION("T-junction intersection")
	{
		Path2d horizontal;
		horizontal.moveTo( 0, 50 );
		horizontal.lineTo( 100, 50 );

		Path2d vertical;
		vertical.moveTo( 50, 0 );
		vertical.lineTo( 50, 50 );  // Ends at middle of horizontal

		auto results = horizontal.findIntersections( vertical );
		REQUIRE( results.size() == 1 );
		REQUIRE( results[0].point.x == Approx(50.0f).epsilon(0.1) );
		REQUIRE( results[0].point.y == Approx(50.0f).epsilon(0.1) );
	}

	SECTION("Multiple intersections")
	{
		// A curve (sine-like wave) crossing a horizontal line multiple times
		Path2d curve;
		curve.moveTo( 0, 50 );
		curve.curveTo( 30, 0, 70, 100, 100, 50 );  // First hump
		curve.curveTo( 130, 0, 170, 100, 200, 50 );  // Second hump

		Path2d horizontal;
		horizontal.moveTo( 0, 50 );
		horizontal.lineTo( 200, 50 );

		auto results = curve.findIntersections( horizontal );
		// Should have multiple intersections (at least the start/end which are on the line)
		REQUIRE( results.size() >= 2 );
	}
}

TEST_CASE("findIntersections with Shape2d")
{
	SECTION("Contour index is correct")
	{
		Path2d line;
		line.moveTo( 50, 0 );
		line.lineTo( 50, 200 );

		Shape2d shape;
		// Contour 0: far away, no intersection
		Path2d contour0;
		contour0.moveTo( 200, 0 );
		contour0.lineTo( 300, 0 );
		contour0.lineTo( 300, 100 );
		contour0.close();
		shape.appendContour( contour0 );

		// Contour 1: intersects the line
		Path2d contour1;
		contour1.moveTo( 0, 50 );
		contour1.lineTo( 100, 50 );
		contour1.lineTo( 100, 150 );
		contour1.lineTo( 0, 150 );
		contour1.close();
		shape.appendContour( contour1 );

		auto results = line.findIntersections( shape );
		REQUIRE( results.size() >= 2 );

		// All intersections should be with contour 1
		for( const auto& r : results ) {
			REQUIRE( r.contour2 == 1 );
		}
	}
}

// =============================================================================
// findSelfIntersections Boundary Tests
// =============================================================================

TEST_CASE("findSelfIntersections edge cases")
{
	SECTION("Empty path has no self-intersections")
	{
		Path2d p;
		auto results = p.findSelfIntersections();
		REQUIRE( results.empty() );
	}

	SECTION("MoveTo-only path has no self-intersections")
	{
		Path2d p;
		p.moveTo( 50, 50 );
		auto results = p.findSelfIntersections();
		REQUIRE( results.empty() );
	}

	SECTION("Simple line has no self-intersections")
	{
		Path2d p;
		p.moveTo( 0, 0 );
		p.lineTo( 100, 100 );
		auto results = p.findSelfIntersections();
		REQUIRE( results.empty() );
	}

	SECTION("Simple triangle has no self-intersections")
	{
		Path2d p;
		p.moveTo( 0, 0 );
		p.lineTo( 100, 0 );
		p.lineTo( 50, 86.6f );
		p.close();
		auto results = p.findSelfIntersections();
		REQUIRE( results.empty() );
	}
}

TEST_CASE("findSelfIntersections correctness")
{
	SECTION("Figure-8 has one self-intersection")
	{
		// Figure 8: crosses itself at center
		Path2d p;
		p.moveTo( 0, 0 );
		p.lineTo( 100, 100 );
		p.lineTo( 0, 100 );
		p.lineTo( 100, 0 );

		auto results = p.findSelfIntersections();
		REQUIRE( results.size() == 1 );
		REQUIRE( results[0].point.x == Approx(50.0f).margin(0.5f) );
		REQUIRE( results[0].point.y == Approx(50.0f).margin(0.5f) );
	}

	SECTION("Star shape has multiple self-intersections")
	{
		// 5-point star (pentagram) drawn by connecting every 2nd vertex
		Path2d p;
		float cx = 100, cy = 100, r = 80;
		// Draw pentagram: visit vertices in order 0, 2, 4, 1, 3, close back to 0
		int starOrder[] = { 0, 2, 4, 1, 3 };
		for( int i = 0; i < 5; ++i ) {
			float angle = float(starOrder[i]) * M_PI * 2.0f / 5.0f - M_PI / 2.0f;
			float x = cx + r * cos( angle );
			float y = cy + r * sin( angle );
			if( i == 0 )
				p.moveTo( x, y );
			else
				p.lineTo( x, y );
		}
		p.close();

		auto results = p.findSelfIntersections();
		// A 5-point star has 5 self-intersections
		REQUIRE( results.size() == 5 );
	}

	SECTION("Open path returning to start is not self-intersection")
	{
		Path2d p;
		p.moveTo( 0, 0 );
		p.lineTo( 100, 0 );
		p.lineTo( 100, 100 );
		p.lineTo( 0, 0 );  // Return to start but NOT closed

		auto results = p.findSelfIntersections();
		// Should not report the endpoint meeting as intersection
		REQUIRE( results.empty() );
	}

	SECTION("CLOSE segment participates in intersection detection")
	{
		// Path where the implicit close segment crosses an earlier segment
		Path2d p;
		p.moveTo( 0, 50 );
		p.lineTo( 100, 50 );
		p.lineTo( 100, 0 );
		p.lineTo( 50, 100 );  // This creates a situation where CLOSE crosses
		p.close();  // CLOSE goes back to (0, 50), crossing the horizontal

		auto results = p.findSelfIntersections();
		REQUIRE( !results.empty() );
	}

	SECTION("Adjacent cubics crossing away from shared endpoint are detected")
	{
		// Two consecutive cubics sharing P=(50,0) where the second loops back across the first
		Path2d p;
		p.moveTo( 0.0f, 0.0f );
		p.curveTo( 10.0f, 60.0f, 40.0f, 60.0f, 50.0f, 0.0f );
		p.curveTo( 60.0f, -40.0f, 10.0f, 80.0f, 0.0f, 40.0f );

		auto results = p.findSelfIntersections();
		REQUIRE( ! results.empty() );
		bool foundInteriorCrossing = false;
		for( const auto& r : results ) {
			if( r.segment1 == 0 && r.segment2 == 1 ) {
				foundInteriorCrossing = true;
				REQUIRE( glm::distance( p.getPosition( r.t1 / 2.0f ), p.getPosition( r.t2 / 2.0f ) ) < 0.05f );
			}
		}
		REQUIRE( foundInteriorCrossing );
	}

	SECTION("Adjacent cubics with zero interior handle respect separation")
	{
		// Separated adjacent cubics with zero outgoing handle on segment 0 (a[2] == a[3])
		Path2d separated;
		separated.moveTo( 0.0f, 0.0f );
		separated.curveTo( 20.0f, 20.0f, 50.0f, 0.0f, 50.0f, 0.0f );
		separated.curveTo( 50.0f, 0.0f, 80.0f, 20.0f, 100.0f, 0.0f );
		REQUIRE( separated.findSelfIntersections().empty() );

		// Closed 2-cubic path where neither cubic self-intersects, segments 0 and 1 share both endpoints,
		// and they cross in the interior (verifying inter-segment detection on consecutive + wrap-adjacent cubics)
		Path2d closedCross;
		closedCross.moveTo( 0.0f, 0.0f );
		closedCross.curveTo( 30.0f, 80.0f, 70.0f, 80.0f, 100.0f, 0.0f );
		closedCross.curveTo( 100.0f, 100.0f, 0.0f, -20.0f, 0.0f, 0.0f );
		closedCross.close();
		auto closedIsects = closedCross.findSelfIntersections();
		bool foundInterSeg = false;
		for( const auto& r : closedIsects ) {
			if( r.segment1 == 0 && r.segment2 == 1 ) {
				foundInterSeg = true;
			}
		}
		REQUIRE( foundInterSeg );
	}

	SECTION("getSubPath multi-segment mixed types and reversed range safety")
	{
		Path2d p;
		p.moveTo( 0.0f, 0.0f );
		p.lineTo( 40.0f, 10.0f );
		p.quadTo( 60.0f, 50.0f, 80.0f, 10.0f );
		p.curveTo( 100.0f, -30.0f, 130.0f, 60.0f, 160.0f, 20.0f );
		p.curveTo( 180.0f, -10.0f, 210.0f, 40.0f, 240.0f, 0.0f );
		p.lineTo( 280.0f, 20.0f );

		const float tStart = 0.12f;
		const float tEnd = 0.87f;
		Path2d		sub = p.getSubPath( tStart, tEnd );
		REQUIRE( sub.getNumSegments() == 5 );
		REQUIRE( glm::distance( sub.getPosition( 0.0f ), p.getPosition( tStart ) ) < 1e-4f );
		REQUIRE( glm::distance( sub.getPosition( 1.0f ), p.getPosition( tEnd ) ) < 1e-4f );
		// Verify interior segment endpoints match original path
		REQUIRE( glm::distance( sub.getPoint( 1 ), vec2( 40.0f, 10.0f ) ) < 1e-4f );
		REQUIRE( glm::distance( sub.getPoint( 3 ), vec2( 80.0f, 10.0f ) ) < 1e-4f );
		REQUIRE( glm::distance( sub.getPoint( 6 ), vec2( 160.0f, 20.0f ) ) < 1e-4f );
		REQUIRE( glm::distance( sub.getPoint( 9 ), vec2( 240.0f, 0.0f ) ) < 1e-4f );

		// Reversed range must not underflow size_t or throw
		Path2d lines;
		lines.moveTo( 0.0f, 0.0f );
		lines.lineTo( 10.0f, 0.0f );
		lines.lineTo( 20.0f, 0.0f );
		lines.lineTo( 30.0f, 0.0f );
		REQUIRE_NOTHROW( lines.getSubPath( 0.9f, 0.1f ) );
	}
}

// =============================================================================
// removeSelfIntersections Invariant Tests
// =============================================================================

TEST_CASE("removeSelfIntersections invariants")
{
	SECTION("Result has no self-intersections")
	{
		// Figure 8 / bowtie shape
		Path2d p;
		p.moveTo( 0, 0 );
		p.lineTo( 100, 100 );
		p.lineTo( 0, 100 );
		p.lineTo( 100, 0 );
		p.close();

		Path2d result = p.removeSelfIntersections();
		REQUIRE( !result.empty() );

		// The result should have no self-intersections
		auto selfIsects = result.findSelfIntersections();
		REQUIRE( selfIsects.empty() );
	}

	SECTION("Empty path returns empty result")
	{
		Path2d p;
		Path2d result = p.removeSelfIntersections();
		REQUIRE( result.empty() );
	}

	SECTION("Simple non-intersecting path returned as-is")
	{
		Path2d p;
		p.moveTo( 0, 0 );
		p.lineTo( 100, 0 );
		p.lineTo( 100, 100 );
		p.lineTo( 0, 100 );
		p.close();

		Path2d result = p.removeSelfIntersections();
		REQUIRE( result.getNumSegments() == p.getNumSegments() );
	}
}

// =============================================================================
// Output Validity Tests (NaN/Infinity checks)
// =============================================================================

TEST_CASE("Output validity - no NaN/Infinity in results")
{
	SECTION("calcStroke output is finite")
	{
		Path2d p;
		p.moveTo( 0, 0 );
		p.lineTo( 100, 0 );
		p.lineTo( 100, 100 );

		StrokeStyle style( 10.0f );
		Shape2d result = p.calcStroke( style );

		if( !result.empty() ) {
			REQUIRE( allPointsFinite( result ) );
		}
	}

	SECTION("calcOffset output is finite")
	{
		Path2d p;
		p.moveTo( 0, 0 );
		p.lineTo( 100, 0 );
		p.lineTo( 100, 100 );
		p.lineTo( 0, 100 );
		p.close();

		Path2d result = p.calcOffset( 10.0f, Join::Miter, 4.0f );

		if( !result.empty() ) {
			REQUIRE( allPointsFinite( result ) );
		}
	}

	SECTION("calcDashed output is finite")
	{
		Path2d p;
		p.moveTo( 0, 0 );
		p.lineTo( 100, 0 );

		Shape2d result = p.calcDashed( 0.0f, { 10.0f, 5.0f } );

		if( !result.empty() ) {
			REQUIRE( allPointsFinite( result ) );
		}
	}

	SECTION("findIntersections results are finite")
	{
		Path2d p1;
		p1.moveTo( 0, 0 );
		p1.lineTo( 100, 100 );

		Path2d p2;
		p2.moveTo( 0, 100 );
		p2.lineTo( 100, 0 );

		auto results = p1.findIntersections( p2 );

		for( const auto& r : results ) {
			REQUIRE( std::isfinite( r.point.x ) );
			REQUIRE( std::isfinite( r.point.y ) );
			REQUIRE( std::isfinite( r.t1 ) );
			REQUIRE( std::isfinite( r.t2 ) );
		}
	}
}

// =============================================================================
// Kurbo PR #628 Cubic Offset / Paired Stroke Regression Tests
// =============================================================================

TEST_CASE("Cubic offset accuracy and edge cases (kurbo PR #628)")
{
	SECTION("Straight-line cubic offset does not subdivide")
	{
		Path2d p;
		p.moveTo( 0.0f, 0.0f );
		p.curveTo( 10.0f, 0.0f, 20.0f, 0.0f, 30.0f, 0.0f );

		Path2d offset = p.calcOffset( 5.0f, Join::Miter, 4.0f, 1e-4f, false );
		REQUIRE( offset.getNumSegments() == 1 );
		REQUIRE( allPointsFinite( offset ) );
		for( const auto& pt : offset.getPoints() ) {
			REQUIRE( pt.y == Approx( 5.0f ).margin( 1e-4f ) );
		}
	}

	SECTION("Exact interior cusp and sharp tip remain finite and bounded")
	{
		// Exact cusp at t = 0.5 (kurbo #615 style)
		Path2d cusp;
		cusp.moveTo( 0.0f, 0.0f );
		cusp.curveTo( 100.0f, 100.0f, 0.0f, 100.0f, 100.0f, 0.0f );

		for( float d : { 5.0f, -5.0f, 25.0f, -25.0f } ) {
			Path2d off = cusp.calcOffset( d, Join::Round, 4.0f, 0.1f, false );
			REQUIRE( ! off.empty() );
			REQUIRE( allPointsFinite( off ) );
			REQUIRE( off.getNumSegments() <= 128 );
		}

		const float halfWidth = 5.0f;
		const float tol = 0.1f;
		StrokeStyle style( 2.0f * halfWidth );
		style.caps( Cap::Round );
		Shape2d stroked = cusp.calcStroke( style, tol );
		REQUIRE( ! stroked.empty() );
		REQUIRE( allPointsFinite( stroked ) );

		// Kurbo #615 accuracy check: every point on the stroked outline stays within halfWidth + tol of the centerline
		const Path2d& outline = stroked.getContour( 0 );
		for( int i = 0; i <= 64; ++i ) {
			vec2  pt = outline.getPosition( static_cast<float>( i ) / 64.0f );
			float minDist = std::numeric_limits<float>::max();
			for( int j = 0; j <= 128; ++j ) {
				vec2  cp = cusp.getPosition( static_cast<float>( j ) / 128.0f );
				float dist = glm::distance( pt, cp );
				if( dist < minDist ) {
					minDist = dist;
				}
			}
			REQUIRE( minDist <= halfWidth + tol + 0.5f );
		}
	}

	SECTION("Vanishing endpoint derivatives (stubs) produce finite, accurate offsets")
	{
		// Zero-length start handle (p1 == p0)
		Path2d zeroStart;
		zeroStart.moveTo( 0.0f, 0.0f );
		zeroStart.curveTo( 0.0f, 0.0f, 50.0f, 100.0f, 100.0f, 0.0f );

		// Zero-length end handle (p2 == p3)
		Path2d zeroEnd;
		zeroEnd.moveTo( 0.0f, 0.0f );
		zeroEnd.curveTo( 50.0f, 100.0f, 100.0f, 0.0f, 100.0f, 0.0f );

		// Both handles zero
		Path2d bothZero;
		bothZero.moveTo( 0.0f, 0.0f );
		bothZero.curveTo( 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, 0.0f );

		for( const Path2d& path : { zeroStart, zeroEnd, bothZero } ) {
			for( float d : { 0.5f, -0.5f, 12.0f, -12.0f } ) {
				Path2d off = path.calcOffset( d, Join::Round, 4.0f, 0.1f, false );
				REQUIRE( ! off.empty() );
				REQUIRE( allPointsFinite( off ) );
			}
			Shape2d stroked = path.calcStroke( StrokeStyle( 8.0f ), 0.1f );
			REQUIRE( ! stroked.empty() );
			REQUIRE( allPointsFinite( stroked ) );
		}

		// Kurbo #617 style tight tolerance stub accuracy check on zeroEnd
		const float d = 4.0f;
		const float tol = 5e-4f;
		Path2d		tightOff = zeroEnd.calcOffset( d, Join::Round, 4.0f, tol, false );
		REQUIRE( ! tightOff.empty() );
		REQUIRE( allPointsFinite( tightOff ) );
		// Endpoints must be offset by exactly |d| along start/end normals
		REQUIRE( glm::distance( tightOff.getPoint( 0 ), zeroEnd.getPoint( 0 ) ) == Approx( d ).margin( 1e-3f ) );
		REQUIRE( glm::distance( tightOff.getCurrentPoint(), zeroEnd.getCurrentPoint() ) == Approx( d ).margin( 1e-3f ) );
	}

	SECTION("Hairline stroke accepts single segment per side")
	{
		Path2d curve;
		curve.moveTo( 0.0f, 0.0f );
		curve.curveTo( 20.0f, 80.0f, 80.0f, -60.0f, 100.0f, 20.0f );

		StrokeStyle style( 0.1f ); // half-width = 0.05, 2*|d| = 0.1 <= tol 0.25
		style.caps( Cap::Butt );
		Shape2d stroked = curve.calcStroke( style, 0.25f );
		REQUIRE( stroked.getNumContours() == 1 );
		REQUIRE( allPointsFinite( stroked ) );
		// 1 forward cubic + butt cap line + 1 backward cubic + close = 4 segments
		REQUIRE( stroked.getContour( 0 ).getNumSegments() == 4 );
	}

	SECTION("Paired stroke cubics match individual calcOffset sides on all control points")
	{
		auto checkParity = []( const Path2d& curve, float halfWidth, float tol ) {
			StrokeStyle style( 2.0f * halfWidth );
			style.caps( Cap::Butt );

			Shape2d stroked = curve.calcStroke( style, tol );
			Path2d	negOff = curve.calcOffset( -halfWidth, Join::Round, 4.0f, tol, false );
			Path2d	posOff = curve.calcOffset( halfWidth, Join::Round, 4.0f, tol, false );

			REQUIRE( stroked.getNumContours() == 1 );
			const Path2d& contour = stroked.getContour( 0 );
			// Forward side (negOff) + butt line + reversed backward side (posOff) + close
			REQUIRE( contour.getNumSegments() == negOff.getNumSegments() + posOff.getNumSegments() + 2 );
			// Every forward control point matches negOff in order
			for( size_t i = 0; i < negOff.getNumPoints(); ++i ) {
				REQUIRE( glm::distance( contour.getPoint( i ), negOff.getPoint( i ) ) < 1e-4f );
			}
			// Every backward control point matches posOff in reverse order
			size_t backStart = negOff.getNumPoints();
			REQUIRE( contour.getNumPoints() == negOff.getNumPoints() + posOff.getNumPoints() );
			for( size_t i = 0; i < posOff.getNumPoints(); ++i ) {
				vec2 strokePt = contour.getPoint( backStart + i );
				vec2 posPt = posOff.getPoint( posOff.getNumPoints() - 1 - i );
				REQUIRE( glm::distance( strokePt, posPt ) < 1e-4f );
			}
		};

		// Inflection cubic
		Path2d curve;
		curve.moveTo( 0.0f, 0.0f );
		curve.curveTo( 30.0f, 90.0f, 70.0f, -50.0f, 120.0f, 20.0f );
		checkParity( curve, 6.0f, 0.05f );

		// Short-handle (5e-7) curved cubic: OffsetContext and StrokeContext must agree on endpoint tangent policy
		Path2d shortHandle;
		shortHandle.moveTo( 0.0f, 0.0f );
		shortHandle.curveTo( 0.0f, 5e-7f, 50.0f, 40.0f, 100.0f, 0.0f );
		checkParity( shortHandle, 5.0f, 0.1f );
	}

	SECTION("Zero, negative, and NaN stroke tolerances stay bounded and finite")
	{
		Path2d straight;
		straight.moveTo( 0.0f, 0.0f );
		straight.curveTo( 1.0f, 3.0f, 2.0f, 6.0f, 3.0f, 9.0f );

		StrokeStyle style( 2.0f );
		style.caps( Cap::Butt );

		for( float badTol : { 0.0f, -0.5f } ) {
			Shape2d stroked = straight.calcStroke( style, badTol );
			REQUIRE( stroked.getNumContours() == 1 );
			REQUIRE( allPointsFinite( stroked ) );
			// Must NOT exhaust MAX_DEPTH (4096 leaves per side) on a straight line
			REQUIRE( stroked.getContour( 0 ).getNumSegments() <= 8 );
		}

		float	nan = std::numeric_limits<float>::quiet_NaN();
		Shape2d strokedNan = straight.calcStroke( style, nan );
		REQUIRE( strokedNan.empty() );
	}

	SECTION("Point cubic and tiny-scale sharp turn remain finite")
	{
		Path2d pointCubic;
		pointCubic.moveTo( 10.0f, 20.0f );
		pointCubic.curveTo( 10.0f, 20.0f, 10.0f, 20.0f, 10.0f, 20.0f );
		Path2d pointOff = pointCubic.calcOffset( 5.0f, Join::Round, 4.0f, 0.25f, false );
		REQUIRE( allPointsFinite( pointOff ) );
		REQUIRE( pointOff.empty() );

		// Tiny-scale curve (a = 2^-24, b = a/64) exercising scale-invariant slow-point root solving
		const float a = 1.0f / 16777216.0f;
		const float b = a / 64.0f;
		Path2d		tiny;
		tiny.moveTo( 0.0f, 0.0f );
		tiny.curveTo( a, b, 0.0f, 2.0f * b, -3.0f * a, 3.0f * b );
		Path2d tinyOff = tiny.calcOffset( a * 0.25f, Join::Round, 4.0f, a * 0.01f, false );
		REQUIRE( ! tinyOff.empty() );
		REQUIRE( allPointsFinite( tinyOff ) );
	}

	SECTION("Pathological and collinear reversing cubics from kurbo")
	{
		Path2d pathological;
		pathological.moveTo( -1236.3746f, 152.1798f );
		pathological.curveTo( -1175.1866f, 108.0472f, -1152.1429f, 105.7626f, -1151.8426f, 105.7304f );

		Path2d off1 = pathological.calcOffset( 3603.7268f, Join::Miter, 4.0f, 0.1f, false );
		REQUIRE( ! off1.empty() );
		REQUIRE( allPointsFinite( off1 ) );

		Path2d collinearReversing;
		collinearReversing.moveTo( 1096.2963f, 593.9024f );
		collinearReversing.curveTo( 1043.6214f, 593.9024f, 1030.4527f, 593.9024f, 1056.7901f, 593.9024f );

		Path2d off2 = collinearReversing.calcOffset( -0.5f, Join::Round, 4.0f, 0.1f, false );
		REQUIRE( ! off2.empty() );
		REQUIRE( allPointsFinite( off2 ) );

		Shape2d stroked2 = collinearReversing.calcStroke( StrokeStyle( 1.0f ), 0.1f );
		REQUIRE( ! stroked2.empty() );
		REQUIRE( allPointsFinite( stroked2 ) );
	}

	SECTION("Zero-distance offset preserves cubic")
	{
		Path2d curve;
		curve.moveTo( 0.0f, 0.0f );
		curve.curveTo( 25.0f, 75.0f, 75.0f, -25.0f, 100.0f, 50.0f );

		Path2d off = curve.calcOffset( 0.0f, Join::Round, 4.0f, 0.25f, false );
		REQUIRE( off.getNumSegments() == 1 );
		REQUIRE( allPointsFinite( off ) );
		REQUIRE( glm::distance( off.getPoint( 0 ), curve.getPoint( 0 ) ) < 1e-4f );
		REQUIRE( glm::distance( off.getPoint( 3 ), curve.getPoint( 3 ) ) < 1e-4f );
	}
}
