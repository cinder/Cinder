#include "cinder/Camera.h"
#include "cinder/CinderMath.h"
#include "cinder/Frustum.h"

#include "catch.hpp"

#include "glm/gtc/matrix_inverse.hpp"
#include "glm/gtx/quaternion.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <random>

using namespace ci;
using namespace std;

namespace {

const unsigned int kSeed = 8675309u;
const int kIterations = 250;

int ulpDistance( float a, float b )
{
	if( a == b )
		return 0;
	if( std::isnan( a ) || std::isnan( b ) )
		return std::numeric_limits<int>::max();
	int32_t ia, ib;
	std::memcpy( &ia, &a, sizeof( int32_t ) );
	std::memcpy( &ib, &b, sizeof( int32_t ) );
	if( ia < 0 ) ia = int32_t( 0x80000000u ) - ia;
	if( ib < 0 ) ib = int32_t( 0x80000000u ) - ib;
	int64_t diff = std::llabs( int64_t( ia ) - int64_t( ib ) );
	return diff > std::numeric_limits<int>::max() ? std::numeric_limits<int>::max() : int( diff );
}

int maxUlpDistance( const mat4 &a, const mat4 &b )
{
	int worst = 0;
	for( int c = 0; c < 4; ++c )
		for( int r = 0; r < 4; ++r )
			worst = std::max( worst, ulpDistance( a[c][r], b[c][r] ) );
	return worst;
}

float maxAbsDiff( const mat4 &a, const mat4 &b )
{
	float worst = 0.0f;
	for( int c = 0; c < 4; ++c )
		for( int r = 0; r < 4; ++r ) {
			if( ! std::isfinite( a[c][r] ) || ! std::isfinite( b[c][r] ) )
				return std::numeric_limits<float>::infinity();
			worst = std::max( worst, std::abs( a[c][r] - b[c][r] ) );
		}
	return worst;
}

vec3 projectPoint( const mat4 &m, const vec3 &p )
{
	vec4 c = m * vec4( p, 1.0f );
	return vec3( c ) / c.w;
}

float uniform( std::mt19937 &rng, float lo, float hi )
{
	return std::uniform_real_distribution<float>( lo, hi )( rng );
}

vec3 randomVec3( std::mt19937 &rng, float lo, float hi )
{
	return vec3( uniform( rng, lo, hi ), uniform( rng, lo, hi ), uniform( rng, lo, hi ) );
}

vec3 randomUnitVec3( std::mt19937 &rng )
{
	for( ;; ) {
		vec3 v = randomVec3( rng, -1.0f, 1.0f );
		float len = length( v );
		if( len > 0.1f )
			return v / len;
	}
}

CameraPersp makeRandomPersp( std::mt19937 &rng )
{
	CameraPersp cam;
	float fov = uniform( rng, 15.0f, 120.0f );
	float aspect = uniform( rng, 0.4f, 3.0f );
	float nearClip = uniform( rng, 0.05f, 5.0f );
	float farClip = nearClip + uniform( rng, 10.0f, 500.0f );
	cam.setPerspective( fov, aspect, nearClip, farClip );
	cam.setLensShift( uniform( rng, -0.5f, 0.5f ), uniform( rng, -0.5f, 0.5f ) );
	vec3 eye = randomVec3( rng, -20.0f, 20.0f );
	vec3 dir = randomUnitVec3( rng );
	vec3 up = randomUnitVec3( rng );
	if( std::abs( dot( dir, up ) ) > 0.9f )
		up = std::abs( dir.y ) < 0.9f ? vec3( 0, 1, 0 ) : vec3( 1, 0, 0 );
	cam.lookAt( eye, eye + dir * uniform( rng, 1.0f, 10.0f ), up );
	return cam;
}

CameraOrtho makeRandomOrtho( std::mt19937 &rng, bool unitAspect = false )
{
	float left = uniform( rng, -10.0f, -0.5f );
	float right = uniform( rng, 0.5f, 10.0f );
	float bottom = uniform( rng, -10.0f, -0.5f );
	float top = uniform( rng, 0.5f, 10.0f );
	float nearClip = uniform( rng, -20.0f, 5.0f );
	float farClip = nearClip + uniform( rng, 5.0f, 200.0f );
	CameraOrtho cam( left, right, bottom, top, nearClip, farClip );
	cam.setAspectRatio( unitAspect ? 1.0f : uniform( rng, 0.5f, 2.5f ) );
	vec3 eye = randomVec3( rng, -20.0f, 20.0f );
	vec3 dir = randomUnitVec3( rng );
	vec3 up = randomUnitVec3( rng );
	if( std::abs( dot( dir, up ) ) > 0.9f )
		up = std::abs( dir.y ) < 0.9f ? vec3( 0, 1, 0 ) : vec3( 1, 0, 0 );
	cam.lookAt( eye, eye + dir * 5.0f, up );
	return cam;
}

CameraStereo makeRandomStereo( std::mt19937 &rng )
{
	CameraStereo cam;
	float fov = uniform( rng, 20.0f, 100.0f );
	float aspect = uniform( rng, 0.5f, 2.5f );
	float nearClip = uniform( rng, 0.1f, 3.0f );
	float farClip = nearClip + uniform( rng, 20.0f, 400.0f );
	cam.setPerspective( fov, aspect, nearClip, farClip );
	cam.setLensShift( uniform( rng, -0.3f, 0.3f ), uniform( rng, -0.3f, 0.3f ) );
	cam.setConvergence( uniform( rng, nearClip + 1.0f, nearClip + 25.0f ) );
	cam.setEyeSeparation( uniform( rng, 0.02f, 0.5f ) );
	vec3 eye = randomVec3( rng, -20.0f, 20.0f );
	vec3 dir = randomUnitVec3( rng );
	vec3 up = randomUnitVec3( rng );
	if( std::abs( dot( dir, up ) ) > 0.9f )
		up = std::abs( dir.y ) < 0.9f ? vec3( 0, 1, 0 ) : vec3( 1, 0, 0 );
	cam.lookAt( eye, eye + dir * 5.0f, up );
	return cam;
}

//! Legacy Cinder perspective projection ([-1,1] depth) for regression parity.
mat4 legacyPerspProjection( float l, float r, float b, float t, float n, float f )
{
	mat4 p( 0.0f );
	p[0][0] =  2.0f * n / ( r - l );
	p[2][0] =  ( r + l ) / ( r - l );
	p[1][1] =  2.0f * n / ( t - b );
	p[2][1] =  ( t + b ) / ( t - b );
	p[2][2] = -( f + n ) / ( f - n );
	p[3][2] = -2.0f * f * n / ( f - n );
	p[2][3] = -1.0f;
	return p;
}

//! Legacy Cinder orthographic projection ([-1,1] depth) for regression parity.
mat4 legacyOrthoProjection( float l, float r, float b, float t, float n, float f, float aspect )
{
	mat4 p( 0.0f );
	p[0][0] =  2.0f / ( ( r - l ) * aspect );
	p[3][0] = -( r + l ) / ( r - l ) * aspect;
	p[1][1] =  2.0f / ( t - b );
	p[3][1] = -( t + b ) / ( t - b );
	p[2][2] = -2.0f / ( f - n );
	p[3][2] = -( f + n ) / ( f - n );
	p[3][3] =  1.0f;
	return p;
}

} // anonymous namespace

TEST_CASE( "CameraPersp", "[Camera]" )
{
	std::mt19937 rng( kSeed );

	SECTION( "Default depth mode is NegOneToOne and matches legacy projection" )
	{
		for( int i = 0; i < kIterations; ++i ) {
			CameraPersp cam = makeRandomPersp( rng );
			REQUIRE( cam.getDepthMode() == Camera::DepthMode::NegOneToOne );

			float l, t, r, b, n, f;
			cam.getFrustum( &l, &t, &r, &b, &n, &f );
			mat4 ref = legacyPerspProjection( l, r, b, t, n, f );

			REQUIRE( maxUlpDistance( cam.getProjectionMatrix(), ref ) <= 2 );
			REQUIRE( maxAbsDiff( cam.getProjectionMatrix() * cam.getInverseProjectionMatrix(), mat4( 1.0f ) ) < 1e-4f );
		}
	}

	SECTION( "ZeroToOne maps near to 0 and far to 1, inverse round-trips" )
	{
		for( int i = 0; i < kIterations; ++i ) {
			CameraPersp cam = makeRandomPersp( rng );
			cam.setDepthMode( Camera::DepthMode::ZeroToOne );
			REQUIRE( cam.getDepthMode() == Camera::DepthMode::ZeroToOne );

			const mat4 &P = cam.getProjectionMatrix();
			const mat4 &invP = cam.getInverseProjectionMatrix();
			REQUIRE( maxAbsDiff( P * invP, mat4( 1.0f ) ) < 1e-4f );

			vec3 ndcNear = projectPoint( P, vec3( 0, 0, -cam.getNearClip() ) );
			vec3 ndcFar  = projectPoint( P, vec3( 0, 0, -cam.getFarClip() ) );
			REQUIRE( ndcNear.z == Approx( 0.0f ).margin( 1e-5f ) );
			REQUIRE( ndcFar.z  == Approx( 1.0f ).margin( 1e-5f ) );

			// World-to-screen is invariant across depth modes; worldToNdc().z follows depth mode.
			vec3 worldPt = cam.getEyePoint() + cam.getViewDirection() * ( 0.5f * ( cam.getNearClip() + cam.getFarClip() ) )
				+ cross( cam.getViewDirection(), cam.getWorldUp() ) * 0.25f;
			vec2 screenZO = cam.worldToScreen( worldPt, 1920.0f, 1080.0f );
			vec3 ndcZO = cam.worldToNdc( worldPt );
			REQUIRE( ndcZO.z >= 0.0f );
			REQUIRE( ndcZO.z <= 1.0f );

			CameraPersp camNO = cam;
			camNO.setDepthMode( Camera::DepthMode::NegOneToOne );
			vec2 screenNO = camNO.worldToScreen( worldPt, 1920.0f, 1080.0f );
			vec3 ndcNO = camNO.worldToNdc( worldPt );
			REQUIRE( screenZO.x == Approx( screenNO.x ).margin( 1e-3f ) );
			REQUIRE( screenZO.y == Approx( screenNO.y ).margin( 1e-3f ) );
			REQUIRE( ndcNO.z >= -1.0f );
			REQUIRE( ndcNO.z <=  1.0f );
		}
	}

	SECTION( "setPerspective, calcFraming, and subdivide preserve DepthMode" )
	{
		CameraPersp cam( 1280, 720, 60.0f, 0.1f, 500.0f );
		cam.setDepthMode( Camera::DepthMode::ZeroToOne );

		cam.setPerspective( 45.0f, 16.0f / 9.0f, 0.2f, 200.0f );
		REQUIRE( cam.getDepthMode() == Camera::DepthMode::ZeroToOne );

		CameraPersp framed = cam.calcFraming( Sphere( vec3( 0, 0, -5 ), 2.0f ) );
		REQUIRE( framed.getDepthMode() == Camera::DepthMode::ZeroToOne );

		CameraPersp tile = cam.subdivide( uvec2( 2, 2 ), uvec2( 1, 0 ) );
		REQUIRE( tile.getDepthMode() == Camera::DepthMode::ZeroToOne );
	}

	SECTION( "calcScreenArea measures a sphere's projected area in square pixels" )
	{
		const vec2 screenSize( 800, 600 );
		CameraPersp cam;
		cam.setPerspective( 90.0f, screenSize.x / screenSize.y, 0.1f, 100.0f );
		cam.lookAt( vec3( 0, 0, 5 ), vec3( 0 ) );

		// The tangent ray forms a 3-4-5 triangle. At 90 degrees the focal length is half the screen height.
		const Sphere centered( vec3( 0 ), 3.0f );
		const float radius = 0.5f * screenSize.y * 3.0f / 4.0f;
		CHECK( cam.calcScreenArea( centered, screenSize ) == Approx( M_PI * radius * radius ) );

		const Sphere offAxis( vec3( 1, 0.5f, 0 ), 1.0f );
		vec2 axisA, axisB;
		cam.calcScreenProjection( offAxis, screenSize, nullptr, &axisA, &axisB );
		CHECK( cam.calcScreenArea( offAxis, screenSize ) == Approx( M_PI * length( axisA ) * length( axisB ) ) );
	}
}

TEST_CASE( "CameraOrtho", "[Camera]" )
{
	std::mt19937 rng( kSeed + 1u );

	SECTION( "Default NegOneToOne matches legacy projection and fixes inverse" )
	{
		for( int i = 0; i < kIterations; ++i ) {
			CameraOrtho cam = makeRandomOrtho( rng );
			REQUIRE( cam.getDepthMode() == Camera::DepthMode::NegOneToOne );

			float l, t, r, b, n, f;
			cam.getFrustum( &l, &t, &r, &b, &n, &f );
			mat4 ref = legacyOrthoProjection( l, r, b, t, n, f, cam.getAspectRatio() );

			REQUIRE( maxUlpDistance( cam.getProjectionMatrix(), ref ) <= 2 );
			REQUIRE( maxAbsDiff( cam.getProjectionMatrix() * cam.getInverseProjectionMatrix(), mat4( 1.0f ) ) < 1e-4f );
		}
	}

	SECTION( "ZeroToOne maps near to 0 and far to 1, inverse round-trips, setOrtho preserves mode" )
	{
		for( int i = 0; i < kIterations; ++i ) {
			CameraOrtho cam = makeRandomOrtho( rng );
			cam.setDepthMode( Camera::DepthMode::ZeroToOne );
			cam.setOrtho( -4.0f, 4.0f, -3.0f, 3.0f, cam.getNearClip(), cam.getFarClip() );
			REQUIRE( cam.getDepthMode() == Camera::DepthMode::ZeroToOne );

			const mat4 &P = cam.getProjectionMatrix();
			const mat4 &invP = cam.getInverseProjectionMatrix();
			REQUIRE( maxAbsDiff( P * invP, mat4( 1.0f ) ) < 1e-4f );

			vec3 ndcNear = projectPoint( P, vec3( 0, 0, -cam.getNearClip() ) );
			vec3 ndcFar  = projectPoint( P, vec3( 0, 0, -cam.getFarClip() ) );
			REQUIRE( ndcNear.z == Approx( 0.0f ).margin( 1e-5f ) );
			REQUIRE( ndcFar.z  == Approx( 1.0f ).margin( 1e-5f ) );
		}
	}
}

TEST_CASE( "CameraStereo", "[Camera]" )
{
	std::mt19937 rng( kSeed + 2u );

	for( Camera::DepthMode mode : { Camera::DepthMode::NegOneToOne, Camera::DepthMode::ZeroToOne } ) {
		const float expectedNearZ = ( mode == Camera::DepthMode::ZeroToOne ) ? 0.0f : -1.0f;

		for( int i = 0; i < kIterations; ++i ) {
			CameraStereo cam = makeRandomStereo( rng );
			cam.setDepthMode( mode );

			// A point on the convergence plane must have zero horizontal parallax between left and right eyes.
			vec3 convPoint = cam.getEyePoint() + cam.getViewDirection() * cam.getConvergence();

			cam.enableStereoLeft();
			const mat4 PL = cam.getProjectionMatrix();
			const mat4 invPL = cam.getInverseProjectionMatrix();
			vec3 ndcL = projectPoint( PL * cam.getViewMatrix(), convPoint );
			REQUIRE( maxAbsDiff( PL * invPL, mat4( 1.0f ) ) < 1e-4f );
			REQUIRE( projectPoint( PL, vec3( 0, 0, -cam.getNearClip() ) ).z == Approx( expectedNearZ ).margin( 1e-5f ) );
			REQUIRE( projectPoint( PL, vec3( 0, 0, -cam.getFarClip() ) ).z  == Approx( 1.0f ).margin( 1e-5f ) );

			cam.enableStereoRight();
			const mat4 PR = cam.getProjectionMatrix();
			const mat4 invPR = cam.getInverseProjectionMatrix();
			vec3 ndcR = projectPoint( PR * cam.getViewMatrix(), convPoint );
			REQUIRE( maxAbsDiff( PR * invPR, mat4( 1.0f ) ) < 1e-4f );
			REQUIRE( projectPoint( PR, vec3( 0, 0, -cam.getNearClip() ) ).z == Approx( expectedNearZ ).margin( 1e-5f ) );
			REQUIRE( projectPoint( PR, vec3( 0, 0, -cam.getFarClip() ) ).z  == Approx( 1.0f ).margin( 1e-5f ) );

			REQUIRE( ndcL.x == Approx( ndcR.x ).margin( 1e-4f ) );
			REQUIRE( ndcL.y == Approx( ndcR.y ).margin( 1e-4f ) );
			REQUIRE( ndcL.z == Approx( ndcR.z ).margin( 1e-4f ) );

			// Disabled stereo matches center projection and inverse.
			cam.disableStereo();
			REQUIRE( maxAbsDiff( cam.getProjectionMatrix() * cam.getInverseProjectionMatrix(), mat4( 1.0f ) ) < 1e-4f );
		}
	}

	SECTION( "setEyeSeparation and setConvergence(d, true) invalidate view and inverse-view caches" )
	{
		CameraStereo cam( 1280, 720, 60.0f, 0.1f, 500.0f );
		cam.lookAt( vec3( 0, 0, 5 ), vec3( 0, 0, 0 ) );
		cam.setConvergence( 5.0f );
		cam.setEyeSeparation( 0.1f );
		cam.enableStereoLeft();

		// Prime both view and inverse-view caches.
		const mat4 initialView = cam.getViewMatrix();
		const mat4 initialInvView = cam.getInverseViewMatrix();
		REQUIRE( maxAbsDiff( initialView * initialInvView, mat4( 1.0f ) ) < 1e-5f );

		// Reading getInverseViewMatrix() first after setEyeSeparation() must not return stale data.
		cam.setEyeSeparation( 0.4f );
		const mat4 invAfterSep = cam.getInverseViewMatrix();
		const mat4 viewAfterSep = cam.getViewMatrix();
		REQUIRE( maxAbsDiff( invAfterSep, initialInvView ) > 0.1f );
		REQUIRE( maxAbsDiff( viewAfterSep * invAfterSep, mat4( 1.0f ) ) < 1e-5f );

		// setConvergence(d, true) updates mEyeSeparation and must invalidate both view and inverse-view caches.
		cam.setConvergence( 30.0f, true );
		const mat4 viewAfterConv = cam.getViewMatrix();
		const mat4 invAfterConv = cam.getInverseViewMatrix();
		REQUIRE( maxAbsDiff( viewAfterConv, viewAfterSep ) > 0.1f );
		REQUIRE( maxAbsDiff( invAfterConv, invAfterSep ) > 0.1f );
		REQUIRE( maxAbsDiff( viewAfterConv * invAfterConv, mat4( 1.0f ) ) < 1e-5f );
	}
}

TEST_CASE( "CameraFrustum", "[Camera]" )
{
	std::mt19937 rng( kSeed + 3u );

	SECTION( "Matrix extraction matches geometric Frustum(cam) for Persp in both depth modes" )
	{
		for( int i = 0; i < kIterations; ++i ) {
			CameraPersp cam = makeRandomPersp( rng );
			float n = cam.getNearClip();
			float f = cam.getFarClip();
			vec3 eye = cam.getEyePoint();
			vec3 dir = cam.getViewDirection();

			for( Camera::DepthMode mode : { Camera::DepthMode::NegOneToOne, Camera::DepthMode::ZeroToOne } ) {
				cam.setDepthMode( mode );
				mat4 vp = cam.getProjectionMatrix() * cam.getViewMatrix();

				Frustumf fromCam( cam );
				Frustumf fromMat( vp, mode );
				Frustumd fromMatD( dmat4( vp ), mode );

				// Sample points along the view axis near both clip planes (offset inside the shifted frustum center).
				vec3 ntl, ntr, nbl, nbr, ftl, ftr, fbl, fbr;
				cam.getNearClipCoordinates( &ntl, &ntr, &nbl, &nbr );
				cam.getFarClipCoordinates( &ftl, &ftr, &fbl, &fbr );
				vec3 nearCenter = 0.25f * ( ntl + ntr + nbl + nbr );
				vec3 farCenter  = 0.25f * ( ftl + ftr + fbl + fbr );
				vec3 axis = normalize( farCenter - nearCenter );
				float epsNear = std::min( 0.05f * n, 0.01f * ( f - n ) );
				float epsFar  = 0.01f * ( f - n );

				vec3 inFrontOfNear = nearCenter - axis * epsNear;
				vec3 behindNear    = nearCenter + axis * epsNear;
				vec3 inFrontOfFar  = farCenter  - axis * epsFar;
				vec3 behindFar     = farCenter  + axis * epsFar;

				REQUIRE( fromMat.contains( inFrontOfNear ) == false );
				REQUIRE( fromMat.contains( behindNear )    == true );
				REQUIRE( fromMat.contains( inFrontOfFar )  == true );
				REQUIRE( fromMat.contains( behindFar )     == false );

				REQUIRE( fromCam.contains( inFrontOfNear ) == false );
				REQUIRE( fromCam.contains( behindNear )    == true );
				REQUIRE( fromCam.contains( inFrontOfFar )  == true );
				REQUIRE( fromCam.contains( behindFar )     == false );
				REQUIRE( fromMatD.contains( dvec3( inFrontOfNear ) ) == false );
				REQUIRE( fromMatD.contains( dvec3( behindNear ) )    == true );
			}

			// Mismatched extraction: default NegOneToOne on a ZeroToOne matrix misplaces the near plane near n/2.
			cam.setDepthMode( Camera::DepthMode::ZeroToOne );
			Frustumf wrongNear( cam.getProjectionMatrix() * cam.getViewMatrix() );
			vec3 ntl, ntr, nbl, nbr;
			cam.getNearClipCoordinates( &ntl, &ntr, &nbl, &nbr );
			vec3 nearCenter = 0.25f * ( ntl + ntr + nbl + nbr );
			vec3 ray = nearCenter - eye;
			vec3 atThreeQuartersNear = eye + ray * 0.75f;
			REQUIRE( wrongNear.contains( atThreeQuartersNear ) == true );
			(void)dir;
		}
	}

	SECTION( "Matrix extraction matches geometric Frustum(cam) for Ortho in both depth modes" )
	{
		for( int i = 0; i < kIterations; ++i ) {
			// Cinder's legacy CameraOrtho aspect scaling only applies to the projection matrix (not geometric clip coordinates).
			CameraOrtho cam = makeRandomOrtho( rng, /*unitAspect=*/true );
			vec3 ntl, ntr, nbl, nbr, ftl, ftr, fbl, fbr;
			cam.getNearClipCoordinates( &ntl, &ntr, &nbl, &nbr );
			cam.getFarClipCoordinates( &ftl, &ftr, &fbl, &fbr );
			vec3 nearCenter = 0.25f * ( ntl + ntr + nbl + nbr );
			vec3 farCenter  = 0.25f * ( ftl + ftr + fbl + fbr );
			vec3 axis = normalize( farCenter - nearCenter );
			float eps = 0.02f * ( cam.getFarClip() - cam.getNearClip() );

			for( Camera::DepthMode mode : { Camera::DepthMode::NegOneToOne, Camera::DepthMode::ZeroToOne } ) {
				cam.setDepthMode( mode );
				Frustumf fromCam( cam );
				Frustumf fromMat( cam.getProjectionMatrix() * cam.getViewMatrix(), mode );
				REQUIRE( fromMat.contains( nearCenter - axis * eps ) == false );
				REQUIRE( fromMat.contains( nearCenter + axis * eps ) == true );
				REQUIRE( fromMat.contains( farCenter  - axis * eps ) == true );
				REQUIRE( fromMat.contains( farCenter  + axis * eps ) == false );
				REQUIRE( fromCam.contains( nearCenter - axis * eps ) == false );
				REQUIRE( fromCam.contains( nearCenter + axis * eps ) == true );
				REQUIRE( fromCam.contains( farCenter  - axis * eps ) == true );
				REQUIRE( fromCam.contains( farCenter  + axis * eps ) == false );
			}
		}
	}

	SECTION( "CameraStereo zero convergence produces finite matrices and clip coordinates" )
	{
		CameraStereo cam( 1280, 720, 60.0f, 0.1f, 500.0f );
		cam.setEyeSeparation( 0.1f );
		cam.setConvergence( 0.0f );
		cam.enableStereoLeft();

		REQUIRE( maxAbsDiff( cam.getProjectionMatrix() * cam.getInverseProjectionMatrix(), mat4( 1.0f ) ) < 1e-4f );
		cam.enableStereoRight();
		REQUIRE( maxAbsDiff( cam.getProjectionMatrix() * cam.getInverseProjectionMatrix(), mat4( 1.0f ) ) < 1e-4f );

		vec3 ntl, ntr, nbl, nbr;
		cam.getNearClipCoordinates( &ntl, &ntr, &nbl, &nbr );
		REQUIRE( std::isfinite( ntl.x ) );
		REQUIRE( std::isfinite( ntr.x ) );
		REQUIRE( std::isfinite( nbl.x ) );
		REQUIRE( std::isfinite( nbr.x ) );
	}

	SECTION( "Matrix extraction works for CameraStereo eyes in ZeroToOne" )
	{
		CameraStereo cam = makeRandomStereo( rng );
		cam.setDepthMode( Camera::DepthMode::ZeroToOne );
		vec3 convPoint = cam.getEyePoint() + cam.getViewDirection() * cam.getConvergence();

		for( bool left : { true, false } ) {
			if( left ) cam.enableStereoLeft();
			else       cam.enableStereoRight();

			Frustumf fromMat( cam.getProjectionMatrix() * cam.getViewMatrix(), Camera::DepthMode::ZeroToOne );
			vec3 eye = cam.getEyePointShifted();
			vec3 dir = cam.getViewDirection();
			REQUIRE( fromMat.contains( convPoint ) == true );
			REQUIRE( fromMat.contains( eye + dir * ( cam.getNearClip() * 0.5f ) ) == false );
			REQUIRE( fromMat.contains( eye + dir * ( cam.getFarClip()  * 1.1f ) ) == false );
		}
	}

	SECTION( "Portal Frustum::set matches Frustum(cam) for Persp and Ortho" )
	{
		for( int i = 0; i < kIterations; ++i ) {
			CameraPersp persp = makeRandomPersp( rng );
			vec3 ntl, ntr, nbl, nbr;
			persp.getNearClipCoordinates( &ntl, &ntr, &nbl, &nbr );

			Frustumf fromCam( persp );
			Frustumf fromPortal;
			fromPortal.set( persp, ntl, ntr, nbl, nbr );
			Frustumd fromPortalD;
			fromPortalD.set( persp, dvec3( ntl ), dvec3( ntr ), dvec3( nbl ), dvec3( nbr ) );

			for( int p = 0; p < 6; ++p ) {
				auto section = static_cast<Frustumf::FrustumSection>( p );
				const Planef &expected = fromCam.getPlane( section );
				const Planef &actual   = fromPortal.getPlane( section );
				REQUIRE( dot( expected.getNormal(), actual.getNormal() ) == Approx( 1.0f ).margin( 1e-4f ) );
				REQUIRE( std::abs( expected.getDistance() - actual.getDistance() ) < 1e-3f * ( 1.0f + std::abs( expected.getDistance() ) ) );
			}

			vec3 ftl, ftr, fbl, fbr;
			persp.getFarClipCoordinates( &ftl, &ftr, &fbl, &fbr );
			vec3 farCenter = 0.25f * ( ftl + ftr + fbl + fbr );
			vec3 nearCenter = 0.25f * ( ntl + ntr + nbl + nbr );
			vec3 axis = normalize( farCenter - nearCenter );
			float eps = 0.01f * ( persp.getFarClip() - persp.getNearClip() );
			REQUIRE( fromPortalD.contains( dvec3( farCenter - axis * eps ) ) == true );
			REQUIRE( fromPortalD.contains( dvec3( farCenter + axis * eps ) ) == false );

			CameraOrtho ortho = makeRandomOrtho( rng, /*unitAspect=*/true );
			ortho.getNearClipCoordinates( &ntl, &ntr, &nbl, &nbr );
			Frustumf orthoFromCam( ortho );
			Frustumf orthoFromPortal;
			orthoFromPortal.set( ortho, ntl, ntr, nbl, nbr );
			for( int p = 0; p < 6; ++p ) {
				auto section = static_cast<Frustumf::FrustumSection>( p );
				const Planef &expected = orthoFromCam.getPlane( section );
				const Planef &actual   = orthoFromPortal.getPlane( section );
				REQUIRE( dot( expected.getNormal(), actual.getNormal() ) == Approx( 1.0f ).margin( 1e-4f ) );
				REQUIRE( std::abs( expected.getDistance() - actual.getDistance() ) < 1e-3f * ( 1.0f + std::abs( expected.getDistance() ) ) );
			}
		}
	}

	SECTION( "Portal Frustum::set projects off-center sub-portals onto far clip plane" )
	{
		vec3 eye( 10.0f, 5.0f, 20.0f );
		CameraPersp persp;
		persp.setPerspective( 60.0f, 1.5f, 1.0f, 100.0f );
		persp.lookAt( eye, eye + vec3( 0.0f, 0.0f, -10.0f ), vec3( 0.0f, 1.0f, 0.0f ) );

		// Asymmetric portal at depth 5 in front of a non-origin camera.
		vec3 ntl = eye + vec3( -1.0f,  1.5f, -5.0f );
		vec3 ntr = eye + vec3(  2.0f,  1.5f, -5.0f );
		vec3 nbl = eye + vec3( -1.0f, -0.5f, -5.0f );
		vec3 nbr = eye + vec3(  2.0f, -0.5f, -5.0f );

		Frustumf portal;
		portal.set( persp, ntl, ntr, nbl, nbr );

		vec3 portalCenter = 0.25f * ( ntl + ntr + nbl + nbr );
		vec3 centerRay = portalCenter - eye;
		REQUIRE( portal.contains( eye + centerRay * ( 4.9f / 5.0f ) ) == false );
		REQUIRE( portal.contains( eye + centerRay * ( 5.1f / 5.0f ) ) == true );
		REQUIRE( portal.contains( eye + centerRay * ( 99.0f / 5.0f ) ) == true );
		REQUIRE( portal.contains( eye + centerRay * ( 101.0f / 5.0f ) ) == false );
		// At depth 50 (10x portal depth), x spans [eye.x - 10, eye.x + 20] and y spans [eye.y - 5, eye.y + 15].
		REQUIRE( portal.contains( eye + vec3( -9.5f,  0.0f, -50.0f ) ) == true );
		REQUIRE( portal.contains( eye + vec3( -10.5f, 0.0f, -50.0f ) ) == false );
		REQUIRE( portal.contains( eye + vec3(  19.5f, 0.0f, -50.0f ) ) == true );
		REQUIRE( portal.contains( eye + vec3(  20.5f, 0.0f, -50.0f ) ) == false );
		REQUIRE( std::abs( portal.getPlane( Frustumf::FAR ).distance( eye + vec3( 0.0f, 0.0f, -100.0f ) ) ) < 1e-3f );

		// Orthographic sub-portal extrudes parallel to viewDirection without perspective scaling.
		CameraOrtho ortho( -20.0f, 20.0f, -20.0f, 20.0f, 1.0f, 100.0f );
		ortho.lookAt( eye, eye + vec3( 0.0f, 0.0f, -10.0f ), vec3( 0.0f, 1.0f, 0.0f ) );
		Frustumf orthoPortal;
		orthoPortal.set( ortho, ntl, ntr, nbl, nbr );
		REQUIRE( orthoPortal.contains( eye + vec3( 0.5f, 0.5f, -50.0f ) ) == true );
		REQUIRE( orthoPortal.contains( eye + vec3( 0.5f, 0.5f, -99.0f ) ) == true );
		REQUIRE( orthoPortal.contains( eye + vec3( 0.5f, 0.5f, -101.0f ) ) == false );
		REQUIRE( orthoPortal.contains( eye + vec3( 2.5f, 0.5f, -50.0f ) ) == false );
		REQUIRE( orthoPortal.contains( eye + vec3( -1.5f, 0.5f, -50.0f ) ) == false );

		// Stereo eyes project from getEyePointShifted() and match Frustum(stereoCam).
		CameraStereo stereo = makeRandomStereo( rng );
		for( bool left : { true, false } ) {
			if( left ) stereo.enableStereoLeft();
			else       stereo.enableStereoRight();
			vec3 sntl, sntr, snbl, snbr;
			stereo.getNearClipCoordinates( &sntl, &sntr, &snbl, &snbr );
			Frustumf stereoFromCam( stereo );
			Frustumf stereoFromPortal;
			stereoFromPortal.set( stereo, sntl, sntr, snbl, snbr );
			for( int p = 0; p < 6; ++p ) {
				auto section = static_cast<Frustumf::FrustumSection>( p );
				const Planef &expected = stereoFromCam.getPlane( section );
				const Planef &actual   = stereoFromPortal.getPlane( section );
				REQUIRE( dot( expected.getNormal(), actual.getNormal() ) == Approx( 1.0f ).margin( 1e-4f ) );
				REQUIRE( std::abs( expected.getDistance() - actual.getDistance() ) < 1e-3f * ( 1.0f + std::abs( expected.getDistance() ) ) );
			}
		}
	}
}
