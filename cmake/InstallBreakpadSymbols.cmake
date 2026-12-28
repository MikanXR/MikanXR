# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

# InstallBreakpadSymbols.cmake
#
# Run by the install step once per binary:
#
#   cmake -DDUMP_SYMS=<dump_syms> -DBINARY=<built binary> -DINSTALLED_BINARY=<installed copy>
#         -DSYMBOLS_DIR=<symbol store> -P InstallBreakpadSymbols.cmake
#
# Writes the binary's Breakpad symbol file into the store, at the path minidump_stackwalk
# looks it up by, <name>/<id>/<name>.sym, and strips the installed copy. The symbol file is
# made from the built binary, which still has its debug info after an earlier install
# stripped the installed one. The two share a build id, which is what the id in the path
# is made from. A binary that was built and not installed gets a symbol file and no strip.
#
# On macOS the built binary's debug info is in the object files it was linked from, so
# dsymutil first links it into a dSYM for dump_syms to read.

get_filename_component(binary_name "${BINARY}" NAME)
set(scratch_file "${SYMBOLS_DIR}/${binary_name}.sym.tmp")
file(MAKE_DIRECTORY "${SYMBOLS_DIR}")

if(CMAKE_HOST_APPLE)
	set(scratch_dsym "${SYMBOLS_DIR}/${binary_name}.dSYM.tmp")
	execute_process(
		COMMAND dsymutil "${BINARY}" -o "${scratch_dsym}"
		COMMAND_ERROR_IS_FATAL ANY)
	set(dump_command "${DUMP_SYMS}" -g "${scratch_dsym}" "${BINARY}")
else()
	set(dump_command "${DUMP_SYMS}" "${BINARY}")
endif()

execute_process(
	COMMAND ${dump_command}
	OUTPUT_FILE "${scratch_file}"
	ERROR_VARIABLE dump_errors
	RESULT_VARIABLE dump_result)
if(CMAKE_HOST_APPLE)
	file(REMOVE_RECURSE "${scratch_dsym}")
endif()
if(NOT dump_result EQUAL 0)
	file(REMOVE "${scratch_file}")
	message(FATAL_ERROR "dump_syms failed on ${BINARY}: ${dump_errors}")
endif()

# The first line reads: MODULE <os> <cpu> <id> <name>
file(STRINGS "${scratch_file}" module_line LIMIT_COUNT 1)
if(NOT module_line MATCHES "^MODULE [^ ]+ [^ ]+ ([0-9A-Fa-f]+) (.+)$")
	file(REMOVE "${scratch_file}")
	message(FATAL_ERROR "dump_syms wrote no MODULE line for ${BINARY}")
endif()
set(module_id "${CMAKE_MATCH_1}")
set(module_name "${CMAKE_MATCH_2}")

file(MAKE_DIRECTORY "${SYMBOLS_DIR}/${module_name}/${module_id}")
file(RENAME "${scratch_file}" "${SYMBOLS_DIR}/${module_name}/${module_id}/${module_name}.sym")

if(EXISTS "${INSTALLED_BINARY}")
	if(CMAKE_HOST_APPLE)
		# Apple's strip has no --strip-unneeded. -x drops the local symbols and keeps the
		# global ones a plugin resolves against.
		set(strip_command strip -x "${INSTALLED_BINARY}")
	else()
		set(strip_command strip --strip-unneeded "${INSTALLED_BINARY}")
	endif()
	execute_process(
		COMMAND ${strip_command}
		COMMAND_ERROR_IS_FATAL ANY)
endif()
