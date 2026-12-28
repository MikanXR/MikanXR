# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

file(GLOB MIKAN_CSHARP_TEST_SRC
	"${CMAKE_CURRENT_LIST_DIR}/*.cs"
	"${CMAKE_CURRENT_LIST_DIR}/Shared/*.cs"
	"${CMAKE_CURRENT_LIST_DIR}/DirectX/*.cs"
	"${CMAKE_CURRENT_LIST_DIR}/OpenGL/*.cs"
)

mikan_add_dotnet_project(MikanClientTestCSharp
	"${CMAKE_CURRENT_LIST_DIR}/MikanClientTestCSharp.csproj"
	NO_DEPENDENCIES
	SOURCES ${MIKAN_CSHARP_TEST_SRC})
set_target_properties(MikanClientTestCSharp PROPERTIES FOLDER Test)
add_dependencies(MikanClientTestCSharp MikanClientCSharp MikanClientCore)

mikan_dotnet_output_dir(MIKAN_CSHARP_TEST_OUTPUT_DIR MikanClientTestCSharp)

# On Windows the native libraries the bindings load are copied beside the client, since a
# DLL is looked for in the folder of the program that loads it. On Linux the client runs
# from the build tree with LD_LIBRARY_PATH naming the folder the libraries are built into,
# and on macOS with DYLD_LIBRARY_PATH.
if(WIN32)
	# The Mikan libraries copied below import the profiler client when they carry it
	set(MIKAN_CSHARP_TEST_PROFILER_LIBRARY)
	if(MIKAN_TRACY)
		set(MIKAN_CSHARP_TEST_PROFILER_LIBRARY $<TARGET_FILE:TracyClient>)
	endif()

	add_custom_command(
		TARGET MikanClientTestCSharp POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E copy
			"${SPOUT2_SHARED_LIBRARIES}"
			${GLEW_SHARED_LIBRARIES}
			$<TARGET_FILE:MikanClientCore>
			$<TARGET_FILE:MikanClientAPI>
			$<TARGET_FILE:MikanCoreApp>
			$<TARGET_FILE:MikanRenderer>
			$<TARGET_FILE:MikanSerialization>
			$<TARGET_FILE:MikanSharedTexture>
			$<TARGET_FILE:MikanUtility>
			${MIKAN_CSHARP_TEST_PROFILER_LIBRARY}
			"${RFK_SHARED_LIBRARIES}"
			"${MIKAN_CSHARP_TEST_OUTPUT_DIR}")

	# The installed app folder already holds the native libraries and MikanClientCSharp.dll
	install(FILES "${MIKAN_CSHARP_TEST_OUTPUT_DIR}/MikanClientTestCSharp.exe"
		DESTINATION ${MIKAN_ARCH_INSTALL_PATH})
	install(DIRECTORY "${MIKAN_CSHARP_TEST_OUTPUT_DIR}/"
		DESTINATION ${MIKAN_ARCH_INSTALL_PATH}
		FILES_MATCHING
		PATTERN "SharpDX*.dll"
		PATTERN "Silk.NET*.dll"
		PATTERN "MikanClientTestCSharp.exe.config")
endif()
