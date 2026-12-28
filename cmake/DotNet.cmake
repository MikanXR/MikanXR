# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

# The C# projects are SDK-style project files built by the dotnet CLI, so they build under
# every generator and on every platform that has a .NET SDK. Each gets a custom target of
# the project's name that runs `dotnet build`.

find_program(DOTNET_EXECUTABLE dotnet)

# bin and obj for every C# project, in the layout the SDK's artifacts output gives:
# bin/<project>/<debug|release>/
set(MIKAN_DOTNET_ARTIFACTS_DIR "${CMAKE_BINARY_DIR}/dotnet")

# dotnet knows Debug and Release. Every other CMake configuration builds as Release.
set(MIKAN_DOTNET_CONFIG "$<IF:$<CONFIG:Debug>,Debug,Release>")
set(MIKAN_DOTNET_CONFIG_DIR "$<IF:$<CONFIG:Debug>,debug,release>")

# Two dotnet builds that share a referenced project write the same obj folder, so under
# Ninja they run one at a time
set_property(GLOBAL APPEND PROPERTY JOB_POOLS mikan_dotnet=1)

# mikan_dotnet_output_dir(<out_var> <project name>)
# The folder a project's assembly and its references are built into
function(mikan_dotnet_output_dir out_var project_name)
	set(${out_var} "${MIKAN_DOTNET_ARTIFACTS_DIR}/bin/${project_name}/${MIKAN_DOTNET_CONFIG_DIR}" PARENT_SCOPE)
endfunction()

# mikan_add_dotnet_project(<target> <project file> [NO_DEPENDENCIES] [SOURCES <files>])
# NO_DEPENDENCIES leaves the projects it references to their own targets, which the caller
# then names with add_dependencies.
function(mikan_add_dotnet_project target project_file)
	cmake_parse_arguments(ARG "NO_DEPENDENCIES" "" "SOURCES" ${ARGN})

	set(build_arguments
		build "${project_file}"
		--configuration ${MIKAN_DOTNET_CONFIG}
		--artifacts-path "${MIKAN_DOTNET_ARTIFACTS_DIR}"
		--nologo
		"-p:InformationalVersion=${MIKAN_VERSION_STRING}")
	if(ARG_NO_DEPENDENCIES)
		list(APPEND build_arguments --no-dependencies)
	endif()

	add_custom_target(${target} ALL
		COMMAND "${DOTNET_EXECUTABLE}" ${build_arguments}
		JOB_POOL mikan_dotnet
		COMMENT "Building ${target} with dotnet"
		VERBATIM
		SOURCES "${project_file}" ${ARG_SOURCES})
endfunction()
