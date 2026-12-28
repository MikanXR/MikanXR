# SPDX-AI-Disclosure: ai-assisted
# SPDX-AI-Provider: Anthropic

## Mikan Core App DLL
## ==================

MESSAGE(STATUS "Generating Mikan Core App DLL Project")

file(GLOB MIKAN_CORE_APP_HEADER
	"${CMAKE_CURRENT_LIST_DIR}/Public/*.h"
)

file(GLOB MIKAN_CORE_APP_PRIVATE_SRC
	"${CMAKE_CURRENT_LIST_DIR}/Private/*.h"
	"${CMAKE_CURRENT_LIST_DIR}/Private/*.cpp"
)

file(GLOB MIKAN_CORE_APP_SRC
	${MIKAN_CORE_APP_HEADER}
	${MIKAN_CORE_APP_PRIVATE_SRC}
)

# The core app sources and video device interfaces shared with MikanTrack
list(APPEND MIKAN_CORE_APP_SRC ${MIKAN_COMMON_COREAPP_SOURCES} ${MIKAN_COMMON_VIDEO_HEADERS})

source_group("Public" FILES ${MIKAN_CORE_APP_HEADER})
source_group("Private" FILES ${MIKAN_CORE_APP_PRIVATE_SRC})
source_group("MikanCommon" FILES ${MIKAN_COMMON_COREAPP_SOURCES} ${MIKAN_COMMON_VIDEO_HEADERS})

list(APPEND MIKAN_CORE_APP_INCL_DIRS
	${CMAKE_CURRENT_LIST_DIR}/Public
	${CMAKE_CURRENT_LIST_DIR}/Private
	${MIKAN_LIBRARIES_DIR}/MikanUtility/Public
)

list(APPEND MIKAN_CORE_APP_REQ_LIBS
	MikanUtility
	dylib
)

# The crash handler writes minidumps through dbghelp on Windows and Breakpad on Linux and
# macOS. On Linux the Breakpad client library is built against the distro's C++ runtime, so a
# libc++ build has no crash handler. That build is the client SDK for a host application,
# which brings its own.
set(MIKAN_CORE_APP_DEFINITIONS MIKAN_COREAPP_EXPORTS)
IF(${CMAKE_SYSTEM_NAME} MATCHES "Windows")
	list(APPEND MIKAN_CORE_APP_REQ_LIBS dbghelp)
ELSEIF(${CMAKE_SYSTEM_NAME} MATCHES "Linux" AND NOT MIKAN_CXX_RUNTIME_LIBCXX)
	list(APPEND MIKAN_CORE_APP_INCL_DIRS ${BREAKPAD_INCLUDE_DIRS})
	list(APPEND MIKAN_CORE_APP_REQ_LIBS ${BREAKPAD_CLIENT_LIBRARY})
	list(APPEND MIKAN_CORE_APP_DEFINITIONS MIKAN_CRASH_HANDLER_BREAKPAD)
ELSEIF(APPLE)
	# Breakpad's macOS client reads the process through these frameworks
	list(APPEND MIKAN_CORE_APP_INCL_DIRS ${BREAKPAD_INCLUDE_DIRS})
	list(APPEND MIKAN_CORE_APP_REQ_LIBS ${BREAKPAD_CLIENT_LIBRARY}
		"-framework CoreFoundation" "-framework Foundation" "-framework CoreServices")
	list(APPEND MIKAN_CORE_APP_DEFINITIONS MIKAN_CRASH_HANDLER_BREAKPAD)
ENDIF()

add_library(MikanCoreApp SHARED ${MIKAN_CORE_APP_SRC})
target_include_directories(MikanCoreApp PRIVATE ${MIKAN_CORE_APP_INCL_DIRS})
# Public, so every target that links MikanCoreApp finds the shared headers
target_include_directories(MikanCoreApp PUBLIC
	${MIKAN_COMMON_COREAPP_INCLUDE_DIR}
	${MIKAN_COMMON_VIDEO_INCLUDE_DIR})
target_compile_definitions(MikanCoreApp PRIVATE ${MIKAN_CORE_APP_DEFINITIONS})
target_link_libraries(MikanCoreApp PRIVATE ${MIKAN_CORE_APP_REQ_LIBS})
# Public, so every target that links MikanCoreApp can open the zones MikanProfiler.h defines
target_link_libraries(MikanCoreApp PUBLIC MikanProfiler)
set_target_properties(MikanCoreApp PROPERTIES FOLDER MikanLibraries)

# Add dependencies
add_dependencies(MikanCoreApp MikanUtility)

# Install - copy runtime dependencies to dist folder (for release)
IF(${CMAKE_SYSTEM_NAME} MATCHES "Windows")
  install(TARGETS MikanCoreApp
      RUNTIME DESTINATION ${MIKAN_ARCH_INSTALL_PATH})
ELSE() #Linux/Darwin
  install(TARGETS MikanCoreApp
      LIBRARY DESTINATION ${MIKAN_ARCH_INSTALL_PATH})
ENDIF()