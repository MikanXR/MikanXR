# Mikan Client Test App
file(GLOB UNIT_TEST_SRC
    "${CMAKE_CURRENT_LIST_DIR}/*.h"
    "${CMAKE_CURRENT_LIST_DIR}/*.cpp"
)

# ARKitVideoDeviceManagerLoader doesn't have its own CMake target yet (that lands
# with the plugin scaffolding), so pull it in directly.
list(APPEND UNIT_TEST_SRC
  ${MIKAN_EDITOR_DIR}/ECS/VideoSource/ARKitVideoDeviceManagerLoader.h
  ${MIKAN_EDITOR_DIR}/ECS/VideoSource/ARKitVideoDeviceManagerLoader.cpp
)

# The parts of the V4L2 plugin that need no camera are compiled into this executable,
# since the plugin exports only its two module entry points.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  find_package(JPEG REQUIRED)
  list(APPEND UNIT_TEST_SRC
    ${MIKAN_COMMON_V4L2VIDEO_INCLUDE_DIR}/V4L2DeviceInfo.h
    ${MIKAN_COMMON_V4L2VIDEO_INCLUDE_DIR}/V4L2DeviceInfo.cpp
    ${MIKAN_COMMON_V4L2VIDEO_INCLUDE_DIR}/V4L2JpegDecoder.h
    ${MIKAN_COMMON_V4L2VIDEO_INCLUDE_DIR}/V4L2JpegDecoder.cpp
  )
endif()

# Likewise the parts of the AVFoundation plugin that need no camera
if(APPLE)
  list(APPEND UNIT_TEST_SRC
    ${MIKAN_COMMON_AVFVIDEO_INCLUDE_DIR}/AVFDeviceInfo.h
    ${MIKAN_COMMON_AVFVIDEO_INCLUDE_DIR}/AVFDeviceInfo.cpp
    ${MIKAN_COMMON_AVFVIDEO_INCLUDE_DIR}/UvcCameraControl.h
    ${MIKAN_COMMON_AVFVIDEO_INCLUDE_DIR}/UvcCameraControl.cpp
  )
endif()

# The SteamVR plugin's settings file handling, reconnect schedule, and tracking origin math, which have no SteamVR in them
list(APPEND UNIT_TEST_SRC
  ${MIKAN_PLUGINS_DIR}/MikanSteamVR/Private/SteamVRSettingsProfile.h
  ${MIKAN_PLUGINS_DIR}/MikanSteamVR/Private/SteamVRSettingsProfile.cpp
  ${MIKAN_PLUGINS_DIR}/MikanSteamVR/Private/SteamVRReconnectSchedule.h
  ${MIKAN_PLUGINS_DIR}/MikanSteamVR/Private/SteamVRTrackingOrigin.h
  ${MIKAN_PLUGINS_DIR}/MikanSteamVR/Private/SteamVRTrackingOrigin.cpp
)

# The PipeWire transport's format table, which the shared texture library keeps private
if(MIKAN_PIPEWIRE_FOUND)
  list(APPEND UNIT_TEST_SRC
    ${MIKAN_LIBRARIES_DIR}/MikanSharedTexture/Private/PipeWire/PipeWireFormat.h
    ${MIKAN_LIBRARIES_DIR}/MikanSharedTexture/Private/PipeWire/PipeWireFormat.cpp
  )
endif()

# NOTE: ARKitRTPHeaderExtension.h/.cpp (ticket C3) is deliberately NOT pulled in
# here directly. It registers named GObject/GstMeta types
# (G_DEFINE_TYPE, gst_meta_api_type_register) - GLib's type registry is process-
# global and shared across DLL boundaries, so compiling this file into both this
# executable AND MikanARKitVideo.dll (which also globs it - see that plugin's
# CMakeLists.txt) causes a duplicate-name type registration failure as soon as
# both copies' registration code runs in the same process (confirmed empirically:
# "cannot register existing type 'ARKitRTPHeaderExtension'" once the DLL is
# loaded by arkit_video_source_system's tests). It's only exercised indirectly,
# through the already-loaded plugin DLL, same as MikanARKitVideoDevice.cpp itself.

# CudaGLInterop.h/.cpp (ticket D4; NV12 planes as of "Phase 6") is plain CUDA
# Driver API C++ - no GObject/GstMeta registration, so (unlike
# ARKitRTPHeaderExtension.cpp above) it's safe to dual-compile into both this
# executable and MikanARKitVideo.dll. Needs the CUDA Toolkit headers/driver lib,
# so it is gated on MIKAN_ARKIT_CUDA_ENABLED, which is GStreamer plus a CUDA
# Toolkit new enough for the plugin's hardware tier (see ThirdParty.cmake).
# Additionally needs MikanRenderer (IMkTexture), which the suite links in every
# configuration below, and GLEW (GLuint/GL_TEXTURE_2D
# types, required before cudaGL.h) - compiling it here proves it builds cleanly
# against the real headers/libs on every run, even though its actual CUDA-GL
# registration/mapping behavior needs a live GL context this headless console
# test executable doesn't have (see arkit_cuda_gl_interop_unit_tests.cpp's own
# notes on what is/isn't covered here). MIKAN_ARKIT_CUDA_GL_INTEROP_AVAILABLE
# gates that test file's actual test body (vs. a skip stub) on this block having
# run - there's no PTX/kernel module to gate on anymore since "Phase 6" moved
# NV12->RGBA conversion out of CUDA entirely.
if(MIKAN_ARKIT_CUDA_ENABLED)
  list(APPEND UNIT_TEST_SRC
    ${MIKAN_PLUGINS_DIR}/MikanARKitVideo/Private/Cuda/CudaDriverVersion.h
    ${MIKAN_PLUGINS_DIR}/MikanARKitVideo/Private/Cuda/CudaDriverVersion.cpp
    ${MIKAN_PLUGINS_DIR}/MikanARKitVideo/Private/Cuda/CudaGLInterop.h
    ${MIKAN_PLUGINS_DIR}/MikanARKitVideo/Private/Cuda/CudaGLInterop.cpp
    ${MIKAN_PLUGINS_DIR}/MikanARKitVideo/Private/Cuda/CudaDriverLoader.cpp
  )

  list(APPEND UNIT_TEST_INCL_DIRS
    ${CUDA_TOOLKIT_INCLUDE_DIR}
    ${MIKAN_PLUGINS_DIR}/MikanARKitVideo/Private/Cuda
    ${MIKAN_GL_INCLUDE_DIRS}
  )

  list(APPEND UNIT_TEST_LIBS
    ${CUDA_DRIVER_LIBRARY}
    ${MIKAN_GL_LIBRARIES}
  )
  # The interop test makes its own OpenGL context, through EGL on Linux
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    list(APPEND UNIT_TEST_LIBS OpenGL::EGL)
  endif()
endif()

# The audio module compiles the suite's one configuru implementation, so it stays out of
# the unity build where an earlier configuru include would swallow it
set_source_files_properties(${CMAKE_CURRENT_LIST_DIR}/audio_unit_tests.cpp
  PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)

list(APPEND UNIT_TEST_INCL_DIRS
  ${CMAKE_CURRENT_LIST_DIR}
  ${RFK_INCLUDE_DIR}
  ${NLOHMANN_JSON_INCLUDE_DIR}
  ${RFK_GENERATED_ROOT_DIR}/UnitTests
  ${RFK_GENERATED_ROOT_DIR}/MikanSerialization
  ${RFK_GENERATED_ROOT_DIR}/MikanClientCore
  ${RFK_GENERATED_ROOT_DIR}/MikanClientAPI
  ${MIKAN_LIBRARIES_DIR}/MikanClientCore/Public
  ${MIKAN_LIBRARIES_DIR}/MikanClientAPI/Public
  ${MIKAN_LIBRARIES_DIR}/MikanCoreApp/Public
  ${MIKAN_LIBRARIES_DIR}/MikanMath/Public
  ${MIKAN_LIBRARIES_DIR}/MikanOnnx/Public
  ${MIKAN_LIBRARIES_DIR}/MikanRenderer/Public
  ${MIKAN_LIBRARIES_DIR}/MikanSerialization/Public
  ${MIKAN_LIBRARIES_DIR}/MikanUtility/Public
  ${MIKAN_PLUGINS_DIR}/MikanARKitVideo/Private
  ${MIKAN_EDITOR_DIR}/ECS/VideoSource
  ${ROOT_DIR}/thirdparty/glm/
)

list(APPEND UNIT_TEST_LIBS 
  ${RFK_LIBRARIES}
  MikanAudio
  MikanClientCore
  MikanClientAPI
  MikanCoreApp
  MikanMath
  MikanOnnx
  MikanRenderer
  MikanSerialization
  MikanUtility
)

add_executable(unit_test_suite_cpp ${UNIT_TEST_SRC})
target_include_directories(unit_test_suite_cpp PUBLIC ${UNIT_TEST_INCL_DIRS})
target_link_libraries(unit_test_suite_cpp ${UNIT_TEST_LIBS})
target_compile_definitions(unit_test_suite_cpp PRIVATE ENABLE_SERIALIZATION_REFLECTION)
target_compile_definitions(unit_test_suite_cpp PRIVATE JSON_DISABLE_ENUM_SERIALIZATION=1)
target_compile_definitions(unit_test_suite_cpp PRIVATE ENABLE_MIKANCORE_REFLECTION)
target_compile_definitions(unit_test_suite_cpp PRIVATE ENABLE_MIKANAPI_REFLECTION)
# csharp_interop_unit_tests reads bindings/csharp/Native/MikanCoreNative.cs, which is source rather
# than a build artifact, so it needs the repo it was configured from
target_compile_definitions(unit_test_suite_cpp PRIVATE MIKAN_REPO_ROOT_DIR="${ROOT_DIR}")
if(MIKAN_ARKIT_CUDA_ENABLED)
  target_compile_definitions(unit_test_suite_cpp PRIVATE MIKAN_ARKIT_CUDA_GL_INTEROP_AVAILABLE)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_compile_definitions(unit_test_suite_cpp PRIVATE MIKAN_V4L2_VIDEO_AVAILABLE)
  target_include_directories(unit_test_suite_cpp PRIVATE ${MIKAN_COMMON_V4L2VIDEO_INCLUDE_DIR})
  target_link_libraries(unit_test_suite_cpp JPEG::JPEG)
endif()
if(APPLE)
  target_compile_definitions(unit_test_suite_cpp PRIVATE MIKAN_AVF_VIDEO_AVAILABLE)
  target_include_directories(unit_test_suite_cpp PRIVATE ${MIKAN_COMMON_AVFVIDEO_INCLUDE_DIR})
  target_link_libraries(unit_test_suite_cpp "-framework IOKit" "-framework CoreFoundation")
endif()
target_include_directories(unit_test_suite_cpp PRIVATE ${MIKAN_PLUGINS_DIR}/MikanSteamVR/Private)
if(MIKAN_PIPEWIRE_FOUND)
  target_compile_definitions(unit_test_suite_cpp PRIVATE MIKAN_PIPEWIRE_TRANSPORT_AVAILABLE)
  target_include_directories(unit_test_suite_cpp PRIVATE
    ${MIKAN_LIBRARIES_DIR}/MikanSharedTexture/Public
    ${MIKAN_LIBRARIES_DIR}/MikanSharedTexture/Private)
  # Headers only: the format table names SPA and DRM constants and calls neither library
  target_include_directories(unit_test_suite_cpp SYSTEM PRIVATE ${PIPEWIRE_INCLUDE_DIRS} ${LIBDRM_INCLUDE_DIRS})
endif()
SET_TARGET_PROPERTIES(unit_test_suite_cpp PROPERTIES FOLDER Test)

# Create the command to run RefurekuGenerator.
# The output directory is made first: the generator resolves a directory that exists to
# its canonical path, and one it has to create only to an absolute path that still holds
# the settings file's "..", which not every platform collapses and which then corrupts
# the include path written into each generated source.
add_custom_target(unit_test_suite_reflection
					WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}"
					COMMAND ${CMAKE_COMMAND} -E make_directory "${RFK_GENERATED_ROOT_DIR}/UnitTests"
					COMMAND "${RFK_GENERATOR_EXE}" ${RFK_GENERATOR_ARGS} "${CMAKE_CURRENT_LIST_DIR}/RefurekuSettings.toml") 
set_target_properties(unit_test_suite_reflection PROPERTIES FOLDER Test)
add_dependencies(unit_test_suite_reflection RefurekuGeneratorRuntime)

# Run the RefurekuGenerator BEFORE building the project to refresh generated files
add_dependencies(unit_test_suite_cpp unit_test_suite_reflection)
add_dependencies(unit_test_suite_cpp MikanClientCore)
add_dependencies(unit_test_suite_cpp MikanClientAPI)
add_dependencies(unit_test_suite_cpp MikanCoreApp)
add_dependencies(unit_test_suite_cpp MikanMath)
add_dependencies(unit_test_suite_cpp MikanRenderer)
add_dependencies(unit_test_suite_cpp MikanSerialization)
add_dependencies(unit_test_suite_cpp MikanSharedTexture)
add_dependencies(unit_test_suite_cpp MikanUtility)
if(MIKAN_WITH_ARKIT_VIDEO)
  add_dependencies(unit_test_suite_cpp MikanARKitVideo)
endif()

# Post build - copy runtime dependencies to binary build folder (for debugging)
IF(${CMAKE_SYSTEM_NAME} MATCHES "Windows") 
  add_custom_command(
    TARGET unit_test_suite_cpp POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy 
	$<TARGET_FILE_DIR:MikanClientAPI>/MikanClientAPI.dll 
	$<TARGET_FILE_DIR:unit_test_suite_cpp>)
  add_custom_command(
    TARGET unit_test_suite_cpp POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy 
	$<TARGET_FILE_DIR:MikanClientCore>/MikanClientCore.dll 
	$<TARGET_FILE_DIR:unit_test_suite_cpp>)
  add_custom_command(
	TARGET unit_test_suite_cpp POST_BUILD
	COMMAND ${CMAKE_COMMAND} -E copy
	$<TARGET_FILE_DIR:MikanCoreApp>/MikanCoreApp.dll
	$<TARGET_FILE_DIR:unit_test_suite_cpp>)
  add_custom_command(
	TARGET unit_test_suite_cpp POST_BUILD
	COMMAND ${CMAKE_COMMAND} -E copy
	$<TARGET_FILE_DIR:MikanSharedTexture>/MikanSharedTexture.dll
	$<TARGET_FILE_DIR:unit_test_suite_cpp>)
  add_custom_command(
    TARGET unit_test_suite_cpp POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy ${GLEW_SHARED_LIBRARIES} $<TARGET_FILE_DIR:unit_test_suite_cpp>)
  # ONNX Runtime + DirectML (needed by the onnx unit test module)
  add_custom_command(
    TARGET unit_test_suite_cpp POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy
    ${ONNXRUNTIME_SHARED_LIBRARIES}
    $<TARGET_FILE_DIR:unit_test_suite_cpp>)
  add_custom_command(
	TARGET unit_test_suite_cpp POST_BUILD
	COMMAND ${CMAKE_COMMAND} -E copy
	$<TARGET_FILE_DIR:MikanMath>/MikanMath.dll
	$<TARGET_FILE_DIR:unit_test_suite_cpp>)
  add_custom_command(
	TARGET unit_test_suite_cpp POST_BUILD
	COMMAND ${CMAKE_COMMAND} -E copy
	$<TARGET_FILE_DIR:MikanSerialization>/MikanSerialization.dll
	$<TARGET_FILE_DIR:unit_test_suite_cpp>)
  add_custom_command(
	TARGET unit_test_suite_cpp POST_BUILD
	COMMAND ${CMAKE_COMMAND} -E copy
	$<TARGET_FILE_DIR:MikanUtility>/MikanUtility.dll
	$<TARGET_FILE_DIR:unit_test_suite_cpp>)
  add_custom_command(
    TARGET unit_test_suite_cpp POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy 
    "${SPOUT2_SHARED_LIBRARIES}" 
    $<TARGET_FILE_DIR:unit_test_suite_cpp>)
  add_custom_command(
	TARGET unit_test_suite_cpp POST_BUILD
	COMMAND ${CMAKE_COMMAND} -E copy
	"${RFK_SHARED_LIBRARIES}"
	$<TARGET_FILE_DIR:unit_test_suite_cpp>)
  if(MIKAN_WITH_ARKIT_VIDEO)
    add_custom_command(
	  TARGET unit_test_suite_cpp POST_BUILD
	  COMMAND ${CMAKE_COMMAND} -E copy
	  $<TARGET_FILE_DIR:MikanARKitVideo>/MikanARKitVideo.dll
	  $<TARGET_FILE_DIR:unit_test_suite_cpp>)
  endif()
  # The suite links MikanRenderer, and MikanARKitVideo.dll needs it beside it as well
  add_custom_command(
	TARGET unit_test_suite_cpp POST_BUILD
	COMMAND ${CMAKE_COMMAND} -E copy
	$<TARGET_FILE_DIR:MikanRenderer>/MikanRenderer.dll
	$<TARGET_FILE_DIR:unit_test_suite_cpp>)
ELSE() #Linux/Darwin
ENDIF()

# No install rule: the unit test suite runs from the build tree and is not part of the shipped app.