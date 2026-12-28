# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

## Mikan WMF Video Plugin DLL
## ==========================

MESSAGE(STATUS "Generating Mikan WMF Video DLL Project")

file(GLOB MIKAN_WMF_VIDEO_HEADER
	"${CMAKE_CURRENT_LIST_DIR}/Public/*.h"
)

file(GLOB MIKAN_WMF_VIDEO_PRIVATE_SRC
	"${CMAKE_CURRENT_LIST_DIR}/Private/*.h"
	"${CMAKE_CURRENT_LIST_DIR}/Private/*.cpp"
)

file(GLOB MIKAN_WMF_VIDEO_SRC
	${MIKAN_WMF_VIDEO_HEADER}
	${MIKAN_WMF_VIDEO_PRIVATE_SRC}
)

# The capture backend itself is shared with MikanTrack. This plugin adds the module entry points.
list(APPEND MIKAN_WMF_VIDEO_SRC ${MIKAN_COMMON_WMFVIDEO_SOURCES})

source_group("Public" FILES ${MIKAN_WMF_VIDEO_HEADER})
source_group("Private" FILES ${MIKAN_WMF_VIDEO_PRIVATE_SRC})
source_group("MikanCommon" FILES ${MIKAN_COMMON_WMFVIDEO_SOURCES})

list(APPEND MIKAN_WMF_VIDEO_INCL_DIRS
	${CMAKE_CURRENT_LIST_DIR}/Public
	${CMAKE_CURRENT_LIST_DIR}/Private
	${MIKAN_COMMON_WMFVIDEO_INCLUDE_DIR}
	${MIKAN_LIBRARIES_DIR}/MikanCoreApp/Public
	${MIKAN_LIBRARIES_DIR}/MikanUtility/Public
)

list(APPEND MIKAN_WMF_VIDEO_REQ_LIBS
	${MIKAN_COMMON_WMFVIDEO_LIBS}
	MikanCoreApp
	MikanUtility)

add_library(MikanWMFVideo SHARED ${MIKAN_WMF_VIDEO_SRC})
target_include_directories(MikanWMFVideo PRIVATE ${MIKAN_WMF_VIDEO_INCL_DIRS})
target_link_libraries(MikanWMFVideo PRIVATE ${MIKAN_WMF_VIDEO_REQ_LIBS})
set_target_properties(MikanWMFVideo PROPERTIES FOLDER Plugins)
set_target_properties(MikanWMFVideo PROPERTIES CXX_VISIBILITY_PRESET hidden)
target_compile_definitions(MikanWMFVideo PRIVATE MIKAN_WMF_VIDEO_EXPORTS)

# Install - copy runtime dependencies to dist folder (for release)
IF(${CMAKE_SYSTEM_NAME} MATCHES "Windows")
	install(TARGETS MikanWMFVideo
		RUNTIME DESTINATION ${MIKAN_ARCH_INSTALL_PATH})
ELSE() #Linux/Darwin
ENDIF()