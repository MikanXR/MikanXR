# SPDX-AI-Disclosure: ai-assisted
# SPDX-AI-Provider: Anthropic

file(GLOB MIKANCLIENT_CSHARP_TESTS_SRC
	"${CMAKE_CURRENT_LIST_DIR}/*.cs"
)

mikan_add_dotnet_project(unit_test_suite_csharp
	"${CMAKE_CURRENT_LIST_DIR}/unit_test_suite_csharp.csproj"
	NO_DEPENDENCIES
	SOURCES ${MIKANCLIENT_CSHARP_TESTS_SRC})
set_target_properties(unit_test_suite_csharp PROPERTIES FOLDER Test)
add_dependencies(unit_test_suite_csharp MikanClientCSharp)

# On Windows the native client library and the libraries it loads are copied beside the suite,
# whose managed avatar writer test compares its track with the native writer's. Elsewhere the
# library is not on the loader path, and that test skips.
if(WIN32)
	add_dependencies(unit_test_suite_csharp MikanClientCore)

	# The Mikan libraries copied below import the profiler client when they carry it
	set(MIKAN_CSHARP_TESTS_PROFILER_LIBRARY)
	if(MIKAN_TRACY)
		set(MIKAN_CSHARP_TESTS_PROFILER_LIBRARY $<TARGET_FILE:TracyClient>)
	endif()

	mikan_dotnet_output_dir(MIKAN_CSHARP_TESTS_OUTPUT_DIR unit_test_suite_csharp)
	add_custom_command(
		TARGET unit_test_suite_csharp POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E copy
			"${SPOUT2_SHARED_LIBRARIES}"
			${GLEW_SHARED_LIBRARIES}
			$<TARGET_FILE:MikanClientCore>
			$<TARGET_FILE:MikanCoreApp>
			$<TARGET_FILE:MikanRenderer>
			$<TARGET_FILE:MikanSerialization>
			$<TARGET_FILE:MikanSharedTexture>
			$<TARGET_FILE:MikanUtility>
			${MIKAN_CSHARP_TESTS_PROFILER_LIBRARY}
			"${RFK_SHARED_LIBRARIES}"
			"${MIKAN_CSHARP_TESTS_OUTPUT_DIR}")
endif()
