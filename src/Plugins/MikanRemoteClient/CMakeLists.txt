# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

## Mikan Remote Client Plugin DLL
## ==============================

MESSAGE(STATUS "Generating Mikan Remote Client DLL Project")

file(GLOB MIKAN_REMOTE_CLIENT_HEADER
	"${CMAKE_CURRENT_LIST_DIR}/Public/*.h"
)

file(GLOB MIKAN_REMOTE_CLIENT_PRIVATE_SRC
	"${CMAKE_CURRENT_LIST_DIR}/Private/*.h"
	"${CMAKE_CURRENT_LIST_DIR}/Private/*.cpp"
)

file(GLOB MIKAN_REMOTE_CLIENT_SRC
	${MIKAN_REMOTE_CLIENT_HEADER}
	${MIKAN_REMOTE_CLIENT_PRIVATE_SRC}
)

source_group("Public" FILES ${MIKAN_REMOTE_CLIENT_HEADER})
source_group("Private" FILES ${MIKAN_REMOTE_CLIENT_PRIVATE_SRC})

list(APPEND MIKAN_REMOTE_CLIENT_INCL_DIRS
	${CMAKE_CURRENT_LIST_DIR}/Public
	${CMAKE_CURRENT_LIST_DIR}/Private
	${MIKAN_LIBRARIES_DIR}/MikanCoreApp/Public
	${MIKAN_LIBRARIES_DIR}/MikanUtility/Public
)

# mikantap_codec brings mikantap_transport and libdatachannel with it
list(APPEND MIKAN_REMOTE_CLIENT_REQ_LIBS
	mikantap_codec
	MikanCoreApp
	MikanUtility)

add_library(MikanRemoteClient SHARED ${MIKAN_REMOTE_CLIENT_SRC})
target_include_directories(MikanRemoteClient PRIVATE ${MIKAN_REMOTE_CLIENT_INCL_DIRS})
target_link_libraries(MikanRemoteClient PRIVATE ${MIKAN_REMOTE_CLIENT_REQ_LIBS})
set_target_properties(MikanRemoteClient PROPERTIES FOLDER Plugins)
set_target_properties(MikanRemoteClient PROPERTIES CXX_VISIBILITY_PRESET hidden)
target_compile_definitions(MikanRemoteClient PRIVATE MIKAN_REMOTE_CLIENT_EXPORTS)

# Install - copy runtime dependencies to dist folder (for release)
IF(${CMAKE_SYSTEM_NAME} MATCHES "Windows")
	install(TARGETS MikanRemoteClient
		RUNTIME DESTINATION ${MIKAN_ARCH_INSTALL_PATH})
ELSE() #Linux/Darwin
	install(TARGETS MikanRemoteClient
		LIBRARY DESTINATION ${MIKAN_ARCH_INSTALL_PATH})
ENDIF()
