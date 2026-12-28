# SPDX-AI-Disclosure: ai-assisted
# SPDX-AI-Provider: Anthropic

## Mikan Utility DLL
## =================

MESSAGE(STATUS "Generating Mikan Utility DLL Project")

file(GLOB MIKAN_UTILITY_HEADER
	"${CMAKE_CURRENT_LIST_DIR}/Public/*.h"
)

file(GLOB MIKAN_UTILITY_PRIVATE_SRC
	"${CMAKE_CURRENT_LIST_DIR}/Private/*.h"
	"${CMAKE_CURRENT_LIST_DIR}/Private/*.cpp"
)

file(GLOB MIKAN_UTILITY_SRC
	${MIKAN_UTILITY_HEADER}
	${MIKAN_UTILITY_PRIVATE_SRC}
)

# The utility sources shared with MikanTrack
list(APPEND MIKAN_UTILITY_SRC ${MIKAN_COMMON_UTILITY_SOURCES})

source_group("Public" FILES ${MIKAN_UTILITY_HEADER})
source_group("Private" FILES ${MIKAN_UTILITY_PRIVATE_SRC})
source_group("MikanCommon" FILES ${MIKAN_COMMON_UTILITY_SOURCES})

list(APPEND MIKAN_UTILITY_INCL_DIRS
	${CMAKE_CURRENT_LIST_DIR}/Public
	${CMAKE_CURRENT_LIST_DIR}/Private
	${NLOHMANN_JSON_INCLUDE_DIR}
)

add_library(MikanUtility SHARED ${MIKAN_UTILITY_SRC})
target_include_directories(MikanUtility PRIVATE ${MIKAN_UTILITY_INCL_DIRS})
# Public, so every target that links MikanUtility finds the shared headers
target_include_directories(MikanUtility PUBLIC ${MIKAN_COMMON_UTILITY_INCLUDE_DIR})
# The two folder names PathUtils leaves to the application
target_compile_definitions(MikanUtility PRIVATE
	MIKAN_PROJECTS_FOLDER_NAME="MikanXR"
	MIKAN_FONT_FOLDER_NAME="font")
IF(${CMAKE_SYSTEM_NAME} MATCHES "Windows")
  # winhttp backs HttpDownloader.
  target_link_libraries(MikanUtility PRIVATE winhttp)
ELSEIF(APPLE)
  # The system's libcurl backs HttpDownloader, and FSEvents backs DirectoryWatcher
  find_package(CURL REQUIRED)
  target_link_libraries(MikanUtility PRIVATE CURL::libcurl "-framework CoreServices")
ELSE()
  # libcurl backs HttpDownloader. The shared HashUtils names OpenSSL's libcrypto
  # in MIKAN_COMMON_UTILITY_LIBS, which needs the package found first.
  find_package(CURL REQUIRED)
  find_package(OpenSSL REQUIRED)
  target_link_libraries(MikanUtility PRIVATE CURL::libcurl)
ENDIF()
# What the shared utility sources link: bcrypt on Windows, libcrypto on Linux, nothing on macOS
target_link_libraries(MikanUtility PRIVATE ${MIKAN_COMMON_UTILITY_LIBS})
target_compile_definitions(MikanUtility PRIVATE MIKAN_UTILITY_EXPORTS)
set_target_properties(MikanUtility PROPERTIES FOLDER MikanLibraries)

# Install - copy runtime dependencies to dist folder (for release)
IF(${CMAKE_SYSTEM_NAME} MATCHES "Windows")
  install(TARGETS MikanUtility
      RUNTIME DESTINATION ${MIKAN_ARCH_INSTALL_PATH})
ELSE() #Linux/Darwin
  install(TARGETS MikanUtility
      LIBRARY DESTINATION ${MIKAN_ARCH_INSTALL_PATH})
ENDIF()