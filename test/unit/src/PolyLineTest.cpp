#include "cinder/app/App.h"
#include "cinder/BSpline.h"
#include "cinder/GeomIo.h"
#include "cinder/PolyLine.h"
#include "cinder/Triangulate.h"

#include "catch.hpp"


using namespace ci;
using namespace ci::app;
using namespace std;

TEST_CASE("PolyLine2f")
{
	SECTION("reverse")
	{
		vector<vec2> input( { vec2( 1, 2 ), vec2( 3, 4 ) } );
		PolyLine2f p1( input );

		p1.reverse();
		CHECK( p1.getPoints()[0] == input[1] );
		CHECK( p1.getPoints()[1] == input[0] );

		PolyLine2f p2 = p1.reversed();
		CHECK( p2.getPoints()[0] == input[0] );
		CHECK( p2.getPoints()[1] == input[1] );
	}

	SECTION("Orientation")
	{
		SECTION("Just two points")
		{
			vector<vec2> input({
				vec2( 294.641, 105.359 ),
				vec2( 387.617, 12.3833 ),
			});

			PolyLine2f p1 = PolyLine2f( input );
			bool colinear;
			REQUIRE_FALSE( p1.isClockwise() );
			REQUIRE_FALSE( p1.isClockwise( &colinear ) );
			REQUIRE( colinear );

			REQUIRE_FALSE( p1.isCounterclockwise() );
			REQUIRE_FALSE( p1.isCounterclockwise( &colinear ) );
			REQUIRE( colinear );
		}

		SECTION("Three in a row")
		{
			vector<vec2> input({
				vec2( 0, 0 ),
				vec2( 100, 0 ),
				vec2( -29, 0 )
			});
			PolyLine2f p1 = PolyLine2f( input );
			bool colinear;

			REQUIRE_FALSE( p1.isClockwise() );
			REQUIRE_FALSE( p1.isClockwise( &colinear ) );
			REQUIRE( colinear );

			REQUIRE_FALSE( p1.isCounterclockwise() );
			REQUIRE_FALSE( p1.isCounterclockwise( &colinear ) );
			REQUIRE( colinear );
		}

		SECTION("Open polygon")
		{
			vector<vec2> input({
				vec2( 294.641, 105.359 ),
				vec2( 387.617, 12.3833 ),
				vec2( 412.967, 2.96674 ),
				vec2( 417.987, -7.98667 ),
				vec2( 386.023, -94.0354 )
			});

			bool colinear;

			PolyLine2f p1 = PolyLine2f( input );

			REQUIRE( p1.isClockwise() );
			REQUIRE( p1.isClockwise( &colinear ) );
			REQUIRE_FALSE( colinear );

			reverse( input.begin(), input.end() );
			PolyLine2f p2 = PolyLine2f( input );

			REQUIRE_FALSE( p2.isClockwise() );
			REQUIRE_FALSE( p2.isClockwise( &colinear ) );
			REQUIRE_FALSE( colinear );
		}

		SECTION( "Repeated extreme vertex" )
		{
			PolyLine2f p( { vec2( 2, 0 ), vec2( 0, 0 ), vec2( 0, 0 ), vec2( 0, 1 ), vec2( 2, 1 ) } );
			bool colinear;
			CHECK( p.isClockwise( &colinear ) );
			CHECK_FALSE( colinear );
			CHECK( p.reversed().isCounterclockwise( &colinear ) );
			CHECK_FALSE( colinear );
		}

		SECTION( "Repeated closing vertex" )
		{
			PolyLine2f p( { vec2( 0, 0 ), vec2( 2, 0 ), vec2( 0, 1 ), vec2( 0, 0 ), vec2( 0, 0 ) } );
			CHECK( p.isCounterclockwise() );
		}

		SECTION( "All vertices coincide" )
		{
			PolyLine2f p( vector<vec2>( 4, vec2( 1, 2 ) ) );
			bool colinear;
			CHECK_FALSE( p.isClockwise( &colinear ) );
			CHECK( colinear );
			CHECK_FALSE( p.isCounterclockwise() );
		}

		SECTION("Closed polygon")
		{
			vector<vec2> input({
				vec2( 294.641, 105.359 ),
				vec2( 387.617, 12.3833 ),
				vec2( 412.967, 2.96674 ),
				vec2( 417.987, -7.98667 ),
				vec2( 386.023, -94.0354 ),
				vec2( 294.641, 105.359 )
			});
			bool colinear;

			PolyLine2f p1 = PolyLine2f( input );

			REQUIRE( p1.isClockwise() );
			REQUIRE( p1.isClockwise( &colinear ) );
			REQUIRE_FALSE( colinear );

			reverse( input.begin(), input.end() );
			PolyLine2f p2 = PolyLine2f( input );

			REQUIRE_FALSE( p2.isClockwise() );
			REQUIRE_FALSE( p2.isClockwise( &colinear ) );
			REQUIRE_FALSE( colinear );
		}
	}

	SECTION("contains")
	{
		SECTION("simple polygon")
		{
			// Square
			PolyLine2f poly( { vec2( 0, 0 ), vec2( 0, 1 ), vec2( 1, 1 ), vec2( 1, 0 ), vec2( 0, 0 ) } );

			SECTION("points inside")
			{
				CHECK( poly.contains( vec2( 0.25, 0.5 ) ) );
				CHECK( poly.contains( vec2( 0.5, 0.25 ) ) );
			}

			SECTION("point outside")
			{
				CHECK_FALSE( poly.contains( vec2( -0.5, 0.25 ) ) );
			}

			SECTION("point on vertex")
			{
				CHECK_FALSE( poly.contains( vec2( 0, 0 ) ) );
			}

			SECTION("point on edge")
			{
				CHECK_FALSE( poly.contains( vec2( 0, 0.5 ) ) );
			}
		}

		SECTION("self intersecting polygon")
		{
			// Infinity sign: |><|
			PolyLine2f poly( { vec2( 0, 0 ), vec2( 0, 1 ), vec2( 1, 0 ), vec2( 1, 1 ), vec2( 0, 0 ) } );

			SECTION("point inside")
			{
				CHECK( poly.contains( vec2( 0.25, 0.5 ) ) );
			}

			SECTION("point outside")
			{
				CHECK_FALSE( poly.contains( vec2( 0.5, 0.25 ) ) );
			}

			SECTION("point on vertex")
			{
				CHECK_FALSE( poly.contains( vec2( 0, 1 ) ) );
			}

			SECTION("point on edge")
			{
				CHECK_FALSE( poly.contains( vec2( 0.25, 0.25 ) ) );
			}
		}
	}

	SECTION("calcCentroid")
	{
		PolyLine2f poly( { vec2( 0, 0 ), vec2( 0, 1 ), vec2( 1, 1 ), vec2( 1, 0 ) } );

		CHECK( poly.calcCentroid() == vec2( 0.5, 0.5 ) );
	}
}

TEST_CASE( "PolyLine area and centroid after translation", "[PolyLine]" )
{
	SECTION( "Clockwise square" )
	{
		PolyLine2f poly( { vec2( 0, 0 ), vec2( 0, 1 ), vec2( 1, 1 ), vec2( 1, 0 ) }, true );
		const vec2 offset( 10000 );
		poly.offset( offset );

		CHECK( poly.calcArea() == 1.0 );
		CHECK( poly.calcCentroid() == offset + vec2( 0.5f ) );
	}

	SECTION( "Concave polygon with a repeated end point" )
	{
		// A 6-by-6 square with a 3-by-3 corner removed.
		PolyLine2d poly( { dvec2( 6, 0 ), dvec2( 6, 3 ), dvec2( 3, 3 ), dvec2( 3, 6 ),
			dvec2( 0, 6 ), dvec2( 0, 0 ), dvec2( 6, 0 ) }, true );
		const dvec2 offset( 1e9 );
		poly.offset( offset );

		CHECK( poly.calcArea() == 27.0 );
		CHECK( poly.calcCentroid() == offset + dvec2( 2.5 ) );
	}
}

TEST_CASE("Triangulator")
{
	SECTION("addPolyLine raw pointer triangulates square accurately")
	{
		const vec2 square[4] = {
			vec2( 0.0f, 0.0f ),
			vec2( 10.0f, 0.0f ),
			vec2( 10.0f, 10.0f ),
			vec2( 0.0f, 10.0f )
		};

		Triangulator tri;
		tri.addPolyLine( square, 4 );
		TriMesh mesh = tri.calcMesh();

		REQUIRE( mesh.getNumVertices() == 4 );
		REQUIRE( mesh.getNumTriangles() == 2 );

		const vec2* verts = mesh.getPositions<2>();
		const auto& indices = mesh.getIndices();
		float		totalArea = 0.0f;
		for( size_t i = 0; i < indices.size(); i += 3 ) {
			const vec2& a = verts[indices[i]];
			const vec2& b = verts[indices[i + 1]];
			const vec2& c = verts[indices[i + 2]];
			totalArea += 0.5f * std::abs( ( b.x - a.x ) * ( c.y - a.y ) - ( c.x - a.x ) * ( b.y - a.y ) );
		}
		REQUIRE( totalArea == Approx( 100.0f ).margin( 1e-3f ) );

		// Bounding box must match [0, 10] x [0, 10]
		vec2 minPt = verts[0];
		vec2 maxPt = verts[0];
		for( size_t i = 1; i < mesh.getNumVertices(); ++i ) {
			minPt = glm::min( minPt, verts[i] );
			maxPt = glm::max( maxPt, verts[i] );
		}
		REQUIRE( minPt.x == Approx( 0.0f ).margin( 1e-4f ) );
		REQUIRE( minPt.y == Approx( 0.0f ).margin( 1e-4f ) );
		REQUIRE( maxPt.x == Approx( 10.0f ).margin( 1e-4f ) );
		REQUIRE( maxPt.y == Approx( 10.0f ).margin( 1e-4f ) );
	}

	SECTION("Empty and null inputs do not crash")
	{
		Triangulator tri;
		tri.addPolyLine( static_cast<const vec2*>( nullptr ), 4 );
		tri.addPolyLine( static_cast<const vec2*>( nullptr ), 0 );
		tri.addPath( Path2d() );
		TriMesh mesh = tri.calcMesh();
		REQUIRE( mesh.getNumVertices() == 0 );
		REQUIRE( mesh.getNumTriangles() == 0 );

		TriMeshRef meshRef = tri.createMesh();
		REQUIRE( meshRef->getNumVertices() == 0 );
		REQUIRE( meshRef->getNumTriangles() == 0 );
	}
}

TEST_CASE("geom::ExtrudeSpline")
{
	// Closed square made of straight segments (same tangent at both endpoints of each edge)
	Shape2d square;
	square.moveTo( -1.0f, -1.0f );
	square.lineTo( 1.0f, -1.0f );
	square.lineTo( 1.0f, 1.0f );
	square.lineTo( -1.0f, 1.0f );
	square.close();

	std::vector<vec3> splinePts = {
		vec3( 0.0f, 0.0f, 0.0f ),
		vec3( 0.0f, 0.0f, 5.0f ),
		vec3( 0.0f, 1.0f, 10.0f ),
		vec3( 0.0f, 1.0f, 15.0f )
	};
	BSpline3f spline( splinePts, 3, false, true );

	SECTION("Straight-segment shape extrudes cleanly without OOB tangent read")
	{
		TriMesh mesh( geom::ExtrudeSpline( square, spline, 4 ) );
		REQUIRE( mesh.getNumVertices() > 0 );
		REQUIRE( mesh.getNumTriangles() > 0 );

		// Every index must be in-bounds and every position/normal must be finite
		const auto& indices = mesh.getIndices();
		for( uint32_t idx : indices ) {
			REQUIRE( idx < mesh.getNumVertices() );
		}
		const vec3* positions = mesh.getPositions<3>();
		const auto& normals = mesh.getNormals();
		REQUIRE( normals.size() == mesh.getNumVertices() );
		for( size_t i = 0; i < mesh.getNumVertices(); ++i ) {
			REQUIRE( std::isfinite( positions[i].x ) );
			REQUIRE( std::isfinite( positions[i].y ) );
			REQUIRE( std::isfinite( positions[i].z ) );
			REQUIRE( std::isfinite( normals[i].x ) );
			REQUIRE( std::isfinite( normals[i].y ) );
			REQUIRE( std::isfinite( normals[i].z ) );
		}
	}

	SECTION("backCap without frontCap references back-cap vertices, not extrusion vertices")
	{
		// Extrude (linear) with frontCap(false), backCap(true)
		TriMesh linearMesh( geom::Extrude( square, 10.0f ).frontCap( false ).backCap( true ) );
		REQUIRE( linearMesh.getNumVertices() > 0 );
		REQUIRE( linearMesh.getNumTriangles() >= 2 );
		const vec3* linearPos = linearMesh.getPositions<3>();
		const auto& linearIdx = linearMesh.getIndices();
		// First two triangles are the back cap, whose vertices all lie at z = -5.0f
		for( size_t i = 0; i < 6; ++i ) {
			REQUIRE( linearIdx[i] < linearMesh.getNumVertices() );
			REQUIRE( linearPos[linearIdx[i]].z == Approx( -5.0f ).margin( 1e-4f ) );
		}

		// ExtrudeSpline with frontCap(false), backCap(true)
		TriMesh splineMesh( geom::ExtrudeSpline( square, spline, 4 ).frontCap( false ).backCap( true ) );
		REQUIRE( splineMesh.getNumVertices() > 0 );
		REQUIRE( splineMesh.getNumTriangles() >= 2 );
		const vec3* splinePos = splineMesh.getPositions<3>();
		const auto& splineIdx = splineMesh.getIndices();
		const auto& splineNorms = splineMesh.getNormals();
		// Back cap vertices are at the start of the vertex buffer (indices < 4) with consistent back-cap normal
		vec3 expectedBackNormal = splineNorms[0];
		for( size_t i = 0; i < 6; ++i ) {
			REQUIRE( splineIdx[i] < 4 );
			REQUIRE( glm::length( splineNorms[splineIdx[i]] - expectedBackNormal ) < 1e-4f );
			REQUIRE( std::isfinite( splinePos[splineIdx[i]].z ) );
		}
	}

	SECTION("Changing subdivisions after construction rebuilds spline frames")
	{
		// Increasing subdivisions past initial count must not overrun mSplineFrames
		TriMesh increased( geom::ExtrudeSpline( square, spline, 4 ).subdivisions( 8 ) );
		REQUIRE( increased.getNumVertices() > 0 );
		REQUIRE( increased.getNumTriangles() > 0 );
		for( uint32_t idx : increased.getIndices() ) {
			REQUIRE( idx < increased.getNumVertices() );
		}

		// Decreasing subdivisions must still span the full spline up to spline.getPosition(1.0f)
		TriMesh decreased( geom::ExtrudeSpline( square, spline, 6 ).caps( false ).subdivisions( 2 ) );
		REQUIRE( decreased.getNumVertices() > 0 );
		const vec3* pos = decreased.getPositions<3>();
		float		maxZ = pos[0].z;
		for( size_t i = 1; i < decreased.getNumVertices(); ++i ) {
			maxZ = std::max( maxZ, pos[i].z );
		}
		REQUIRE( maxZ == Approx( spline.getPosition( 1.0f ).z ).margin( 1.5f ) );
	}

	SECTION("Empty shape and empty contour produce finite geometry")
	{
		Shape2d emptyContourShape;
		emptyContourShape.appendContour( Path2d() );

		TriMesh linearEmpty( geom::Extrude( emptyContourShape, 10.0f ) );
		REQUIRE( linearEmpty.getNumVertices() == 0 );
		REQUIRE( linearEmpty.getNumTriangles() == 0 );

		TriMesh splineEmpty( geom::ExtrudeSpline( emptyContourShape, spline, 4 ) );
		REQUIRE( splineEmpty.getNumVertices() == 0 );
		REQUIRE( splineEmpty.getNumTriangles() == 0 );

		// Mixing an empty contour with a valid square contour keeps cap UVs finite
		Shape2d mixedShape;
		mixedShape.appendContour( Path2d() );
		mixedShape.appendContour( square.getContour( 0 ) );
		TriMesh splineMixed( geom::ExtrudeSpline( mixedShape, spline, 4 ) );
		REQUIRE( splineMixed.getNumVertices() > 0 );
		const vec3* uvs = splineMixed.getTexCoords0<3>();
		for( size_t i = 0; i < splineMixed.getNumVertices(); ++i ) {
			REQUIRE( std::isfinite( uvs[i].x ) );
			REQUIRE( std::isfinite( uvs[i].y ) );
			REQUIRE( std::isfinite( uvs[i].z ) );
		}
	}
}

