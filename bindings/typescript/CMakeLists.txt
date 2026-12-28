# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

PROJECT(MikanClientTypeScript VERSION 1.0.0.0 LANGUAGES NONE)

# Collect all TypeScript source files for display in Visual Studio
file(GLOB MIKANCLIENT_TYPESCRIPT_ROOT_SRC
	"${CMAKE_CURRENT_LIST_DIR}/*.ts"
)

file(GLOB MIKANCLIENT_TYPESCRIPT_SERIALIZATION_SRC
	"${CMAKE_CURRENT_LIST_DIR}/Serialization/*.ts"
)

file(GLOB MIKANCLIENT_TYPESCRIPT_GENERATED_SRC
	"${CMAKE_CURRENT_LIST_DIR}/types/*.ts"
)

file(GLOB MIKANCLIENT_TYPESCRIPT_TESTS_SRC
	"${CMAKE_CURRENT_LIST_DIR}/tests/*.ts"
)

# Combine all source files
set(MIKANCLIENT_TYPESCRIPT_ALL_SRC
	${MIKANCLIENT_TYPESCRIPT_ROOT_SRC}
	${MIKANCLIENT_TYPESCRIPT_SERIALIZATION_SRC}
	${MIKANCLIENT_TYPESCRIPT_GENERATED_SRC}
	${MIKANCLIENT_TYPESCRIPT_TESTS_SRC}
)

# Set up source groups for Visual Studio
source_group("Client" FILES ${MIKANCLIENT_TYPESCRIPT_ROOT_SRC})
source_group("Serialization" FILES ${MIKANCLIENT_TYPESCRIPT_SERIALIZATION_SRC})
source_group("Generated" FILES ${MIKANCLIENT_TYPESCRIPT_GENERATED_SRC})
source_group("Tests" FILES ${MIKANCLIENT_TYPESCRIPT_TESTS_SRC})

# Run the code generator. It sits beside the libraries it loads in the build tree, so it
# needs no wrapper to find them. Defined ahead of the npm check, since regenerating the
# types needs no Node.js.
add_custom_target(MikanTypeScriptCodeGen
    WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}"
    COMMAND MikanClientCodeGen "${CMAKE_CURRENT_LIST_DIR}/TypescriptCodeGenConfig.json"
    COMMENT "Generating TypeScript bindings..."
)
set_target_properties(MikanTypeScriptCodeGen PROPERTIES FOLDER Programs)
add_dependencies(MikanTypeScriptCodeGen MikanClientCodeGen)

# Find Node.js and npm
find_program(NPM_EXECUTABLE npm)
if(NOT NPM_EXECUTABLE)
    message(WARNING "npm was not found. TypeScript bindings will not be built automatically.")
    message(WARNING "Please install Node.js to enable TypeScript compilation.")
    return()
endif()

# Create a custom target for npm install
add_custom_target(MikanTypeScriptNpmInstall
    WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}"
    COMMAND ${NPM_EXECUTABLE} install
    COMMENT "Installing TypeScript dependencies..."
)
add_dependencies(MikanTypeScriptNpmInstall MikanTypeScriptCodeGen)

# Create a custom target for TypeScript compilation
add_custom_target(${PROJECT_NAME} ALL
    WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}"
    COMMAND ${NPM_EXECUTABLE} run build
    COMMENT "Compiling TypeScript bindings to JavaScript..."
    SOURCES ${MIKANCLIENT_TYPESCRIPT_ALL_SRC}
)
add_dependencies(${PROJECT_NAME} MikanTypeScriptNpmInstall)

# Put in a "ClientAPI" folder in the project viewer
set_target_properties(${PROJECT_NAME} PROPERTIES FOLDER ClientAPI)
set_target_properties(MikanTypeScriptNpmInstall PROPERTIES FOLDER ClientAPI)

# Step into the subdirectories (if Tests/CMakeLists.txt exists)
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/Tests/CMakeLists.txt")
    MESSAGE(STATUS "Stepping into Tests")
    add_subdirectory(Tests)
endif()