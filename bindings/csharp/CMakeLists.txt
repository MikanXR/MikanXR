# SPDX-AI-Disclosure: ai-assisted
# SPDX-AI-Provider: Anthropic

# Run the code generator. It sits beside the libraries it loads in the build tree, so it
# needs no wrapper to find them.
add_custom_target(MikanCSharpCodeGen
	WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}"
	COMMAND MikanClientCodeGen "${CMAKE_CURRENT_LIST_DIR}/CSharpCodeGenConfig.json"
	COMMENT "Generating C# bindings...")
set_target_properties(MikanCSharpCodeGen PROPERTIES FOLDER Programs)
add_dependencies(MikanCSharpCodeGen MikanClientCodeGen)

if(NOT DOTNET_EXECUTABLE)
	message(STATUS "Skipping the C# bindings build (no dotnet SDK found)")
	return()
endif()

# TODO: Remove need to check in generated files
# See https://crascit.com/2017/04/18/generated-sources-in-cmake-builds/
file(GLOB MIKANCLIENT_CSHARP_SRC
	"${CMAKE_CURRENT_LIST_DIR}/*.cs"
	"${CMAKE_CURRENT_LIST_DIR}/Generated/*.cs"
	"${CMAKE_CURRENT_LIST_DIR}/Native/*.cs"
	"${CMAKE_CURRENT_LIST_DIR}/Serialization/*.cs"
)

mikan_add_dotnet_project(MikanClientCSharp
	"${CMAKE_CURRENT_LIST_DIR}/MikanClientCSharp.csproj"
	SOURCES ${MIKANCLIENT_CSHARP_SRC})
set_target_properties(MikanClientCSharp PROPERTIES FOLDER ClientAPI)

# Refresh the generated files before the project that compiles them
add_dependencies(MikanClientCSharp MikanCSharpCodeGen)

# Install beside MikanClientTestCSharp, which loads the assembly from its own folder.
# Clients take it from the client SDK (cmake/ClientSdk.cmake).
if(WIN32)
	mikan_dotnet_output_dir(MIKANCLIENT_CSHARP_OUTPUT_DIR MikanClientCSharp)
	install(FILES
		"${MIKANCLIENT_CSHARP_OUTPUT_DIR}/MikanClientCSharp.dll"
		"${MIKANCLIENT_CSHARP_OUTPUT_DIR}/Newtonsoft.Json.dll"
		DESTINATION ${MIKAN_ARCH_INSTALL_PATH})
endif()

# Step into the subdirectories
MESSAGE(STATUS "Stepping into Tests")
add_subdirectory(Tests)
