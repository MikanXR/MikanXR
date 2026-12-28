# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

# LinuxPackage.cmake
#
# The Linux install tree's launcher scripts and its packaging targets. The tree is one
# flat, relocatable folder, which is also what a Steam depot holds.
#
#   cmake --install build
#   cmake --build build --target PACKAGE_APP        # dist/Mikan_<version>_Linux64.tar.gz
#   cmake --build build --target PACKAGE_SYMBOLS    # dist/Mikan_<version>_Linux64_symbols.tar.gz
#
# Like their Windows counterparts the packaging targets archive whatever the last install
# wrote, and build and install nothing themselves.
#
# ONNX Runtime's CUDA provider library and the NVIDIA libraries it loads are most of the
# tree's size and of no use without an NVIDIA card, so no archive holds them. PACKAGE_APP
# leaves them out, and the models then run on the CPU. The tree carries MikanCommon's
# fetch-nvidia.sh and its list in their place, which fetch them into the folder the two
# are run from, or into the nvidia folder the applications of a package share.

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
	install(FILES "${ROOT_DIR}/templates/linux/mikan-env.sh"
		DESTINATION "${MIKAN_ARCH_INSTALL_PATH}")
	install(PROGRAMS
		"${ROOT_DIR}/templates/linux/mikan.sh"
		"${ROOT_DIR}/templates/linux/mikancmd.sh"
		DESTINATION "${MIKAN_ARCH_INSTALL_PATH}")

	# The fetch script and its list, from the MikanCommon the build compiles, the list
	# under the name the script looks for beside itself
	install(PROGRAMS "${mikancommon_SOURCE_DIR}/nvidia/fetch-nvidia.sh"
		DESTINATION "${MIKAN_ARCH_INSTALL_PATH}")
	install(FILES "${mikancommon_SOURCE_DIR}/nvidia/runtime.txt"
		DESTINATION "${MIKAN_ARCH_INSTALL_PATH}"
		RENAME "nvidia-runtime.txt")

	# What the script fetches, and what a tree installed from deps/ set up with --cuda
	# holds already, as shell patterns in the tree
	set(MIKAN_NVIDIA_FETCHED_PATTERNS
		"libonnxruntime_providers_cuda.so"
		"libcublas.so*"
		"libcublasLt.so*"
		"libcudart.so*"
		"libcudnn*.so*"
		"libcufft.so*"
		"libcufftw.so*"
		"libcurand.so*"
		"libnvblas.so*"
		"libnvrtc*.so*"
		"nvidia-licenses")

	set(_package_prefix "${MIKAN_ROOT_INSTALL_PATH}/Mikan_${MIKAN_VERSION_STRING}_${ARCH_LABEL}")
	set(_cuda_excludes "")
	foreach(_pattern IN LISTS MIKAN_NVIDIA_FETCHED_PATTERNS)
		list(APPEND _cuda_excludes "--exclude=./${_pattern}")
	endforeach()

	file(MAKE_DIRECTORY "${MIKAN_ARCH_INSTALL_PATH}")
	file(MAKE_DIRECTORY "${MIKAN_ROOT_INSTALL_PATH}/symbols/${ARCH_LABEL}")

	# tar itself, not cmake -E tar, which has no way to leave files out. Archived from inside
	# the folder so that Mikan sits at the root of the archive.
	add_custom_target(PACKAGE_APP
		COMMAND tar czf "${_package_prefix}.tar.gz" ${_cuda_excludes} .
		WORKING_DIRECTORY "${MIKAN_ARCH_INSTALL_PATH}"
		COMMENT "Packaging the installed application"
		VERBATIM)

	add_custom_target(PACKAGE_SYMBOLS
		COMMAND tar czf "${_package_prefix}_symbols.tar.gz" .
		WORKING_DIRECTORY "${MIKAN_ROOT_INSTALL_PATH}/symbols/${ARCH_LABEL}"
		COMMENT "Packaging the installed debug symbols"
		VERBATIM)

	set_target_properties(PACKAGE_APP PACKAGE_SYMBOLS PROPERTIES FOLDER "Packaging")
endif()
