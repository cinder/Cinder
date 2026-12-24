#include "cinder/GeomIo.h"
#include "cinder/TriMesh.h"

#include "catch.hpp"

#include <cmath>
#include <iterator>
#include <limits>
#include <vector>

using namespace ci;
using namespace std;

namespace {

bool isFiniteVec3( const vec3 &v )
{
	return std::isfinite( v.x ) && std::isfinite( v.y ) && std::isfinite( v.z );
}

//! Verifies that every vertex has finite unit bitangents orthogonal to normals and tangents (when tangent is non-zero).
void requireOrthonormalBitangents( const vector<vec3> &normals, const vector<vec3> &tangents, const vector<vec3> &bitangents )
{
	REQUIRE( bitangents.size() == normals.size() );
	for( size_t i = 0; i < bitangents.size(); ++i ) {
		const vec3 &b = bitangents[i];
		REQUIRE( isFiniteVec3( b ) );
		REQUIRE( length( b ) == Approx( 1.0f ).margin( 1e-4f ) );

		if( isFiniteVec3( normals[i] ) && length( normals[i] ) > 0.0f ) {
			const vec3 n = normalize( normals[i] );
			REQUIRE( std::abs( dot( n, b ) ) < 1e-4f );
		}
		if( i < tangents.size() && isFiniteVec3( tangents[i] ) && length( tangents[i] ) > 0.5f ) {
			REQUIRE( std::abs( dot( normalize( tangents[i] ), b ) ) < 1e-4f );
		}
	}
}

//! Verifies that every triangle's tangent and bitangent align with the triangle's +u and +v directions.
void requireUvAlignment( const TriMesh &mesh )
{
	const vec3 *pos = mesh.getPositions<3>();
	const vec2 *uv = mesh.getTexCoords0<2>();
	const auto &normals = mesh.getNormals();
	const auto &tangents = mesh.getTangents();
	const auto &bitangents = mesh.getBitangents();
	const auto &indices = mesh.getIndices();

	REQUIRE( tangents.size() == mesh.getNumVertices() );
	REQUIRE( bitangents.size() == mesh.getNumVertices() );

	for( size_t t = 0; t + 2 < indices.size(); t += 3 ) {
		uint32_t i0 = indices[t], i1 = indices[t + 1], i2 = indices[t + 2];
		vec3 dp1 = pos[i1] - pos[i0];
		vec3 dp2 = pos[i2] - pos[i0];
		vec2 duv1 = uv[i1] - uv[i0];
		vec2 duv2 = uv[i2] - uv[i0];
		float det = duv1.x * duv2.y - duv2.x * duv1.y;
		if( std::abs( det ) < 1e-6f )
			continue;

		float r = 1.0f / det;
		vec3 uDir = ( duv2.y * dp1 - duv1.y * dp2 ) * r;
		vec3 vDir = ( duv1.x * dp2 - duv2.x * dp1 ) * r;
		if( length( uDir ) < 1e-5f || length( vDir ) < 1e-5f )
			continue;

		for( uint32_t idx : { i0, i1, i2 } ) {
			const vec3 &n = normals[idx];
			const vec3 &tg = tangents[idx];
			const vec3 &bt = bitangents[idx];
			if( length( tg ) < 0.5f )
				continue;

			REQUIRE( dot( tg, uDir ) > 0.0f );
			REQUIRE( dot( bt, vDir ) > 0.0f );

			// Handedness sign of cross(N, T) vs B must match det / vDir orientation.
			float expectedSign = dot( cross( n, tg ), vDir ) < 0.0f ? -1.0f : 1.0f;
			REQUIRE( dot( cross( n, tg ), bt ) == Approx( expectedSign ).margin( 1e-3f ) );
		}
	}
}

} // anonymous namespace

TEST_CASE( "geom::Tangents", "[geom]" )
{
	SECTION( "Sphere (right-handed UV) produces orthonormal TBN without over-read" )
	{
		TriMesh mesh( geom::Sphere().subdivisions( 32 ) >> geom::Tangents() );
		REQUIRE( mesh.hasTangents() );
		REQUIRE( mesh.hasBitangents() );
		requireOrthonormalBitangents( mesh.getNormals(), mesh.getTangents(), mesh.getBitangents() );
		requireUvAlignment( mesh );
	}

	SECTION( "Cube (left-handed UV) produces bitangents aligned with +v" )
	{
		TriMesh mesh( geom::Cube() >> geom::Tangents() );
		REQUIRE( mesh.hasTangents() );
		REQUIRE( mesh.hasBitangents() );
		requireOrthonormalBitangents( mesh.getNormals(), mesh.getTangents(), mesh.getBitangents() );
		requireUvAlignment( mesh );

		// Confirm geom::Cube actually exercises left-handed UV orientation (cross(N, T) == -B).
		const auto &N = mesh.getNormals();
		const auto &T = mesh.getTangents();
		const auto &B = mesh.getBitangents();
		for( size_t i = 0; i < mesh.getNumVertices(); ++i )
			REQUIRE( dot( cross( N[i], T[i] ), B[i] ) == Approx( -1.0f ).margin( 1e-4f ) );
	}

	SECTION( "Requesting only BITANGENT without TANGENT succeeds" )
	{
		TriMesh::Format fmt = TriMesh::Format().positions( 3 ).normals().texCoords( 2 ).bitangents();
		TriMesh mesh( geom::Cube() >> geom::Tangents(), fmt );
		REQUIRE( ! mesh.hasTangents() );
		REQUIRE( mesh.hasBitangents() );
		REQUIRE( mesh.getBitangents().size() == mesh.getNumVertices() );
		for( const vec3 &b : mesh.getBitangents() ) {
			REQUIRE( isFiniteVec3( b ) );
			REQUIRE( length( b ) == Approx( 1.0f ).margin( 1e-4f ) );
		}
	}

	SECTION( "Nullable output pointers and 3D texCoords overloads" )
	{
		const vector<uint32_t> indices = { 0, 1, 2 };
		const vector<vec3> pos = { { 0, 0, 0 }, { 1, 0, 0 }, { 0, 1, 0 } };
		const vector<vec3> nrm = { { 0, 0, 1 }, { 0, 0, 1 }, { 0, 0, 1 } };
		const vector<vec2> uv2 = { { 0, 0 }, { 1, 0 }, { 0, 1 } };
		const vector<vec3> uv3 = { { 0, 0, 0.5f }, { 1, 0, 0.5f }, { 0, 1, 0.5f } };

		vector<vec3> B2, T3, B3, B3Direct;
		// Pre-populate to verify outputs are cleared rather than appended to.
		B2.assign( 5, vec3( 99.0f ) );
		B3Direct.assign( 5, vec3( 99.0f ) );

		geom::calculateTangents( indices.size(), indices.data(), pos.size(), pos.data(), nrm.data(), uv2.data(), nullptr, &B2 );
		REQUIRE( B2.size() == 3 );
		for( const vec3 &b : B2 )
			REQUIRE( length( b - vec3( 0, 1, 0 ) ) < 1e-5f );

		geom::calculateTangents( indices.size(), indices.data(), pos.size(), pos.data(), nrm.data(), uv3.data(), &T3, &B3 );
		geom::calculateBitangents( indices.size(), indices.data(), pos.size(), pos.data(), nrm.data(), T3.data(), uv3.data(), &B3Direct );
		REQUIRE( T3.size() == 3 );
		REQUIRE( B3.size() == 3 );
		REQUIRE( B3Direct.size() == 3 );
		for( size_t i = 0; i < 3; ++i ) {
			REQUIRE( length( T3[i] - vec3( 1, 0, 0 ) ) < 1e-5f );
			REQUIRE( length( B3[i] - vec3( 0, 1, 0 ) ) < 1e-5f );
			REQUIRE( length( B3Direct[i] - B3[i] ) < 1e-5f );
		}

		// Passing nullptr for both outputs or for resultBitangents must be a safe no-op.
		geom::calculateTangents( indices.size(), indices.data(), pos.size(), pos.data(), nrm.data(), uv2.data(), nullptr, nullptr );
		geom::calculateBitangents( indices.size(), indices.data(), pos.size(), pos.data(), nrm.data(), T3.data(), uv2.data(), nullptr );
	}

	SECTION( "Non-unit, extreme-scale, zero, and partial-NaN normals produce finite orthonormal frames" )
	{
		const vector<uint32_t> indices = { 0, 1, 2 };
		// Slanted triangle so accumulated +u has a non-zero component along the normal.
		const vector<vec3> pos = { { 0, 0, 0 }, { 1, 0, 0.5f }, { 0, 1, 0 } };
		const vector<vec2> uv  = { { 0, 0 }, { 1, 0 }, { 0, 1 } };

		const float scales[] = { 1e-25f, 0.5f, 1.0f, 2.0f, 1e25f };
		for( float s : scales ) {
			vector<vec3> nrm( 3, vec3( 0, 0, s ) );
			vector<vec3> T, B;
			geom::calculateTangents( indices.size(), indices.data(), pos.size(), pos.data(), nrm.data(), uv.data(), &T, &B );
			for( size_t i = 0; i < 3; ++i ) {
				REQUIRE( isFiniteVec3( T[i] ) );
				REQUIRE( length( T[i] ) == Approx( 1.0f ).margin( 1e-4f ) );
				REQUIRE( std::abs( dot( vec3( 0, 0, 1 ), T[i] ) ) < 1e-4f );
				REQUIRE( length( T[i] - vec3( 1, 0, 0 ) ) < 1e-4f );
			}
			requireOrthonormalBitangents( nrm, T, B );
		}

		// Partial-NaN and non-finite normals/tangents must never leak NaN into bitangents.
		const float nan = std::numeric_limits<float>::quiet_NaN();
		const float inf = std::numeric_limits<float>::infinity();
		const vec3 badNormals[] = {
			vec3( 0, 0, 0 ),
			vec3( nan, 1, 0 ),
			vec3( 1, nan, 0 ),
			vec3( 0, 1, nan ),
			vec3( inf, 1, 0 ),
			vec3( -inf, inf, 0 ),
		};
		for( const vec3 &bn : badNormals ) {
			vector<vec3> nrm( 3, bn );
			vector<vec3> T( 3, vec3( 0, 0, 1 ) );
			vector<vec3> B;
			geom::calculateBitangents( indices.size(), indices.data(), pos.size(), pos.data(), nrm.data(), T.data(), uv.data(), &B );
			REQUIRE( B.size() == 3 );
			for( const vec3 &b : B ) {
				REQUIRE( isFiniteVec3( b ) );
				REQUIRE( length( b ) == Approx( 1.0f ).margin( 1e-4f ) );
			}
		}
	}

	SECTION( "Degenerate UVs, subnormal determinants, and mirrored UV seams stay finite" )
	{
		const vector<uint32_t> indices = { 0, 1, 2 };
		const vector<vec3> pos = { { 0, 0, 0 }, { 1, 0, 0 }, { 0, 1, 0 } };
		const vector<vec3> nrm = { { 0, 0, 1 }, { 0, 0, 1 }, { 0, 0, 1 } };

		// Collapsed UVs (det == 0) and subnormal UVs (1 / det overflows to Inf).
		const vector<vec2> degenerateUvs[] = {
			{ { 0.5f, 0.5f }, { 0.5f, 0.5f }, { 0.5f, 0.5f } },
			{ { 0.0f, 0.0f }, { 1e-22f, 0.0f }, { 0.0f, 1e-22f } },
		};
		for( const auto &uv : degenerateUvs ) {
			vector<vec3> T, B;
			geom::calculateTangents( indices.size(), indices.data(), pos.size(), pos.data(), nrm.data(), uv.data(), &T, &B );
			requireOrthonormalBitangents( nrm, T, B );
		}

		// Mirrored seam: +u cancels at the shared vertex while +v agrees along +Y.
		const vector<uint32_t> seamIdx = { 0, 1, 2, 0, 2, 3 };
		const vector<vec3> seamPos = { { 0, 0, 0 }, { 1, 0, 0 }, { 0, 1, 0 }, { -1, 0, 0 } };
		const vector<vec3> seamNrm( 4, vec3( 0, 0, 1 ) );
		const vector<vec2> seamUv = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 0 } };
		vector<vec3> T, B;
		geom::calculateTangents( seamIdx.size(), seamIdx.data(), seamPos.size(), seamPos.data(), seamNrm.data(), seamUv.data(), &T, &B );
		requireOrthonormalBitangents( seamNrm, T, B );
		// Shared vertices 0 and 2 still recover +v (+Y) even when +u cancels.
		REQUIRE( length( B[0] - vec3( 0, 1, 0 ) ) < 1e-4f );
		REQUIRE( length( B[2] - vec3( 0, 1, 0 ) ) < 1e-4f );
	}

	SECTION( "Parallel normal and UV directions reject float32 cancellation residuals" )
	{
		// Normal parallel to +u along (1, 1, 0): float32 dot(n, u) ~= 0.99999994 leaves a ~5.96e-8 residual parallel to n.
		const vector<uint32_t> indices = { 0, 1, 2 };
		const vector<vec3> pos = { { 0, 0, 0 }, { 1, 1, 0 }, { 0, 0, 1 } };
		const vector<vec3> nrm( 3, vec3( 1, 1, 0 ) );
		const vector<vec2> uv  = { { 0, 0 }, { 1, 0 }, { 0, 1 } };

		vector<vec3> T, B;
		geom::calculateTangents( indices.size(), indices.data(), pos.size(), pos.data(), nrm.data(), uv.data(), &T, &B );
		for( size_t i = 0; i < 3; ++i ) {
			REQUIRE( length( T[i] ) == 0.0f );
		}
		requireOrthonormalBitangents( nrm, T, B );

		// Normal parallel to +v along (1, 1, 0) with zero tangent must also fall back orthogonally to n.
		const vector<vec2> uvSwapped = { { 0, 0 }, { 0, 1 }, { 1, 0 } };
		const vector<vec3> zeroT( 3, vec3( 0 ) );
		geom::calculateBitangents( indices.size(), indices.data(), pos.size(), pos.data(), nrm.data(), zeroT.data(), uvSwapped.data(), &B );
		requireOrthonormalBitangents( nrm, zeroT, B );

		// Out-of-range triangle indices are skipped safely.
		const vector<uint32_t> badIndices = { 0, 1, 99 };
		geom::calculateTangents( badIndices.size(), badIndices.data(), pos.size(), pos.data(), nrm.data(), uv.data(), &T, &B );
		REQUIRE( T.size() == 3 );
		REQUIRE( B.size() == 3 );
		requireOrthonormalBitangents( nrm, T, B );
	}
}

TEST_CASE( "TriMesh::recalculateTangents and recalculateBitangents", "[geom]" )
{
	SECTION( "Computes tangents and bitangents when tangents are initially absent" )
	{
		const TriMesh::Format noTangentsFmt = TriMesh::Format().positions( 3 ).normals().texCoords( 2 );
		for( bool useCube : { false, true } ) {
			TriMesh fromModifier = useCube
				? TriMesh( geom::Cube() >> geom::Tangents() )
				: TriMesh( geom::Sphere().subdivisions( 16 ) >> geom::Tangents() );

			TriMesh mesh = useCube ? TriMesh( geom::Cube(), noTangentsFmt ) : TriMesh( geom::Sphere().subdivisions( 16 ), noTangentsFmt );
			REQUIRE( ! mesh.hasTangents() );
			REQUIRE( ! mesh.hasBitangents() );
			REQUIRE( mesh.recalculateBitangents() );
			REQUIRE( mesh.hasTangents() );
			REQUIRE( mesh.hasBitangents() );
			requireUvAlignment( mesh );
			for( size_t i = 0; i < mesh.getNumVertices(); ++i ) {
				REQUIRE( length( mesh.getTangents()[i] - fromModifier.getTangents()[i] ) < 1e-5f );
				REQUIRE( length( mesh.getBitangents()[i] - fromModifier.getBitangents()[i] ) < 1e-5f );
			}
		}
	}
	SECTION( "Matches geom::Tangents on both right-handed and left-handed meshes" )
	{
		for( bool useCube : { false, true } ) {
			TriMesh fromModifier = useCube
				? TriMesh( geom::Cube() >> geom::Tangents() )
				: TriMesh( geom::Sphere().subdivisions( 16 ) >> geom::Tangents() );

			TriMesh fromTriMesh = useCube ? TriMesh( geom::Cube() ) : TriMesh( geom::Sphere().subdivisions( 16 ) );
			REQUIRE( fromTriMesh.recalculateBitangents() );
			REQUIRE( fromTriMesh.hasTangents() );
			REQUIRE( fromTriMesh.hasBitangents() );
			requireUvAlignment( fromTriMesh );

			REQUIRE( fromTriMesh.getTangents().size() == fromModifier.getTangents().size() );
			REQUIRE( fromTriMesh.getBitangents().size() == fromModifier.getBitangents().size() );
			for( size_t i = 0; i < fromTriMesh.getNumVertices(); ++i ) {
				REQUIRE( length( fromTriMesh.getTangents()[i] - fromModifier.getTangents()[i] ) < 1e-5f );
				REQUIRE( length( fromTriMesh.getBitangents()[i] - fromModifier.getBitangents()[i] ) < 1e-5f );
			}

			// Re-running with pre-existing tangents takes the calculateBitangents path and matches identically.
			REQUIRE( fromTriMesh.recalculateBitangents() );
			for( size_t i = 0; i < fromTriMesh.getNumVertices(); ++i )
				REQUIRE( length( fromTriMesh.getBitangents()[i] - fromModifier.getBitangents()[i] ) < 1e-5f );
		}
	}

	SECTION( "Falls back to right-handed cross(N, T) when UVs are absent but tangents exist" )
	{
		TriMesh mesh( TriMesh::Format().positions( 3 ).normals().tangents() );
		mesh.appendPosition( vec3( 0, 0, 0 ) );
		mesh.appendPosition( vec3( 1, 0, 0 ) );
		mesh.appendPosition( vec3( 0, 1, 0 ) );
		for( int i = 0; i < 3; ++i ) {
			mesh.appendNormal( vec3( 0, 0, 1 ) );
			mesh.appendTangent( vec3( 1, 0, 0 ) );
		}
		mesh.appendTriangle( 0, 1, 2 );

		REQUIRE( ! mesh.recalculateTangents() );
		REQUIRE( mesh.recalculateBitangents() );
		REQUIRE( mesh.getBitangents().size() == 3 );
		for( const vec3 &b : mesh.getBitangents() )
			REQUIRE( length( b - vec3( 0, 1, 0 ) ) < 1e-5f );
	}

	SECTION( "Rejects non-3D positions and short attribute streams safely" )
	{
		// 2D positions without tangents.
		TriMesh mesh2d( TriMesh::Format().positions( 2 ).normals().texCoords( 2 ) );
		mesh2d.appendPosition( vec2( 0, 0 ) );
		mesh2d.appendPosition( vec2( 1, 0 ) );
		mesh2d.appendPosition( vec2( 0, 1 ) );
		for( int i = 0; i < 3; ++i ) {
			mesh2d.appendNormal( vec3( 0, 0, 1 ) );
			mesh2d.appendTexCoord( vec2( 0, 0 ) );
		}
		mesh2d.appendTriangle( 0, 1, 2 );
		REQUIRE( ! mesh2d.recalculateTangents() );
		REQUIRE( ! mesh2d.recalculateBitangents() );

		// Short normal stream (1 normal for 3 vertices).
		TriMesh shortNormals( TriMesh::Format().positions( 3 ).normals().texCoords( 2 ) );
		shortNormals.appendPosition( vec3( 0, 0, 0 ) );
		shortNormals.appendPosition( vec3( 1, 0, 0 ) );
		shortNormals.appendPosition( vec3( 0, 1, 0 ) );
		shortNormals.appendNormal( vec3( 0, 0, 1 ) );
		for( int i = 0; i < 3; ++i )
			shortNormals.appendTexCoord( vec2( 0, 0 ) );
		shortNormals.appendTriangle( 0, 1, 2 );
		REQUIRE( ! shortNormals.recalculateTangents() );
		REQUIRE( ! shortNormals.recalculateBitangents() );
	}

	SECTION( "TriMesh::subdivide appends bitangents to bitangents, not tangents" )
	{
		TriMesh mesh( geom::Cube() >> geom::Tangents() );
		mesh.subdivide( 2 );
		REQUIRE( mesh.getTangents().size() == mesh.getNumVertices() );
		REQUIRE( mesh.getBitangents().size() == mesh.getNumVertices() );
		requireOrthonormalBitangents( mesh.getNormals(), mesh.getTangents(), mesh.getBitangents() );
	}
}
