# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

# ApiDocs.cmake
#
# Generates the client API reference as Markdown pages for the project site:
#
#   cmake --build build --target MikanApiDocs        # write the pages and print the coverage report
#   cmake --build build --target MikanApiDocsCheck   # the same, failing on anything undescribed
#
# The pages land in build/ApiDocs/site/api, which is the tree the site carries. Nothing
# generated here is committed to this repository.
#
# Three sources feed one renderer, tools/api_docs.py:
#   - MikanClientCodeGen writes a JSON model of every reflected struct and enum
#   - Doxygen reads the client SDK headers for the descriptions reflection does not carry,
#     and reads the hand-written C# client
#   - TypeDoc reads the hand-written TypeScript client (only when npm is available)
#
# Neither target is part of the default build. Both are left out when Doxygen is missing.
#
# The renderer reads Doxygen's XML, which shifts between releases, so the release is pinned.
# InitialSetup_x64.bat and CI put that release in deps/doxygen, which is looked in first.
# Setting DOXYGEN_EXE at configure time names another copy.
set(MIKAN_DOXYGEN_VERSION "1.18.0")

if(DOXYGEN_EXE)
	set(_api_docs_doxygen "${DOXYGEN_EXE}")
else()
	find_program(MIKAN_DOXYGEN_EXECUTABLE doxygen
		HINTS "${ROOT_DIR}/deps/doxygen" "${ROOT_DIR}/deps/doxygen/bin")
	set(_api_docs_doxygen "${MIKAN_DOXYGEN_EXECUTABLE}")
endif()
if(NOT _api_docs_doxygen OR NOT EXISTS "${_api_docs_doxygen}")
	message(STATUS "Doxygen not found; the 'MikanApiDocs'/'MikanApiDocsCheck' targets are not created")
	return()
endif()

execute_process(COMMAND "${_api_docs_doxygen}" --version
	OUTPUT_VARIABLE _api_docs_doxygen_version
	OUTPUT_STRIP_TRAILING_WHITESPACE
	ERROR_QUIET)
if(NOT _api_docs_doxygen_version MATCHES "^${MIKAN_DOXYGEN_VERSION}( |$)")
	message(WARNING "Doxygen at ${_api_docs_doxygen} is '${_api_docs_doxygen_version}', and the API reference "
		"is rendered from ${MIKAN_DOXYGEN_VERSION}. Its pages may differ from the ones CI builds.")
endif()
if(NOT TARGET MikanClientCodeGen OR NOT MIKAN_CLIENT_SDK_HEADERS)
	return()
endif()

find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
	set(_api_docs_python "${Python3_EXECUTABLE}")
else()
	set(_api_docs_python "python")
endif()

set(MIKAN_API_DOCS_DIR "${CMAKE_BINARY_DIR}/ApiDocs")

# The documented headers are the shipped headers, so a header added to the SDK is documented
# without being named a second time
set(MIKAN_API_DOCS_CPP_INPUT "")
foreach(_api_docs_header ${MIKAN_CLIENT_SDK_HEADERS})
	string(APPEND MIKAN_API_DOCS_CPP_INPUT " \\\n                         \"${_api_docs_header}\"")
endforeach()

configure_file("${ROOT_DIR}/docs/api/Doxyfile.cpp.in" "${MIKAN_API_DOCS_DIR}/Doxyfile.cpp" @ONLY)
configure_file("${ROOT_DIR}/docs/api/Doxyfile.csharp.in" "${MIKAN_API_DOCS_DIR}/Doxyfile.csharp" @ONLY)

set(_api_docs_render_args
	--model "${MIKAN_API_DOCS_DIR}/model/api-model.json"
	--cpp-xml "${MIKAN_API_DOCS_DIR}/doxygen-cpp/xml"
	--csharp-xml "${MIKAN_API_DOCS_DIR}/doxygen-csharp/xml"
	--out "${MIKAN_API_DOCS_DIR}/site/api"
	--coverage "${MIKAN_API_DOCS_DIR}/coverage.json"
	--version "${MIKAN_VERSION_STRING}")

# TypeDoc runs from the TypeScript package, so it needs that package's dependencies installed
set(_api_docs_typescript_commands "")
set(_api_docs_typescript_depends "")
find_program(NPM_EXECUTABLE npm)
if(NPM_EXECUTABLE AND TARGET MikanTypeScriptNpmInstall)
	set(_api_docs_typescript_commands
		COMMAND "${NPM_EXECUTABLE}" exec -- typedoc --out "${MIKAN_API_DOCS_DIR}/typedoc")
	set(_api_docs_typescript_depends MikanTypeScriptNpmInstall)
	list(APPEND _api_docs_render_args --typescript-md "${MIKAN_API_DOCS_DIR}/typedoc")
else()
	message(STATUS "npm not found; 'MikanApiDocs' leaves the TypeScript client pages out")
endif()

# Both targets run the same steps. The check adds the flag that turns a gap into a failure.
function(mikan_add_api_docs_target target_name comment)
	add_custom_target(${target_name}
		COMMAND "${CMAKE_COMMAND}" -E make_directory "${MIKAN_API_DOCS_DIR}"
		COMMAND MikanClientCodeGen "${ROOT_DIR}/docs/api/DocsCodeGenConfig.json" "${MIKAN_API_DOCS_DIR}/model"
		COMMAND "${_api_docs_doxygen}" "${MIKAN_API_DOCS_DIR}/Doxyfile.cpp"
		COMMAND "${_api_docs_doxygen}" "${MIKAN_API_DOCS_DIR}/Doxyfile.csharp"
		${_api_docs_typescript_commands}
		COMMAND "${_api_docs_python}" "${ROOT_DIR}/tools/api_docs.py" ${_api_docs_render_args} ${ARGN}
		WORKING_DIRECTORY "${ROOT_DIR}/bindings/typescript"
		COMMENT "${comment}"
		VERBATIM)
	add_dependencies(${target_name} MikanClientCodeGen ${_api_docs_typescript_depends})
	set_target_properties(${target_name} PROPERTIES FOLDER Programs)
endfunction()

mikan_add_api_docs_target(MikanApiDocs "Generating the client API reference pages")
mikan_add_api_docs_target(MikanApiDocsCheck "Checking that the client API reference describes everything"
	--require-full-coverage)
