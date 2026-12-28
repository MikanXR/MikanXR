# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

# The installed macOS application bundle: its last install step, and the archive of it

if(NOT APPLE)
	return()
endif()

# Declared after every add_subdirectory and after the symbol rules, so it runs once each
# binary is installed and stripped. Signing comes last, since every change to a binary
# after it would leave the signature invalid.
install(CODE "execute_process(COMMAND \"${ROOT_DIR}/tools/macos_assemble_bundle.sh\"
	\"${MIKAN_ARCH_INSTALL_PATH}\"
	\"${ROOT_DIR}\"
	\"${RFK_SHARED_LIBRARIES}\"
	COMMAND_ERROR_IS_FATAL ANY)")

# ditto keeps the links and the signature of a bundle, which zip tools built for other
# platforms do not
add_custom_target(PACKAGE_APP
	COMMAND ditto -c -k --keepParent "${MIKAN_ARCH_INSTALL_PATH}/Mikan.app"
		"${MIKAN_ROOT_INSTALL_PATH}/Mikan_${MIKAN_VERSION_STRING}_${ARCH_LABEL}.zip"
	COMMENT "Packaging the installed application"
	VERBATIM)

add_custom_target(PACKAGE_SYMBOLS
	COMMAND tar czf "${MIKAN_ROOT_INSTALL_PATH}/Mikan_${MIKAN_VERSION_STRING}_${ARCH_LABEL}_symbols.tar.gz" .
	WORKING_DIRECTORY "${MIKAN_ROOT_INSTALL_PATH}/symbols/${ARCH_LABEL}"
	COMMENT "Packaging the installed debug symbols"
	VERBATIM)

set_target_properties(PACKAGE_APP PACKAGE_SYMBOLS PROPERTIES FOLDER "Packaging")
