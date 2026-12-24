cmake_minimum_required( VERSION 3.16 FATAL_ERROR )

ci_log_v( "Building Cinder for ${CINDER_TARGET}" )

set( CINDER_SRC_DIR 	"${CINDER_PATH}/src" )
set( CINDER_INC_DIR		"${CINDER_PATH}/include" )

if( NOT CINDER_MSW )
	add_definitions( -Wfatal-errors )
	add_definitions( -DHAVE_UNISTD_H )
endif()

list( APPEND CMAKE_MODULE_PATH ${CINDER_CMAKE_DIR} ${CMAKE_CURRENT_LIST_DIR}/modules )

# *_INTERFACE includes get added to targets that depend on cinder.
list( APPEND CINDER_INCLUDE_USER_INTERFACE
	${CINDER_INC_DIR}
)

list( APPEND CINDER_INCLUDE_SYSTEM_INTERFACE
	${CINDER_INC_DIR}
)

# *_PRIVATE includes are used by cinder internally, user apps explicitly add these as needed.
list( APPEND CINDER_INCLUDE_USER_PRIVATE
	${CINDER_INC_DIR}
	${CINDER_INC_DIR}/jsoncpp
	${CINDER_INC_DIR}/tinyexr
	${CINDER_SRC_DIR}/linebreak
	${CINDER_SRC_DIR}/oggvorbis/vorbis
	${CINDER_SRC_DIR}/r8brain
)

if( CINDER_DISABLE_IMGUI )
	set( CINDER_IMGUI_ENABLED FALSE )
else()
	set( CINDER_IMGUI_ENABLED TRUE )
endif()

# Expose external ImGui root and backends on INTERFACE (CinderImGui.h includes "imgui.h"
# under CINDER_IMGUI_EXTERNAL, and D3D12 apps include "imgui_impl_dx12.h"), while keeping
# bundled include/imgui and internal misc directories PRIVATE.
if( CINDER_IMGUI_ENABLED )
	if( CINDER_IMGUI_DIR )
		# Note: relative paths resolve against Cinder's root source directory.
		get_filename_component( CINDER_IMGUI_DIR "${CINDER_IMGUI_DIR}" ABSOLUTE )
		list( APPEND CINDER_INCLUDE_USER_PRIVATE
			${CINDER_IMGUI_DIR}
			${CINDER_IMGUI_DIR}/backends
			${CINDER_IMGUI_DIR}/misc/freetype
			${CINDER_IMGUI_DIR}/misc/cpp
		)
		list( APPEND CINDER_INCLUDE_USER_INTERFACE
			${CINDER_IMGUI_DIR}
			${CINDER_IMGUI_DIR}/backends
		)
		list( APPEND CINDER_DEFINES "CINDER_IMGUI_EXTERNAL" )
	else()
		list( APPEND CINDER_INCLUDE_USER_PRIVATE ${CINDER_INC_DIR}/imgui )
	endif()
endif()

if( CINDER_HEADLESS_GL_EGL )
	list( APPEND CINDER_INCLUDE_USER_PRIVATE ${CINDER_INC_DIR}/EGL-Registry )
endif()

list( APPEND CINDER_INCLUDE_SYSTEM_PRIVATE
	${CINDER_INC_DIR}
	${CINDER_INC_DIR}/oggvorbis
)

# find cross-platform packages

# TODO: this can cause a system include location to appear before cinder/include's,
# we need to ensure that can't happen before using this
#find_package( PNG )

if( PNG_FOUND )
	list( APPEND CINDER_INCLUDE_SYSTEM_PRIVATE
		${PNG_INCLUDE_DIRS}
	)
endif()

if( CINDER_FREETYPE_USE_SYSTEM )
	#	TODO: finish this, not sure what to do about library linking
	#	find_package( Freetype2 REQUIRED )
	#	list( APPEND CINDER_INCLUDE_SYSTEM_PRIVATE  ${FREETYPE2_INCLUDE_DIRS} )
	#	list( APPEND CINDER_LIBS_DEPENDS 	${FREETYPE2_LIBRARIES} )
else()
	# use freetype copy that ships with cinder
	ci_log_v( "using freetype copy that ships with cinder" )
	list( APPEND CINDER_INCLUDE_SYSTEM_PRIVATE
		${CINDER_INC_DIR}/freetype
	)
	list( APPEND CINDER_DEFINES "-DFT2_BUILD_LIBRARY;-DFT_DEBUG_LEVEL_TRACE" )
endif()
