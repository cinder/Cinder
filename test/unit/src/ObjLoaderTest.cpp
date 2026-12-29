
#include "catch.hpp"
#include "cinder/BSpline.h"
#include "cinder/ObjLoader.h"
#include "cinder/TriMesh.h"

#include <sstream>

using namespace cinder;

TEST_CASE( "ObjLoader" )
{
const auto planeData = std::string( R"obj(
v 1 1 -1
v 1 1 1
v -1.0 1.0 1.0
v -1.0 1.0 -1.0
vn 0.0 1.0 0.0
f 1 4 3 2
)obj" );

const auto planeDataNewlinesInVertices = std::string( R"obj(
v 1 1 \
 -1
v 1 \
 1 \
 1.0
v -1.0 \
 1.0 1.0
v -1.0 1.0 -1.0
vn 0.0 1.0 0.0
f 1 4 3 2
)obj" );

const auto planeDataNewlinesInFaces = std::string( R"obj(
v 1 1 -1
v 1 1 1
v -1.0 1.0 1.0
v -1.0 1.0 -1.0
vn 0.0 1.0 0.0
f 1 4 \
 3 2
)obj" );

const auto expectedPositions = std::vector<vec3> {
	vec3( 1, 1, -1 ),
	vec3( -1, 1, -1 ), // reordered by face indices
	vec3( -1, 1, 1 ),
	vec3( 1, 1, 1 )
};

const auto matchesExpectedPositions = [expectedPositions] (const ci::vec3 *positions) {
	for( auto i = 0; i < expectedPositions.size(); i += 1 ) {
		if( expectedPositions[i] != positions[i] ) {
			return false;
		}
	}
	return true;
};

SECTION( "Position matcher works properly" )
{
	auto wrong = std::vector<vec3> {
		vec3( 1, 1, -1 ),
		vec3( 1, 1, 1 )
	};
	REQUIRE( matchesExpectedPositions( expectedPositions.data() ) );
	REQUIRE_FALSE( matchesExpectedPositions( wrong.data() ) );
}

SECTION( "ObjLoader can parse simple files." )
{
	auto stream = IStreamMem::create(planeData.c_str(), planeData.size());
	auto obj = ObjLoader(stream);
	auto mesh = TriMesh::create(obj);
	REQUIRE( mesh->getNumTriangles() == 2 );
	REQUIRE( matchesExpectedPositions( mesh->getPositions<3>() ) );
}

SECTION( "ObjLoader correctly parses vertices with line continuations." )
{
	auto stream = IStreamMem::create(planeDataNewlinesInVertices.c_str(), planeDataNewlinesInVertices.size());
	auto obj = ObjLoader(stream);
	auto group = obj.getGroups();
	auto mesh = TriMesh::create(obj);
	REQUIRE( mesh->getNumTriangles() == 2 );
	REQUIRE( matchesExpectedPositions( mesh->getPositions<3>() ) );
}

SECTION( "ObjLoader successfully parses faces with line continuations." )
{
	auto stream = IStreamMem::create(planeDataNewlinesInFaces.c_str(), planeDataNewlinesInFaces.size());
	auto obj = ObjLoader(stream);
	auto group = obj.getGroups();
	auto mesh = TriMesh::create(obj);
	REQUIRE( mesh->getNumTriangles() == 2 );
	REQUIRE( matchesExpectedPositions( mesh->getPositions<3>() ) );
}

} // ObjLoader tests

TEST_CASE( "writeObj preserves line primitives", "[ObjLoader]" )
{
	auto getElements = []( const geom::Source &source ) {
		auto stream = OStreamMem::create();
		writeObj( DataTargetStream::createRef( stream ), source );

		std::istringstream obj( std::string( static_cast<const char*>( stream->getBuffer() ), stream->tell() ) );
		std::vector<std::string> elements;
		for( std::string line; std::getline( obj, line ); ) {
			if( line.substr( 0, 2 ) == "l " || line.substr( 0, 2 ) == "f " )
				elements.push_back( line );
		}
		return elements;
	};

	SECTION( "A non-indexed spline is one continuous line" )
	{
		BSpline2f spline( { vec2( 0, 0 ), vec2( 1, 1 ), vec2( 2, 0 ) }, 2, false, true );
		const auto elements = getElements( geom::BSpline( spline, 6 ) );
		REQUIRE( elements.size() == 1 );
		CHECK( elements.front() == "l 1 2 3 4 5 6" );
	}

	SECTION( "Indexed segments reference texture coordinates but not normals" )
	{
		const auto elements = getElements( geom::Plane() >> geom::Lines() );
		const std::vector<std::string> expected = {
			"l 1/1 2/2", "l 2/2 3/3", "l 3/3 1/1",
			"l 3/3 2/2", "l 2/2 4/4", "l 4/4 3/3"
		};
		CHECK( elements == expected );
	}
}
