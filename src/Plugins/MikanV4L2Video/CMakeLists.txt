# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

## Mikan V4L2 Video Plugin Library
## ===============================

MESSAGE(STATUS "Generating Mikan V4L2 Video Project")

file(GLOB MIKAN_V4L2_VIDEO_HEADER
	"${CMAKE_CURRENT_LIST_DIR}/Public/*.h"
)

file(GLOB MIKAN_V4L2_VIDEO_PRIVATE_SRC
	"${CMAKE_CURRENT_LIST_DIR}/Private/*.h"
	"${CMAKE_CURRENT_LIST_DIR}/Private/*.cpp"
)

file(GLOB MIKAN_V4L2_VIDEO_SRC
	${MIKAN_V4L2_VIDEO_HEADER}
	${MIKAN_V4L2_VIDEO_PRIVATE_SRC}
)

# The capture backend itself is shared with MikanTrack. This plugin adds the module entry points.
list(APPEND MIKAN_V4L2_VIDEO_SRC ${MIKAN_COMMON_V4L2VIDEO_SOURCES})

source_group("Public" FILES ${MIKAN_V4L2_VIDEO_HEADER})
source_group("Private" FILES ${MIKAN_V4L2_VIDEO_PRIVATE_SRC})
source_group("MikanCommon" FILES ${MIKAN_COMMON_V4L2VIDEO_SOURCES})

# Motion-JPEG modes are decoded here, before the frame reaches the editor
find_package(JPEG REQUIRED)

list(APPEND MIKAN_V4L2_VIDEO_INCL_DIRS
	${CMAKE_CURRENT_LIST_DIR}/Public
	${CMAKE_CURRENT_LIST_DIR}/Private
	${MIKAN_COMMON_V4L2VIDEO_INCLUDE_DIR}
	${MIKAN_LIBRARIES_DIR}/MikanCoreApp/Public
	${MIKAN_LIBRARIES_DIR}/MikanUtility/Public
)

list(APPEND MIKAN_V4L2_VIDEO_REQ_LIBS
	${MIKAN_COMMON_V4L2VIDEO_LIBS}
	MikanCoreApp
	MikanUtility)

add_library(MikanV4L2Video SHARED ${MIKAN_V4L2_VIDEO_SRC})
target_include_directories(MikanV4L2Video PRIVATE ${MIKAN_V4L2_VIDEO_INCL_DIRS})
target_link_libraries(MikanV4L2Video PRIVATE ${MIKAN_V4L2_VIDEO_REQ_LIBS})
set_target_properties(MikanV4L2Video PROPERTIES FOLDER Plugins)
set_target_properties(MikanV4L2Video PROPERTIES CXX_VISIBILITY_PRESET hidden)
target_compile_definitions(MikanV4L2Video PRIVATE MIKAN_V4L2_VIDEO_EXPORTS)

install(TARGETS MikanV4L2Video
		LIBRARY DESTINATION ${MIKAN_ARCH_INSTALL_PATH})
