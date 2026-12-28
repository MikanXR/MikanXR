# SPDX-AI-Disclosure: ai-assisted
# SPDX-AI-Provider: Anthropic

cmake_minimum_required(VERSION 3.15)

set(ROOT_DIR ${CMAKE_CURRENT_LIST_DIR})

# Version.cmake parses src/Editor/AppCore/Version.h and needs nothing but ROOT_DIR, so it
# runs first and MIKAN_VERSION_STRING is available to everything that names a release.
include(cmake/Version.cmake)

set(MIKAN_PROJECT_NAME "Mikan_${MIKAN_VERSION_STRING}")
set(MIKAN_ROOT_INSTALL_PATH "${ROOT_DIR}/dist")
file(MAKE_DIRECTORY "${MIKAN_ROOT_INSTALL_PATH}")
file(WRITE "${MIKAN_ROOT_INSTALL_PATH}/version.txt" "${MIKAN_PROJECT_NAME}")

# Any third party dependencies will install here
set(CMAKE_INSTALL_PREFIX ${MIKAN_ROOT_INSTALL_PATH}/deps)

project(Mikan LANGUAGES C CXX VERSION 1.0.0)
# The editor's application object on macOS is Objective-C++
if(APPLE)
  enable_language(OBJCXX)
endif()

LIST(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/cmake")
include(cmake/Environment.cmake)
include(cmake/ThirdParty.cmake)

# Mikan will install here
# ARCH_LABEL set in Environment.cmake
set(MIKAN_ARCH_INSTALL_PATH "${MIKAN_ROOT_INSTALL_PATH}/${ARCH_LABEL}")

# Everything installs into one flat folder on Linux, so each binary finds its libraries beside
# itself and the folder can be moved or unpacked anywhere
if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
	set(CMAKE_INSTALL_RPATH "$ORIGIN")
elseif (APPLE)
	set(CMAKE_INSTALL_RPATH "@loader_path")
endif()

include(cmake/Branding.cmake)
include(cmake/ClangFormat.cmake)
include(cmake/Localization.cmake)
include(cmake/DotNet.cmake)

# A libc++ tree exists to build the client SDK for a libc++ host. The editor's prebuilt C++
# dependencies are the default runtime's, so nothing is part of the default build there, and
# INSTALL_CLIENT_SDK names what the tree builds.
if (MIKAN_CXX_RUNTIME_LIBCXX)
	message(STATUS "libc++ runtime: this tree builds the client SDK only (target INSTALL_CLIENT_SDK)")
	set(_mikan_subdirectory_scope EXCLUDE_FROM_ALL)
else()
	set(_mikan_subdirectory_scope "")
endif()

# Step into the subdirectories
add_subdirectory(src ${_mikan_subdirectory_scope})
add_subdirectory(bindings ${_mikan_subdirectory_scope})
add_subdirectory(thirdparty ${_mikan_subdirectory_scope})

# Both name the targets defined above, so they have to come after them
include(cmake/ClientSdk.cmake)
include(cmake/ApiDocs.cmake)
include(cmake/Symbols.cmake)
include(cmake/LinuxRuntimeBundle.cmake)
include(cmake/LinuxPackage.cmake)
include(cmake/MacBundle.cmake)
