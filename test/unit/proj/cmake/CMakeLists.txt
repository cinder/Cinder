cmake_minimum_required( VERSION 3.16 FATAL_ERROR )
set( CMAKE_VERBOSE_MAKEFILE ON )

project( UnitTests )

get_filename_component( CINDER_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../../../.." ABSOLUTE )
get_filename_component( UNIT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../" ABSOLUTE )

include( "${CINDER_PATH}/proj/cmake/modules/cinderMakeApp.cmake" )

set( SOURCES
	${UNIT_DIR}/src/Base64Test.cpp
	${UNIT_DIR}/src/FileWatcherTest.cpp
	${UNIT_DIR}/src/JsonTest.cpp
	${UNIT_DIR}/src/ObjLoaderTest.cpp
	${UNIT_DIR}/src/RandTest.cpp
	${UNIT_DIR}/src/ResizeTest.cpp
	${UNIT_DIR}/src/SystemTest.cpp
	${UNIT_DIR}/src/ShaderPreprocessorTest.cpp
	${UNIT_DIR}/src/TestMain.cpp
	${UNIT_DIR}/src/UnicodeTest.cpp
	${UNIT_DIR}/src/Utilities.cpp
	${UNIT_DIR}/src/MediaTime.cpp
	${UNIT_DIR}/src/Path2dTest.cpp
	${UNIT_DIR}/src/PolyLineTest.cpp
	${UNIT_DIR}/src/CinderMathTest.cpp
	${UNIT_DIR}/src/AppBaseTest.cpp
	${UNIT_DIR}/src/CameraTest.cpp
	${UNIT_DIR}/src/GeomTangentsTest.cpp
	${UNIT_DIR}/src/StreamTest.cpp
	${UNIT_DIR}/src/TimelineTest.cpp
	${UNIT_DIR}/src/audio/BufferUnit.cpp
	${UNIT_DIR}/src/audio/ContextUnit.cpp
	${UNIT_DIR}/src/audio/FftUnit.cpp
	${UNIT_DIR}/src/audio/RingBufferUnit.cpp
	${UNIT_DIR}/src/signals/SignalsTest.cpp
)

# Windows-specific tests for COM smart pointer and audio MSW utilities
if( MSVC OR WIN32 )
	list( APPEND SOURCES
		${UNIT_DIR}/src/ComPtrTest.cpp
		${UNIT_DIR}/src/audio/MswUtilUnit.cpp
		${UNIT_DIR}/src/audio/SourceFileMswSeekUnit.cpp
	)
endif()

ci_make_app(
	SOURCES     ${SOURCES}
	CINDER_PATH ${CINDER_PATH}
	INCLUDES    "${UNIT_DIR}/src"    # for catch.hpp
)

# Unit tests need to be a console app (not WIN32 GUI app) for output
set_target_properties( UnitTests PROPERTIES WIN32_EXECUTABLE FALSE )

add_test(
	NAME UnitTests
	COMMAND $<TARGET_FILE:UnitTests>
	WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
)
