# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

## Mikan ARKit Video Plugin DLL
## ============================

MESSAGE(STATUS "Generating Mikan ARKit Video DLL Project")

file(GLOB MIKAN_ARKIT_VIDEO_HEADER
	"${CMAKE_CURRENT_LIST_DIR}/Public/*.h"
)

file(GLOB MIKAN_ARKIT_VIDEO_PRIVATE_SRC
	"${CMAKE_CURRENT_LIST_DIR}/Private/*.h"
	"${CMAKE_CURRENT_LIST_DIR}/Private/*.cpp"
)

# Non-recursive GLOB above doesn't reach Private/Cuda/ - globbed separately.
# Plain CUDA Driver API C++ (CudaGLInterop, CudaErrorHandling) - no .cu/PTX build
# step needed since "Phase 6" replaced the NV12->RGBA CUDA kernel with a GLSL
# shader pass on the Editor side; this plugin now only does CUDA-GL texture
# registration and device-to-array plane copies.
# They are the hardware decode tier, built only where the CUDA Toolkit was found.
set(MIKAN_ARKIT_VIDEO_CUDA_SRC)
if(MIKAN_ARKIT_CUDA_ENABLED)
	file(GLOB MIKAN_ARKIT_VIDEO_CUDA_SRC
		"${CMAKE_CURRENT_LIST_DIR}/Private/Cuda/*.h"
		"${CMAKE_CURRENT_LIST_DIR}/Private/Cuda/*.cpp"
	)
endif()

file(GLOB MIKAN_ARKIT_VIDEO_SRC
	${MIKAN_ARKIT_VIDEO_HEADER}
	${MIKAN_ARKIT_VIDEO_PRIVATE_SRC}
	${MIKAN_ARKIT_VIDEO_CUDA_SRC}
)

source_group("Public" FILES ${MIKAN_ARKIT_VIDEO_HEADER})
source_group("Private" FILES ${MIKAN_ARKIT_VIDEO_PRIVATE_SRC})
source_group("Private\\Cuda" FILES ${MIKAN_ARKIT_VIDEO_CUDA_SRC})

list(APPEND MIKAN_ARKIT_VIDEO_INCL_DIRS
	${CMAKE_CURRENT_LIST_DIR}/Public
	${CMAKE_CURRENT_LIST_DIR}/Private
	${MIKAN_LIBRARIES_DIR}/MikanCoreApp/Public
	${MIKAN_LIBRARIES_DIR}/MikanRenderer/Public
	${MIKAN_LIBRARIES_DIR}/MikanUtility/Public
	${GSTREAMER_INCLUDE_DIR}
	${GSTREAMER_RTP_INCLUDE_DIR}
	${GLIB2_INCLUDE_DIR}
)

list(APPEND MIKAN_ARKIT_VIDEO_REQ_LIBS
	${GLIB2_LIBRARIES}
	${GOBJECT_LIBRARIES}
	${GSTREAMER_LIBRARY}
	${GSTREAMER_APP_LIBRARY}
	${GSTREAMER_BASE_LIBRARY}
	${GSTREAMER_VIDEO_LIBRARY}
	${GSTREAMER_RTP_LIBRARY}
	MikanCoreApp
	MikanRenderer
	MikanUtility)

# What the hardware tier adds: GStreamer's CUDA memory, the CUDA Driver API, and the GL
# loader its CUDA-GL interop registers textures through
if(MIKAN_ARKIT_CUDA_ENABLED)
	list(APPEND MIKAN_ARKIT_VIDEO_INCL_DIRS
		${GSTREAMER_CUDA_INCLUDE_DIR}
		${CUDA_TOOLKIT_INCLUDE_DIR}
		${MIKAN_GL_INCLUDE_DIRS}
	)
	list(APPEND MIKAN_ARKIT_VIDEO_REQ_LIBS
		${GSTREAMER_CUDA_LIBRARY}
		${CUDA_DRIVER_LIBRARY}
		${MIKAN_GL_LIBRARIES}
	)
endif()

add_library(MikanARKitVideo SHARED ${MIKAN_ARKIT_VIDEO_SRC})
target_include_directories(MikanARKitVideo PRIVATE ${MIKAN_ARKIT_VIDEO_INCL_DIRS})
target_link_libraries(MikanARKitVideo PRIVATE ${MIKAN_ARKIT_VIDEO_REQ_LIBS})
set_target_properties(MikanARKitVideo PROPERTIES FOLDER Plugins)
set_target_properties(MikanARKitVideo PROPERTIES CXX_VISIBILITY_PRESET hidden)
target_compile_definitions(MikanARKitVideo PRIVATE MIKAN_ARKIT_VIDEO_EXPORTS)
if(MIKAN_ARKIT_CUDA_ENABLED)
	target_compile_definitions(MikanARKitVideo PRIVATE MIKAN_ARKIT_CUDA_TIER)
endif()

# Install - copy runtime dependencies to dist folder (for release)
IF(${CMAKE_SYSTEM_NAME} MATCHES "Windows")
	install(TARGETS MikanARKitVideo
		RUNTIME DESTINATION ${MIKAN_ARCH_INSTALL_PATH})
ELSE() #Linux/Darwin
	install(TARGETS MikanARKitVideo
			LIBRARY DESTINATION ${MIKAN_ARCH_INSTALL_PATH})
ENDIF()
