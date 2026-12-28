# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

## Mikan AVFoundation Video Plugin Library
## =======================================

MESSAGE(STATUS "Generating Mikan AVFoundation Video Project")

file(GLOB MIKAN_AVF_VIDEO_HEADER
	"${CMAKE_CURRENT_LIST_DIR}/Public/*.h"
)

file(GLOB MIKAN_AVF_VIDEO_PRIVATE_SRC
	"${CMAKE_CURRENT_LIST_DIR}/Private/*.h"
	"${CMAKE_CURRENT_LIST_DIR}/Private/*.cpp"
)

file(GLOB MIKAN_AVF_VIDEO_SRC
	${MIKAN_AVF_VIDEO_HEADER}
	${MIKAN_AVF_VIDEO_PRIVATE_SRC}
)

# The capture backend itself is shared with MikanTrack. This plugin adds the module entry points.
list(APPEND MIKAN_AVF_VIDEO_SRC ${MIKAN_COMMON_AVFVIDEO_SOURCES})

source_group("Public" FILES ${MIKAN_AVF_VIDEO_HEADER})
source_group("Private" FILES ${MIKAN_AVF_VIDEO_PRIVATE_SRC})
source_group("MikanCommon" FILES ${MIKAN_COMMON_AVFVIDEO_SOURCES})

list(APPEND MIKAN_AVF_VIDEO_INCL_DIRS
	${CMAKE_CURRENT_LIST_DIR}/Public
	${CMAKE_CURRENT_LIST_DIR}/Private
	${MIKAN_COMMON_AVFVIDEO_INCLUDE_DIR}
	${MIKAN_LIBRARIES_DIR}/MikanCoreApp/Public
	${MIKAN_LIBRARIES_DIR}/MikanUtility/Public
)

list(APPEND MIKAN_AVF_VIDEO_REQ_LIBS
	${MIKAN_COMMON_AVFVIDEO_LIBS}
	MikanCoreApp
	MikanUtility)

add_library(MikanAVFVideo SHARED ${MIKAN_AVF_VIDEO_SRC})
target_include_directories(MikanAVFVideo PRIVATE ${MIKAN_AVF_VIDEO_INCL_DIRS})
target_link_libraries(MikanAVFVideo PRIVATE ${MIKAN_AVF_VIDEO_REQ_LIBS})
set_target_properties(MikanAVFVideo PROPERTIES FOLDER Plugins)
set_target_properties(MikanAVFVideo PROPERTIES CXX_VISIBILITY_PRESET hidden OBJCXX_VISIBILITY_PRESET hidden)
target_compile_definitions(MikanAVFVideo PRIVATE MIKAN_AVF_VIDEO_EXPORTS)

# The Objective-C++ sources hold framework objects in C++ structures, which
# needs reference counting done by the compiler, and their framework headers
# stay out of a unity translation unit
set_source_files_properties(${MIKAN_COMMON_AVFVIDEO_OBJCXX_SOURCES} PROPERTIES
	COMPILE_OPTIONS "-fobjc-arc"
	SKIP_UNITY_BUILD_INCLUSION ON)

install(TARGETS MikanAVFVideo
		LIBRARY DESTINATION ${MIKAN_ARCH_INSTALL_PATH})
