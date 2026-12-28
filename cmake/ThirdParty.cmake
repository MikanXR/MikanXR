# SPDX-AI-Disclosure: ai-assisted
# SPDX-AI-Provider: Anthropic

include(FindPackageHandleStandardArgs)
include(FetchContent)

if (POLICY CMP0074)
  cmake_policy(SET CMP0074 NEW)
endif()

if (POLICY CMP0122)
	cmake_policy(SET CMP0122 NEW)
endif()

if (POLICY CMP0146)
	cmake_policy(SET CMP0146 OLD)
endif()

# Each platform's InitialSetup script fetches or builds the libraries below. On Linux
# several are distro packages. On Windows and macOS all of them land under deps/.

# Required core libraries on various platforms
set(MIKAN_EXTRA_LIBS "")
if (WIN32) 
  list(APPEND MIKAN_EXTRA_LIBS opengl32 mfplat mf mfuuid shlwapi winmm wsock32 ws2_32)
elseif (APPLE)
  find_library(cocoa_library Cocoa)
  find_library(opengl_library OpenGL)
  find_library(corevideo_library CoreVideo)
  find_library(iokit_library IOKit)
  list(APPEND MIKAN_EXTRA_LIBS ${cocoa_library} ${opengl_library} ${corevideo_library} ${iokit_library})
elseif(CMAKE_SYSTEM MATCHES "Linux")
  # SDL owns the window system calls, so no X11 library is linked directly
  list(APPEND MIKAN_EXTRA_LIBS GL pthread dl rt)
endif()

# Configuru
set (CONFIGURU_INCLUDE_DIR ${ROOT_DIR}/thirdparty/Configuru)

# dylib is header only, and its own install rules write its header, pkg-config file, and CMake
# package files, none of which belong in the app tree. They also name CMAKE_INSTALL_LIBDIR,
# which is empty on a first configure and sends the pkg-config file to the filesystem root.
# CMake 3.28 can leave a fetched project's install rules out.
set (DYLIB_FETCH_OPTIONS)
if (NOT CMAKE_VERSION VERSION_LESS 3.28)
  set (DYLIB_FETCH_OPTIONS EXCLUDE_FROM_ALL)
endif()
FetchContent_Declare(
    dylib
    GIT_REPOSITORY "https://github.com/martin-olivier/dylib"
    GIT_TAG        "v2.2.1"
    ${DYLIB_FETCH_OPTIONS}
)
FetchContent_MakeAvailable(dylib)

# MikanCommon holds the sources this repo shares with MikanTrack. It builds no library: its
# file lists are compiled into MikanUtility, MikanCoreApp, and the USB camera plugins. The pin
# is a full commit, so a build is reproducible. Setting FETCHCONTENT_SOURCE_DIR_MIKANCOMMON
# builds against a local checkout in its place, and the status line below shows which was used.
FetchContent_Declare(
    MikanCommon
    GIT_REPOSITORY "https://github.com/MikanXR/MikanCommon"
    GIT_TAG        "48a298b9f8509c04df2386af648687cf554070e6"
)
FetchContent_MakeAvailable(MikanCommon)
include(${mikancommon_SOURCE_DIR}/cmake/MikanCommonSources.cmake)
MESSAGE(STATUS "MikanCommon sources: ${mikancommon_SOURCE_DIR}")

# OpenCV
# Override by adding "-DOpenCV_DIR=C:\path\to\opencv\build" to your cmake command
# The Windows pack's OpenCVConfig.cmake maps MSVC_VERSION to a runtime folder only up to
# 194x (VS2022) and finds no binaries for the VS2026 compiler. The pack ships vc16 binaries,
# which toolsets since VS2015 link against, so name them directly for newer compilers.
if (MSVC AND MSVC_VERSION GREATER_EQUAL 1950 AND NOT DEFINED OpenCV_RUNTIME)
	set (OpenCV_ARCH x64)
	set (OpenCV_RUNTIME vc16)
endif()
find_package(OpenCV REQUIRED)

# OpenVR
# Override by adding -DOPENVR_ROOT_DIR=... -DOPENVR_HEADERS_ROOT_DIR=...
find_package(OpenVR REQUIRED)

# SDL
find_package(SDL2 REQUIRED)
find_package(SDL2_image REQUIRED)
find_package(SDL2TTF REQUIRED)
if (APPLE)
	# The sources include <SDL2/SDL.h>, and the find modules name the SDL2 folders themselves
	list(APPEND SDL2_INCLUDE_DIR "${SDL2_INCLUDE_DIR}/..")
	list(APPEND SDL2_IMAGE_INCLUDE_DIR "${SDL2_IMAGE_INCLUDE_DIR}/..")
	list(APPEND SDL2TTF_INCLUDE_DIR "${SDL2TTF_INCLUDE_DIR}/..")
endif()

# The OpenGL loader: GLEW on Windows, glad (vendored in thirdparty/glad) on Linux, where the
# editor's contexts are made through EGL and the distro's GLEW is built for GLX, and on macOS,
# where nothing ships a GLEW for the app to bundle
if (WIN32)
  set (GLEW_INCLUDE_DIRS ${ROOT_DIR}/deps/glew-2.2.0/include)
  set (GLEW_LIBRARIES ${ROOT_DIR}/deps/glew-2.2.0/lib/Release/x64/glew32.lib)
  set (GLEW_SHARED_LIBRARIES ${ROOT_DIR}/deps/glew-2.2.0/bin/Release/x64/glew32.dll)
  set (MIKAN_GL_LOADER_INCLUDE_DIRS ${GLEW_INCLUDE_DIRS})
  set (MIKAN_GL_LOADER_LIBRARIES ${GLEW_LIBRARIES})
else()
  set (MIKAN_GL_LOADER_INCLUDE_DIRS ${ROOT_DIR}/thirdparty/glad/include)
  set (MIKAN_GL_LOADER_LIBRARIES glad)
  if (NOT APPLE)
    # The system EGL, which the window layer makes its contexts with
    find_package(OpenGL REQUIRED COMPONENTS EGL)
    find_package(X11 REQUIRED)
  endif()
endif()

# OpenGL as the project's sources reach it: through MkGL.h, which picks the loader. These
# two variables are what a target that calls OpenGL adds, in place of naming the loader.
set (MIKAN_GL_INCLUDE_DIRS ${ROOT_DIR}/src/Libraries/MikanGL/Public ${MIKAN_GL_LOADER_INCLUDE_DIRS})
set (MIKAN_GL_LIBRARIES ${MIKAN_GL_LOADER_LIBRARIES})

# libharu (PDF writer)
if (WIN32)
  set (LIBHARU_INCLUDE_DIRS ${ROOT_DIR}/deps/libharu-2.4.5-static/include)
  set (LIBHARU_LIBRARIES
    ${ROOT_DIR}/deps/libharu-2.4.5-static/lib/hpdf.lib
    ${ROOT_DIR}/deps/libharu-2.4.5-static/lib/zlibstatic.lib
    ${ROOT_DIR}/deps/libharu-2.4.5-static/lib/libpng16_static.lib
  )
else()
  # The distro package on Linux, which links its own zlib and libpng. On macOS it is the
  # static library InitialSetup_macOS.sh builds, which leaves zlib and the libpng built
  # beside it to whoever links it.
  find_path(LIBHARU_INCLUDE_DIRS hpdf.h REQUIRED)
  find_library(LIBHARU_LIBRARIES NAMES hpdf REQUIRED)
  if (APPLE)
    find_package(ZLIB REQUIRED)
    set (LIBHARU_LIBRARIES ${LIBHARU_LIBRARIES} ${ROOT_DIR}/deps/libpng/lib/libpng16.a ZLIB::ZLIB)
  endif()
endif()

# Refureku
# Built from source out of the submodule rather than consumed as a prebuilt package. The
# submodule's own Refureku/CMakeLists.txt is deliberately skipped and its two children are
# added directly: that file hardcodes the archive/library/runtime output directories to
# ${CMAKE_BINARY_DIR}/Bin and /Lib, which would put the subtree's output on top of the
# flattened build/bin CI configures. Adding Generator/ and Library/ directly leaves the
# directories below in control. It also skips the submodule root's include(CTest) and its
# Dist target, which exists to assemble the prebuilt package this replaced.
set (RFK_DIR ${ROOT_DIR}/thirdparty/Refureku/Refureku)
set (RFK_INCLUDE_DIR ${RFK_DIR}/Library/Include/Public)
set (RFK_GENERATED_ROOT_DIR ${ROOT_DIR}/build/RfkGenerated)

if (NOT EXISTS "${RFK_DIR}/Library/CMakeLists.txt")
	message(FATAL_ERROR
		"Refureku sources are missing. Run: git submodule update --init --recursive thirdparty/Refureku")
endif()

# This file is include()d, not add_subdirectory()d, so it shares the root's variable scope
# and anything set here reaches every Mikan target. Save what the Refureku subtree needs
# overridden and put it back afterwards.
set (RFK_SAVED_BUILD_TESTING "${BUILD_TESTING}")
set (RFK_SAVED_UNITY_BUILD "${CMAKE_UNITY_BUILD}")
set (RFK_SAVED_CXX_STANDARD "${CMAKE_CXX_STANDARD}")
set (RFK_SAVED_ARCHIVE_OUT "${CMAKE_ARCHIVE_OUTPUT_DIRECTORY}")
set (RFK_SAVED_LIBRARY_OUT "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}")
set (RFK_SAVED_RUNTIME_OUT "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")

# Kodgen declares cxx_std_17 as a floor, not a pin, so cmake/Environment.cmake's
# CMAKE_CXX_STANDARD 20 would otherwise reach it, and its vendored toml11 uses
# std::result_of, which C++20 removed. 17 is also what the prebuilt package this replaced
# was compiled as, so the Refureku objects Mikan links against are unchanged.
set (CMAKE_CXX_STANDARD 17)

# Both local generation and CI configure with CMAKE_UNITY_BUILD=ON, which as a cache entry
# would otherwise reach the submodule's targets too. Kodgen's vendored toml11 does not
# compile when its translation units are concatenated.
set (CMAKE_UNITY_BUILD OFF)

# Kodgen's CMakeLists includes CTest and adds its Examples and Tests subdirectories
# unconditionally. EXCLUDE_FROM_ALL below keeps those targets out of the build; this keeps
# Refureku's own test tree from being configured at all.
set (BUILD_TESTING OFF)

# Where the generator and the reflection runtime land. Kodgen's own CMakeLists overrides
# these again in its scope, which the staging target below compensates for.
set (CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/rfk/lib)
set (CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/rfk/bin)
set (CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/rfk/bin)


# EXCLUDE_FROM_ALL: only Refureku (linked in) and RefurekuGenerator (an add_dependencies
# target of every *Reflection step) are wanted. LibraryGenerator regenerates Refureku's own
# reflection and the Kodgen examples and tests are internal to the submodule, so none of
# them should cost a build here.
add_subdirectory(${RFK_DIR}/Generator ${CMAKE_BINARY_DIR}/rfk/Generator EXCLUDE_FROM_ALL)
add_subdirectory(${RFK_DIR}/Library ${CMAKE_BINARY_DIR}/rfk/Library EXCLUDE_FROM_ALL)

# Kodgen links libclang by bare name out of its vendored Windows binaries. Elsewhere the
# library is the system's, which sits in a versioned LLVM folder outside the default linker
# search path, so that folder is added to Kodgen's link directories. Kodgen calls only
# functions libclang has carried for many releases, so the vendored clang-c headers it
# compiles against need no matching library version.
# On macOS the library is the one in the Xcode toolchain that holds the compiler, which is
# the version the SDK's headers are written for. It is named by run path, so the generator
# carries the toolchain's folder as one.
if (APPLE)
	# The compiler CMake finds is the shim in /usr/bin, so xcrun names the real one
	execute_process(
		COMMAND xcrun --find clang
		OUTPUT_VARIABLE RFK_XCODE_CLANG
		OUTPUT_STRIP_TRAILING_WHITESPACE
		COMMAND_ERROR_IS_FATAL ANY)
	get_filename_component(RFK_XCODE_TOOLCHAIN_BIN "${RFK_XCODE_CLANG}" DIRECTORY)
	find_library(RFK_LIBCLANG_LIBRARY
		NAMES clang
		PATHS "${RFK_XCODE_TOOLCHAIN_BIN}/../lib"
		NO_DEFAULT_PATH
		REQUIRED)
elseif (NOT WIN32)
	find_library(RFK_LIBCLANG_LIBRARY
		NAMES clang
		PATHS /usr/lib/llvm-18/lib /usr/lib/llvm-19/lib /usr/lib/llvm-20/lib
		REQUIRED)
endif()
if (NOT WIN32)
	get_filename_component(RFK_LIBCLANG_DIR "${RFK_LIBCLANG_LIBRARY}" DIRECTORY)
	target_link_directories(Kodgen PUBLIC ${RFK_LIBCLANG_DIR})
	if (APPLE)
		set_target_properties(RefurekuGenerator PROPERTIES BUILD_RPATH "${RFK_LIBCLANG_DIR}")
	endif()
	message(STATUS "Refureku generator links ${RFK_LIBCLANG_LIBRARY}")
endif()

# Kodgen's CMakeLists sets its own output directories and copies libclang.dll and
# vswhere.exe beside them, in a different folder from RefurekuGenerator.exe.
# The generator loads libclang at startup and shells out to vswhere to locate the MSVC toolchain,
# and without vswhere it fails with "ParsingSettings::compilerExeName must be set to parse
# files" even though the toml sets it.
# Create a custom target to stage both beside RefurekuGenerator instead. The staging is its
# own target because a POST_BUILD command can only be attached to a target declared in the
# same directory, and RefurekuGenerator comes from the subdirectory added above.
# The target is declared on every platform so the *Reflection steps can depend on it
# unconditionally. Only Windows has anything to stage: elsewhere libclang is a system
# library the loader finds on its own, and vswhere is specific to Visual Studio.
add_custom_target(RefurekuGeneratorRuntime
	COMMENT "Staging the generator's runtime dependencies")
add_dependencies(RefurekuGeneratorRuntime RefurekuGenerator)

if (WIN32)
	set (RFK_KODGEN_THIRDPARTY ${RFK_DIR}/Generator/ThirdParty/Kodgen/Kodgen/ThirdParty)
	add_custom_command(TARGET RefurekuGeneratorRuntime POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E copy_if_different
			"${RFK_KODGEN_THIRDPARTY}/x64/Shared/libclang.dll" "$<TARGET_FILE_DIR:RefurekuGenerator>"
		COMMAND ${CMAKE_COMMAND} -E copy_if_different
			"${RFK_KODGEN_THIRDPARTY}/x64/Bin/vswhere.exe" "$<TARGET_FILE_DIR:RefurekuGenerator>")
endif()

set (BUILD_TESTING "${RFK_SAVED_BUILD_TESTING}")
set (CMAKE_UNITY_BUILD "${RFK_SAVED_UNITY_BUILD}")
set (CMAKE_CXX_STANDARD "${RFK_SAVED_CXX_STANDARD}")
set (CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${RFK_SAVED_ARCHIVE_OUT}")
set (CMAKE_LIBRARY_OUTPUT_DIRECTORY "${RFK_SAVED_LIBRARY_OUT}")
set (CMAKE_RUNTIME_OUTPUT_DIRECTORY "${RFK_SAVED_RUNTIME_OUT}")

set (RFK_LIBRARIES Refureku)
set (RFK_GENERATOR_EXE $<TARGET_FILE:RefurekuGenerator>)
set (RFK_SHARED_LIBRARIES $<TARGET_FILE:Refureku>)

# Left to itself the generator parses against the headers of every MSVC toolset in the newest
# Visual Studio install, which with 2022 and 2026 side by side is not the toolset this build
# compiles with. Pin it to the include directory of the toolset CMake picked instead:
# cl.exe lives at <toolset>/bin/Host<arch>/<arch>/cl.exe.
set (RFK_GENERATOR_ARGS "")
if (MSVC)
	get_filename_component(RFK_MSVC_BIN_DIR "${CMAKE_CXX_COMPILER}" DIRECTORY)
	get_filename_component(RFK_MSVC_TOOLSET_DIR "${RFK_MSVC_BIN_DIR}/../../.." ABSOLUTE)
	if (EXISTS "${RFK_MSVC_TOOLSET_DIR}/include/yvals_core.h")
		set (RFK_GENERATOR_ARGS --native-include-dir "${RFK_MSVC_TOOLSET_DIR}/include")
		message(STATUS "Refureku generator parses against ${RFK_MSVC_TOOLSET_DIR}/include")
	else()
		message(WARNING "No MSVC include directory found beside ${CMAKE_CXX_COMPILER}; "
			"the Refureku generator will use the headers of the newest installed Visual Studio")
	endif()
else()
	# The settings files name msvc as the compiler, which the generator can only query on
	# Windows. Hand it the include directories of the compiler CMake picked instead.
	foreach (rfk_include_dir ${CMAKE_CXX_IMPLICIT_INCLUDE_DIRECTORIES})
		list (APPEND RFK_GENERATOR_ARGS --native-include-dir "${rfk_include_dir}")
	endforeach()
	message(STATUS "Refureku generator parses against ${CMAKE_CXX_IMPLICIT_INCLUDE_DIRECTORIES}")
endif()

# Keep the submodule's targets out of the solution's top level
foreach (rfk_target Refureku RefurekuGenerator RefurekuGeneratorRuntime Kodgen LibraryGenerator
				 CppPropertiesDemoProject CppPropertiesDemoProjectGenerator
				 RunCppPropertiesGenerator ThreadingTests)
	if (TARGET ${rfk_target})
		set_target_properties(${rfk_target} PROPERTIES FOLDER ThirdParty/Refureku)
	endif()
endforeach()

# Lua
if (WIN32) 
  set (LUA_INCLUDE_DIRS ${ROOT_DIR}/thirdparty/lua/include)
  set (LUA_LIBRARIES ${ROOT_DIR}/thirdparty/lua/lua54.lib)
  set (LUA_SHARED_LIBRARIES ${ROOT_DIR}/thirdparty/lua/lua54.dll)
else()
  find_package(Lua 5.4 REQUIRED)
  set (LUA_INCLUDE_DIRS ${LUA_INCLUDE_DIR})
endif()

# LuaBridge3
set (LUA_BRIDGE_INCLUDE_DIRS ${ROOT_DIR}/thirdparty/LuaBridge3/Source)

# fast-cpp-csv-parser
set (FastCSV_INCLUDE_DIRS ${ROOT_DIR}/thirdparty/fast-cpp-csv-parser)

# ImGUI
set(IMGUI_DIR ${ROOT_DIR}/thirdparty/imgui)
set(IMGUI_SOURCE "")
list(APPEND IMGUI_SOURCE
     ${IMGUI_DIR}/backends/imgui_impl_sdl2.cpp
     ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp
     ${IMGUI_DIR}/imgui.cpp
     ${IMGUI_DIR}/imgui_draw.cpp
     ${IMGUI_DIR}/imgui_tables.cpp
     ${IMGUI_DIR}/imgui_widgets.cpp
)

# ImGui Node Editor (zoom-capable node canvas; submodule tracking the
# mikanxr-patches branch of the MikanXR fork of pthom/imgui-node-editor)
set(IMGUI_NODE_EDITOR_DIR ${ROOT_DIR}/thirdparty/imgui-node-editor)
set(IMGUI_NODE_EDITOR_SOURCE "")
list(APPEND IMGUI_NODE_EDITOR_SOURCE
     ${IMGUI_NODE_EDITOR_DIR}/crude_json.cpp
     ${IMGUI_NODE_EDITOR_DIR}/imgui_canvas.cpp
     ${IMGUI_NODE_EDITOR_DIR}/imgui_node_editor.cpp
     ${IMGUI_NODE_EDITOR_DIR}/imgui_node_editor_api.cpp
)

# ImGuizmo (transform gizmo and view cube drawn through ImGui; submodule tracking
# upstream master). The gizmo source is compiled into MikanGUI, whose DLL exports it
# through IMGUI_API. ImVectorEditor (the Bezier path editor) declares no export macro,
# so it is compiled into the editor itself. The repo's other widgets join when
# something uses them.
set(IMGUIZMO_DIR ${ROOT_DIR}/thirdparty/ImGuizmo/src)
set(IMGUIZMO_SOURCE "")
list(APPEND IMGUIZMO_SOURCE
     ${IMGUIZMO_DIR}/ImGuizmo.cpp
)
set(IMVECTOREDITOR_SOURCE "${IMGUIZMO_DIR}/ImVectorEditor.cpp")


# IXWebSocket
option(USE_ZLIB "Add ZLib support" FALSE)
option(IXWEBSOCKET_INSTALL "Install IXWebSocket" FALSE)
set (IXWEBSOCKET_DIR ${ROOT_DIR}/thirdparty/IXWebSocket/)
set (IXWEBSOCKET_INCLUDE_DIR ${IXWEBSOCKET_DIR})

# GStreamer. AUTO builds the GStreamer video plugins when GStreamer is installed and skips
# them otherwise, ON makes a missing GStreamer a configure error (release builds), and OFF
# skips them (CI's test build). MIKAN_GSTREAMER_ENABLED is the resolved answer everything
# downstream reads: MIKAN_WITH_GSTREAMER itself holds the string AUTO, which if() reads as true.
# On macOS GStreamer is the trimmed copy InitialSetup_macOS.sh puts in deps, and no other:
# the find modules skip pkg-config and the default search paths, so a copy a package
# manager installed is never linked.
if(APPLE)
  set(GSTREAMER_ROOT "${ROOT_DIR}/deps/gstreamer")
  set(MIKAN_GSTREAMER_ROOT_ONLY ON)
endif()

set(MIKAN_WITH_GSTREAMER AUTO CACHE STRING "Build the GStreamer video plugins: AUTO, ON or OFF")
set_property(CACHE MIKAN_WITH_GSTREAMER PROPERTY STRINGS AUTO ON OFF)

set(MIKAN_GSTREAMER_ENABLED OFF)
if(MIKAN_WITH_GSTREAMER STREQUAL "AUTO")
  find_package(GStreamer QUIET COMPONENTS base)
  find_package(GLIB2 QUIET)
  find_package(GObject QUIET)
  if(GSTREAMER_FOUND AND GLIB2_FOUND AND GOBJECT_LIBRARIES)
    set(MIKAN_GSTREAMER_ENABLED ON)
    MESSAGE(STATUS "GStreamer found - building the GStreamer video plugins")
  else()
    MESSAGE(STATUS "GStreamer not found - building without MikanGStreamerVideo and MikanARKitVideo (install it with tools/SetupDevEnvironment.bat, or on macOS InitialSetup_macOS.sh)")
  endif()
elseif(MIKAN_WITH_GSTREAMER)
  set(MIKAN_GSTREAMER_ENABLED ON)
  MESSAGE(STATUS "GStreamer required (MIKAN_WITH_GSTREAMER=ON)")
else()
  MESSAGE(STATUS "GStreamer disabled (MIKAN_WITH_GSTREAMER=OFF)")
endif()

if(MIKAN_GSTREAMER_ENABLED)
  find_package(GStreamer REQUIRED COMPONENTS base)
  find_package(GStreamerPluginsBase COMPONENTS app)
  find_package(GStreamerPluginsBase COMPONENTS video)
  find_package(GStreamerPluginsBase COMPONENTS rtp)
  find_package(GStreamerPluginsBase COMPONENTS cuda)

  # gst/cuda/*.h transitively include the real NVIDIA CUDA Toolkit's cuda.h/
  # cudaGL.h/cudaD3D11.h for type definitions (CUdeviceptr, CUresult, ...) - the
  # actual driver library is loaded dynamically at runtime by gstcuda-1.0.dll
  # itself (gst_cuda_load_library()), so only the Toolkit's headers are needed
  # here, not its import libs.

  # Reads CUDA_VERSION (e.g. 13010) from a Toolkit's cuda.h, or leaves out_var empty
  function(mikan_read_cuda_version toolkit_dir out_var)
    set(version "")
    if(EXISTS "${toolkit_dir}/include/cuda.h")
      file(STRINGS "${toolkit_dir}/include/cuda.h" version_line REGEX "^#define CUDA_VERSION ")
      string(REGEX MATCH "[0-9]+" version "${version_line}")
    endif()
    set(${out_var} "${version}" PARENT_SCOPE)
  endfunction()

  # cuCtxCreate grew a fourth argument in CUDA 13.0 and MikanARKitVideo calls that form,
  # so an older Toolkit is treated as absent rather than left to fail mid-compile.
  # CUDA_PATH names the most recently installed Toolkit, which can be an older one another
  # project needs, so the newest 13+ Toolkit in the default install directory is the fallback.
  set(MIKAN_CUDA_TOOLKIT_ROOT "")
  set(CUDA_TOOLKIT_VERSION "")
  set(CUDA_PATH_VERSION "")
  if(WIN32)
    if(DEFINED ENV{CUDA_PATH})
      file(TO_CMAKE_PATH "$ENV{CUDA_PATH}" cuda_path_dir)
      mikan_read_cuda_version("${cuda_path_dir}" CUDA_PATH_VERSION)
      if(CUDA_PATH_VERSION AND CUDA_PATH_VERSION GREATER_EQUAL 13000)
        set(MIKAN_CUDA_TOOLKIT_ROOT "${cuda_path_dir}")
        set(CUDA_TOOLKIT_VERSION ${CUDA_PATH_VERSION})
      endif()
    endif()
    if(NOT MIKAN_CUDA_TOOLKIT_ROOT)
      file(TO_CMAKE_PATH "$ENV{ProgramFiles}/NVIDIA GPU Computing Toolkit/CUDA" cuda_install_dir)
      file(GLOB cuda_toolkit_dirs LIST_DIRECTORIES true "${cuda_install_dir}/v*")
      foreach(toolkit_dir IN LISTS cuda_toolkit_dirs)
        mikan_read_cuda_version("${toolkit_dir}" toolkit_version)
        if(toolkit_version AND toolkit_version GREATER_EQUAL 13000
           AND (NOT CUDA_TOOLKIT_VERSION OR toolkit_version GREATER CUDA_TOOLKIT_VERSION))
          set(MIKAN_CUDA_TOOLKIT_ROOT "${toolkit_dir}")
          set(CUDA_TOOLKIT_VERSION ${toolkit_version})
        endif()
      endforeach()
    endif()
  elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # The driver API headers InitialSetup.sh fetches. No Toolkit is installed for them.
    mikan_read_cuda_version("${ROOT_DIR}/deps/cuda-headers" cuda_headers_version)
    if(cuda_headers_version AND cuda_headers_version GREATER_EQUAL 13000)
      set(MIKAN_CUDA_TOOLKIT_ROOT "${ROOT_DIR}/deps/cuda-headers")
      set(CUDA_TOOLKIT_VERSION ${cuda_headers_version})
    endif()
  endif()

  # On Windows MikanARKitVideo links the CUDA Driver API library (cuda.lib) directly for its
  # CUDA-GL interop. From 13.0 it is a static loader that opens nvcuda.dll at runtime rather
  # than an import library. A plain variable rather than find_library, whose cached hit would
  # outlive a change of Toolkit.
  # On Linux nothing is linked. The plugin opens the driver's libcuda.so.1 itself at run
  # time, so it still loads on a machine with no NVIDIA driver, and so the build needs the
  # headers alone, with GStreamer's CUDA library from the gst-plugins-bad development package.
  unset(CUDA_DRIVER_LIBRARY CACHE)
  set(CUDA_TOOLKIT_INCLUDE_DIR "")
  set(CUDA_DRIVER_LIBRARY "")
  set(MIKAN_CUDA_DRIVER_API_FOUND OFF)
  if(WIN32)
    if(MIKAN_CUDA_TOOLKIT_ROOT AND EXISTS "${MIKAN_CUDA_TOOLKIT_ROOT}/lib/x64/cuda.lib")
      set(CUDA_TOOLKIT_INCLUDE_DIR "${MIKAN_CUDA_TOOLKIT_ROOT}/include")
      set(CUDA_DRIVER_LIBRARY "${MIKAN_CUDA_TOOLKIT_ROOT}/lib/x64/cuda.lib")
      set(MIKAN_CUDA_DRIVER_API_FOUND ON)
    endif()
  elseif(MIKAN_CUDA_TOOLKIT_ROOT AND GSTREAMER_CUDA_LIBRARY AND GSTREAMER_CUDA_INCLUDE_DIR)
    set(CUDA_TOOLKIT_INCLUDE_DIR "${MIKAN_CUDA_TOOLKIT_ROOT}/include")
    set(CUDA_DRIVER_LIBRARY ${CMAKE_DL_LIBS})
    set(MIKAN_CUDA_DRIVER_API_FOUND ON)
  endif()

  # MikanARKitVideo has two decode tiers. Its hardware tier needs the CUDA driver API on top
  # of GStreamer, and MIKAN_ARKIT_CUDA_ENABLED says whether that tier and the CUDA half of
  # the unit test suite are built. The Toolkit is a separate system install on Windows, so
  # a machine can have GStreamer and not have it.
  # On Windows the plugin is built only with its hardware tier, so without the Toolkit it
  # drops out and the rest of a GStreamer build is unaffected. Elsewhere the plugin is built
  # with its software tier alone when the headers or GStreamer's CUDA library are missing.
  set(MIKAN_ARKIT_CUDA_ENABLED OFF)
  set(MIKAN_WITH_ARKIT_VIDEO OFF)
  if(WIN32 AND MIKAN_CUDA_DRIVER_API_FOUND)
    set(MIKAN_ARKIT_CUDA_ENABLED ON)
    set(MIKAN_WITH_ARKIT_VIDEO ON)
    MESSAGE(STATUS "CUDA Toolkit ${CUDA_TOOLKIT_VERSION} found at ${MIKAN_CUDA_TOOLKIT_ROOT} - building MikanARKitVideo")
  elseif(NOT WIN32)
    if(GSTREAMER_RTP_LIBRARY AND GSTREAMER_APP_LIBRARY AND GSTREAMER_VIDEO_LIBRARY)
      set(MIKAN_WITH_ARKIT_VIDEO ON)
      if(MIKAN_CUDA_DRIVER_API_FOUND)
        set(MIKAN_ARKIT_CUDA_ENABLED ON)
        MESSAGE(STATUS "Building MikanARKitVideo with hardware decode against the CUDA ${CUDA_TOOLKIT_VERSION} headers")
      else()
        MESSAGE(STATUS "Building MikanARKitVideo with software decode only (the CUDA headers or GStreamer's CUDA library were not found)")
      endif()
    else()
      MESSAGE(STATUS "GStreamer's app, video, or rtp library was not found - skipping MikanARKitVideo")
    endif()
  elseif(MIKAN_CUDA_TOOLKIT_ROOT)
    MESSAGE(STATUS "CUDA Toolkit ${CUDA_TOOLKIT_VERSION} at ${MIKAN_CUDA_TOOLKIT_ROOT} has no lib/x64/cuda.lib - skipping MikanARKitVideo")
  elseif(CUDA_PATH_VERSION)
    MESSAGE(STATUS "CUDA Toolkit ${CUDA_PATH_VERSION} at $ENV{CUDA_PATH} is older than the 13000 MikanARKitVideo needs and no newer one is installed - skipping it")
  else()
    MESSAGE(STATUS "No CUDA Toolkit 13 or newer found (set CUDA_PATH) - skipping MikanARKitVideo")
  endif()
  find_package(GLIB2 REQUIRED)
  find_package(GObject REQUIRED)
  set(GSTREAMER_BIN_DIR ${GSTREAMER_ROOT}/bin)
else()
  set(MIKAN_ARKIT_CUDA_ENABLED OFF)
  set(MIKAN_WITH_ARKIT_VIDEO OFF)
endif()

# Avahi, through which the editor advertises itself on the network on Linux. Windows
# and macOS register with the system's own DNS-SD service. A Linux build without Avahi
# never advertises.
set(MIKAN_AVAHI_FOUND OFF)
if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
  find_package(PkgConfig QUIET)
  if (PKG_CONFIG_FOUND)
    pkg_check_modules(AVAHI_CLIENT IMPORTED_TARGET avahi-client)
    if (AVAHI_CLIENT_FOUND)
      set(MIKAN_AVAHI_FOUND ON)
    endif()
  endif()
  if (NOT MIKAN_AVAHI_FOUND)
    MESSAGE(STATUS "Avahi client library not found - the editor will not advertise itself on the network")
  endif()
endif()

# PipeWire, the shared texture transport where Spout is not, with GBM to allocate the buffers
# an OpenGL writer sends and libdrm for the format names. Without them the shared texture
# library is built with no transport.
set(MIKAN_PIPEWIRE_FOUND OFF)
if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
  find_package(PkgConfig QUIET)
  if (PKG_CONFIG_FOUND)
    pkg_check_modules(PIPEWIRE IMPORTED_TARGET libpipewire-0.3)
    pkg_check_modules(GBM IMPORTED_TARGET gbm)
    pkg_check_modules(LIBDRM IMPORTED_TARGET libdrm)
    if (PIPEWIRE_FOUND AND GBM_FOUND AND LIBDRM_FOUND)
      set(MIKAN_PIPEWIRE_FOUND ON)
    endif()
  endif()
  if (NOT MIKAN_PIPEWIRE_FOUND)
    MESSAGE(STATUS "PipeWire, GBM, or libdrm not found - clients will have no shared texture transport")
  endif()
endif()

# Syphon, the shared texture transport on macOS, built by the InitialSetup script as a static
# library whose Objective-C classes are renamed
set(MIKAN_SYPHON_FOUND OFF)
if (APPLE)
  set (SYPHON_DIR ${ROOT_DIR}/deps/syphon)
  if (NOT EXISTS "${SYPHON_DIR}/lib/libSyphon.a")
    message(FATAL_ERROR "Syphon was not found in ${SYPHON_DIR}. Run the InitialSetup script.")
  endif()
  set (SYPHON_INCLUDE_DIRS ${SYPHON_DIR}/include)
  set (SYPHON_LIBRARIES ${SYPHON_DIR}/lib/libSyphon.a)
  set(MIKAN_SYPHON_FOUND ON)
endif()

# Nlohmann JSON
set (NLOHMANN_JSON_INCLUDE_DIR ${ROOT_DIR}/thirdparty/nlohmann_json/include)

# readerwriterqueue
set (LOCKFREEQUEUE_INCLUDE_DIR ${ROOT_DIR}/thirdparty/readerwriterqueue)

# stb
set (STB_INCLUDE_DIRS ${ROOT_DIR}/thirdparty/stb)

# Vulkan-Headers and volk. volk loads vulkan-1.dll at runtime, so a consumer compiles volk.c into
# itself with VK_NO_PROTOTYPES and gains no link-time Vulkan dependency.
set (VULKAN_HEADERS_INCLUDE_DIR ${ROOT_DIR}/thirdparty/Vulkan-Headers/include)
set (VOLK_DIR ${ROOT_DIR}/thirdparty/volk)
set (VOLK_SOURCE "${VOLK_DIR}/volk.c")

# tinyfiledialogs
set(TINYFILEDIALOGS_DIR ${ROOT_DIR}/thirdparty/tinyfiledialogs)
set(TINYFILEDIALOGS_SOURCE "${TINYFILEDIALOGS_DIR}/tinyfiledialogs.c")

# fast_obj loader
set (FAST_OBJ_LOADER_INCLUDE_DIRS ${ROOT_DIR}/thirdparty/fast_obj)

# cgltf (header-only glTF 2.0 reader and writer)
set (CGLTF_INCLUDE_DIR ${ROOT_DIR}/thirdparty/cgltf)

# Tracy (instrumented profiler), built as one shared client library when asked for, so the
# editor, the Mikan libraries, and the plugins all record into the same client. The project
# generation scripts ask for it, so a local build carries it. Off by default here: a configure
# that does not pass the option includes no Tracy header and links no Tracy code, which is
# what a release build wants. Nothing is recorded until a viewer connects, and the client
# listens on localhost alone, on a port of its own: Tracy's default belongs to whichever
# program took it first, and another on the machine may carry a client of another version.
set (MIKAN_TRACY_PORT 8287)
option(MIKAN_TRACY "Build with the Tracy profiler client" OFF)
# Every target that opens profiler zones links this. It is empty without MIKAN_TRACY.
add_library(MikanProfiler INTERFACE)
if (MIKAN_TRACY)
  set (TRACY_SOURCE_DIR ${ROOT_DIR}/thirdparty/tracy)
  if (NOT EXISTS ${TRACY_SOURCE_DIR}/public/TracyClient.cpp)
    message(FATAL_ERROR
      "MIKAN_TRACY is on and thirdparty/tracy is empty. Run: git submodule update --init thirdparty/tracy")
  endif()
  set (TRACY_STATIC OFF CACHE BOOL "" FORCE)
  set (TRACY_ENABLE ON CACHE BOOL "" FORCE)
  set (TRACY_ON_DEMAND ON CACHE BOOL "" FORCE)
  set (TRACY_ONLY_LOCALHOST ON CACHE BOOL "" FORCE)
  set (TRACY_NO_BROADCAST ON CACHE BOOL "" FORCE)
  # The client starts only when the program asks it to. The editor executable is also every
  # Chromium helper process, and a client that started itself on load would run its threads
  # in each of them, where Chromium's Linux zygote cannot fork helpers from a process that
  # has more than one thread.
  set (TRACY_MANUAL_LIFETIME ON CACHE BOOL "" FORCE)
  # The client's own crash handler replaces the crash reporter's when a viewer connects and
  # never calls it, so a crash under a viewer would leave no report.
  set (TRACY_NO_CRASH_HANDLER ON CACHE BOOL "" FORCE)
  # EXCLUDE_FROM_ALL keeps Tracy's own install rules, which lay out headers and package
  # files, out of the app tree. The editor installs the client library itself.
  add_subdirectory(${TRACY_SOURCE_DIR} ${CMAKE_BINARY_DIR}/tracy EXCLUDE_FROM_ALL)
  # Manual lifetime needs delayed init, which Tracy's build offers no option for
  target_compile_definitions(TracyClient PUBLIC TRACY_DATA_PORT=${MIKAN_TRACY_PORT} TRACY_DELAYED_INIT)
  set_target_properties(TracyClient PROPERTIES FOLDER ThirdParty UNITY_BUILD OFF)
  # DbgHelp is not thread safe, and the client's symbol thread loads symbols through it
  # while the crash reporter may be writing a minidump through it. The client takes the
  # lock they share through Tracy's TRACY_DBGHELP_LOCK hook, so it defines that lock.
  if (WIN32)
    target_sources(TracyClient PRIVATE ${ROOT_DIR}/src/Libraries/TracyDbgHelpLock/TracyDbgHelpLock.cpp)
    target_compile_definitions(TracyClient PRIVATE TRACY_DBGHELP_LOCK=MikanDbgHelp)
  endif()
  target_link_libraries(MikanProfiler INTERFACE Tracy::TracyClient)
  target_compile_definitions(MikanProfiler INTERFACE MIKAN_TRACY)
  message(STATUS "Tracy profiler client: built in, port ${MIKAN_TRACY_PORT}")
endif()

# Breakpad (built from source by InitialSetup.sh and InitialSetup_macOS.sh). The crash handler
# writes its minidumps through the client library, and the install step makes symbol files
# with dump_syms.
if (CMAKE_SYSTEM_NAME STREQUAL "Linux" OR APPLE)
  set (BREAKPAD_DIR ${ROOT_DIR}/deps/breakpad)
  if (NOT EXISTS "${BREAKPAD_DIR}/lib/libbreakpad_client.a")
    message(FATAL_ERROR "Breakpad was not found in ${BREAKPAD_DIR}. Run the InitialSetup script.")
  endif()
  set (BREAKPAD_INCLUDE_DIRS ${BREAKPAD_DIR}/include/breakpad)
  set (BREAKPAD_CLIENT_LIBRARY ${BREAKPAD_DIR}/lib/libbreakpad_client.a)
  set (BREAKPAD_DUMP_SYMS ${BREAKPAD_DIR}/bin/dump_syms)
  set (BREAKPAD_MINIDUMP_STACKWALK ${BREAKPAD_DIR}/bin/minidump_stackwalk)
endif()

# Spout2
if (WIN32)
  set (SPOUT2_SDK_DIR ${ROOT_DIR}/deps/Spout2-2.007h/SPOUTSDK/SpoutLibrary/Binaries/x64)
  list (APPEND SPOUT2_INCLUDE_DIRS
    ${ROOT_DIR}/deps/Spout2-2.007h/SPOUTSDK
    ${ROOT_DIR}/deps/Spout2-2.007h/SPOUTSDK/SpoutLibrary/Binaries/x64)
  set (SPOUT2_LIBRARIES ${SPOUT2_SDK_DIR}/SpoutLibrary.lib)
  set (SPOUT2_SHARED_LIBRARIES ${SPOUT2_SDK_DIR}/SpoutLibrary.dll)
endif()

# Remote clients: the MikanRemoteClient plugin, which reaches clients on other machines through
# the MikanTap libraries over libdatachannel. What it needs under deps/ differs by platform:
# on Windows the libdatachannel package InitialSetup_x64.bat unpacks, on macOS the static
# OpenSSL InitialSetup_macOS.sh builds, which libdatachannel is then built from source against,
# and on Linux the FFmpeg InitialSetup.sh builds, which decodes the pictures. libdatachannel is
# built from source there too, against the distro's OpenSSL.
# AUTO builds the plugin when that is there, ON makes its absence or another platform a
# configure error, and OFF skips it. MIKAN_REMOTE_CLIENT_ENABLED is the resolved answer
# everything downstream reads: MIKAN_WITH_REMOTE_CLIENT itself holds the string AUTO, which
# if() reads as true.
set(MIKAN_WITH_REMOTE_CLIENT AUTO CACHE STRING "Build the remote client plugin: AUTO, ON or OFF")
set_property(CACHE MIKAN_WITH_REMOTE_CLIENT PROPERTY STRINGS AUTO ON OFF)

set(LIBDATACHANNEL_DIR ${ROOT_DIR}/deps/libdatachannel/libdatachannel-v0.25.0-windows-x64)
set(LIBDATACHANNEL_CONFIG_DIR ${LIBDATACHANNEL_DIR}/lib/cmake/LibDataChannel)
set(REMOTE_CLIENT_OPENSSL_DIR ${ROOT_DIR}/deps/openssl)
set(REMOTE_CLIENT_FFMPEG_PKGCONFIG_DIR ${ROOT_DIR}/deps/ffmpeg/lib/pkgconfig)

# Why the plugin cannot be built here, or empty when it can
set(REMOTE_CLIENT_MISSING "")
if(WIN32)
  if(NOT EXISTS "${LIBDATACHANNEL_CONFIG_DIR}/LibDataChannelConfig.cmake")
    set(REMOTE_CLIENT_MISSING "libdatachannel was not found in ${LIBDATACHANNEL_DIR} (fetch it with InitialSetup_x64.bat)")
  endif()
elseif(APPLE)
  if(NOT EXISTS "${REMOTE_CLIENT_OPENSSL_DIR}/lib/libssl.a")
    set(REMOTE_CLIENT_MISSING "OpenSSL was not found in ${REMOTE_CLIENT_OPENSSL_DIR} (build it with InitialSetup_macOS.sh)")
  endif()
else()
  if(NOT EXISTS "${REMOTE_CLIENT_FFMPEG_PKGCONFIG_DIR}/libavcodec.pc")
    set(REMOTE_CLIENT_MISSING "FFmpeg was not found in ${ROOT_DIR}/deps/ffmpeg (build it with InitialSetup.sh)")
  endif()
endif()

set(MIKAN_REMOTE_CLIENT_ENABLED OFF)
if(MIKAN_WITH_REMOTE_CLIENT STREQUAL "AUTO")
  if(REMOTE_CLIENT_MISSING)
    MESSAGE(STATUS "Not building MikanRemoteClient - ${REMOTE_CLIENT_MISSING}")
  else()
    set(MIKAN_REMOTE_CLIENT_ENABLED ON)
  endif()
elseif(MIKAN_WITH_REMOTE_CLIENT)
  if(REMOTE_CLIENT_MISSING)
    MESSAGE(FATAL_ERROR "MIKAN_WITH_REMOTE_CLIENT=ON, but ${REMOTE_CLIENT_MISSING}")
  endif()
  set(MIKAN_REMOTE_CLIENT_ENABLED ON)
else()
  MESSAGE(STATUS "Not building MikanRemoteClient - disabled (MIKAN_WITH_REMOTE_CLIENT=OFF)")
endif()

if(MIKAN_REMOTE_CLIENT_ENABLED)
  if(WIN32)
    # The package ships a Release build only, which every configuration uses. MikanTap takes
    # it in place of looking for its own.
    find_package(LibDataChannel REQUIRED CONFIG PATHS ${LIBDATACHANNEL_CONFIG_DIR} NO_DEFAULT_PATH)
    set (LIBDATACHANNEL_SHARED_LIBRARIES ${LIBDATACHANNEL_DIR}/bin/datachannel.dll)
    set(MIKANTAP_LIBDATACHANNEL_DIR ${LIBDATACHANNEL_CONFIG_DIR})
  elseif(APPLE)
    # MikanTap fetches libdatachannel's source and builds it as a static library against this
    # OpenSSL, so the plugin has no library to carry
    set(MIKANTAP_OPENSSL_DIR ${REMOTE_CLIENT_OPENSSL_DIR} CACHE PATH "" FORCE)
  else()
    # MikanTap finds libavcodec through pkg-config. The editor's own FFmpeg is searched first,
    # so the plugin never links a distro's beside the one OpenCV loads.
    set (REMOTE_CLIENT_SAVED_PKG_CONFIG_PATH "$ENV{PKG_CONFIG_PATH}")
    set (ENV{PKG_CONFIG_PATH} "${REMOTE_CLIENT_FFMPEG_PKGCONFIG_DIR}:$ENV{PKG_CONFIG_PATH}")
  endif()

  # MikanTap provides the link and picture layers. Only its libraries are wanted. The editor
  # only decodes, so the encoder header folder points where no header is and the NVIDIA
  # encoder builds to a stub. The pin is a full commit, so a build is reproducible. Setting
  # FETCHCONTENT_SOURCE_DIR_MIKANTAP builds against a local checkout in its place, and the
  # status line below shows which was used.
  set(MIKANTAP_BUILD_TOOLS OFF)
  set(MIKANTAP_BUILD_TESTS OFF)
  set(MIKANTAP_NVENC_INCLUDE_DIR ${CMAKE_BINARY_DIR}/mikantap-no-nvenc)
  FetchContent_Declare(
      MikanTap
      GIT_REPOSITORY "https://github.com/MikanXR/MikanTap"
      GIT_TAG        "dc243f556362d7ea83569236dc3339dd718f3431"
  )
  # The unity build is the editor's choice. Neither MikanTap's sources nor those of the
  # libdatachannel it builds off Windows are written for it.
  set (REMOTE_CLIENT_SAVED_UNITY_BUILD "${CMAKE_UNITY_BUILD}")
  set (CMAKE_UNITY_BUILD OFF)
  # MikanTap's static libraries go into the plugin, a shared library, which on Linux takes
  # only position independent code
  set (REMOTE_CLIENT_SAVED_PIC "${CMAKE_POSITION_INDEPENDENT_CODE}")
  set (CMAKE_POSITION_INDEPENDENT_CODE ON)
  # A library declared with no type stays static. libdatachannel declares BUILD_SHARED_LIBS
  # on, and in a new build tree that makes every such library configured after it shared.
  set (BUILD_SHARED_LIBS OFF CACHE BOOL "Build a library declared with no type as a shared library")
  FetchContent_MakeAvailable(MikanTap)
  set (CMAKE_UNITY_BUILD "${REMOTE_CLIENT_SAVED_UNITY_BUILD}")
  set (CMAKE_POSITION_INDEPENDENT_CODE "${REMOTE_CLIENT_SAVED_PIC}")
  if(DEFINED REMOTE_CLIENT_SAVED_PKG_CONFIG_PATH)
    set (ENV{PKG_CONFIG_PATH} "${REMOTE_CLIENT_SAVED_PKG_CONFIG_PATH}")
  endif()
  set_target_properties(mikantap_transport mikantap_codec PROPERTIES FOLDER ThirdParty/MikanTap)
  MESSAGE(STATUS "Building MikanRemoteClient against MikanTap sources: ${mikantap_SOURCE_DIR}")
endif()

# ONNX Runtime, from NuGet packages: the DirectML package on Windows, fetched by
# InitialSetup_x64.bat, and the GPU package on Linux, fetched by InitialSetup.sh. On macOS it
# is the release archive InitialSetup_macOS.sh unpacks.
# MikanOnnx runs the depth, matte, and lighting models through it in-process.
if (WIN32)
  set (ONNXRUNTIME_DIR ${ROOT_DIR}/deps/onnxruntime)
  set (ONNXRUNTIME_INCLUDE_DIRS ${ONNXRUNTIME_DIR}/build/native/include)
  set (ONNXRUNTIME_LIBRARIES ${ONNXRUNTIME_DIR}/runtimes/win-x64/native/onnxruntime.lib)
  list (APPEND ONNXRUNTIME_SHARED_LIBRARIES
    ${ONNXRUNTIME_DIR}/runtimes/win-x64/native/onnxruntime.dll
    ${ROOT_DIR}/deps/directml/bin/x64-win/DirectML.dll
  )
elseif (CMAKE_SYSTEM_NAME STREQUAL "Linux")
  # The provider libraries are loaded by name at run time and are not linked
  set (ONNXRUNTIME_DIR ${ROOT_DIR}/deps/onnxruntime)
  set (ONNXRUNTIME_INCLUDE_DIRS ${ONNXRUNTIME_DIR}/build/native/include)
  set (ONNXRUNTIME_LIBRARIES ${ONNXRUNTIME_DIR}/runtimes/linux-x64/native/libonnxruntime.so)
  set (ONNXRUNTIME_SHARED_LIBRARIES ${ONNXRUNTIME_LIBRARIES})
elseif (APPLE)
  set (ONNXRUNTIME_DIR ${ROOT_DIR}/deps/onnxruntime)
  set (ONNXRUNTIME_INCLUDE_DIRS ${ONNXRUNTIME_DIR}/include)
  set (ONNXRUNTIME_LIBRARIES ${ONNXRUNTIME_DIR}/lib/libonnxruntime.dylib)
  set (ONNXRUNTIME_SHARED_LIBRARIES ${ONNXRUNTIME_LIBRARIES})
endif()

# CEF (Chromium Embedded Framework)
# Note: CEF_ROOT can be overridden via command line -DCEF_ROOT=...
if (WIN32 AND NOT DEFINED CEF_ROOT)
  set (CEF_ROOT ${ROOT_DIR}/deps/cef/cef_binary_145.0.27+g4ddda2e+chromium-145.0.7632.117_windows64)
elseif (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT DEFINED CEF_ROOT)
  set (CEF_ROOT ${ROOT_DIR}/deps/cef/cef_binary_145.0.27+g4ddda2e+chromium-145.0.7632.117_linux64)
elseif (APPLE AND NOT DEFINED CEF_ROOT)
  set (CEF_ROOT ${ROOT_DIR}/deps/cef/cef_binary_145.0.27+g4ddda2e+chromium-145.0.7632.117_macosarm64)
endif()