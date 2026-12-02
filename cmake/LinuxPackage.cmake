# LinuxPackage.cmake
#
# The Linux install tree's launcher scripts and its packaging targets. The tree is one
# flat, relocatable folder, which is also what a Steam depot holds.
#
#   cmake --install build
#   cmake --build build --target PACKAGE_APP        # dist/Mikan_<version>_Linux64.tar.gz
#   cmake --build build --target PACKAGE_APP_CUDA   # dist/Mikan_<version>_Linux64_cuda.tar.gz
#   cmake --build build --target PACKAGE_SYMBOLS    # dist/Mikan_<version>_Linux64_symbols.tar.gz
#
# Like their Windows counterparts the packaging targets archive whatever the last install
# wrote, and build and install nothing themselves.
#
# The NVIDIA libraries ONNX Runtime's CUDA provider loads are most of the tree's size and
# of no use without an NVIDIA card, so they are packaged apart. PACKAGE_APP leaves them
# out, and the models then run on the CPU. PACKAGE_APP_CUDA holds them alone and unpacks
# over the same folder, which makes it a second, optional Steam depot.

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
	install(FILES "${ROOT_DIR}/templates/linux/mikan-env.sh"
		DESTINATION "${MIKAN_ARCH_INSTALL_PATH}")
	install(PROGRAMS
		"${ROOT_DIR}/templates/linux/mikan.sh"
		"${ROOT_DIR}/templates/linux/mikancmd.sh"
		DESTINATION "${MIKAN_ARCH_INSTALL_PATH}")

	# What InitialSetup.sh --cuda adds beside ONNX Runtime, as shell patterns in the tree
	set(MIKAN_CUDA_PACKAGE_PATTERNS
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
	foreach(_pattern IN LISTS MIKAN_CUDA_PACKAGE_PATTERNS)
		list(APPEND _cuda_excludes "--exclude=./${_pattern}")
	endforeach()
	string(REPLACE ";" " " _cuda_globs "${MIKAN_CUDA_PACKAGE_PATTERNS}")

	file(MAKE_DIRECTORY "${MIKAN_ARCH_INSTALL_PATH}")
	file(MAKE_DIRECTORY "${MIKAN_ROOT_INSTALL_PATH}/symbols/${ARCH_LABEL}")

	# tar itself, not cmake -E tar, which has no way to leave files out. Archived from inside
	# the folder so that Mikan sits at the root of the archive.
	add_custom_target(PACKAGE_APP
		COMMAND tar czf "${_package_prefix}.tar.gz" ${_cuda_excludes} .
		WORKING_DIRECTORY "${MIKAN_ARCH_INSTALL_PATH}"
		COMMENT "Packaging the installed application"
		VERBATIM)

	# The shell expands the patterns, and tar fails on one that matches nothing, which is
	# what a tree installed without the NVIDIA libraries should do here
	add_custom_target(PACKAGE_APP_CUDA
		COMMAND sh -c "tar czf '${_package_prefix}_cuda.tar.gz' ${_cuda_globs}"
		WORKING_DIRECTORY "${MIKAN_ARCH_INSTALL_PATH}"
		COMMENT "Packaging the installed NVIDIA libraries"
		VERBATIM)

	add_custom_target(PACKAGE_SYMBOLS
		COMMAND tar czf "${_package_prefix}_symbols.tar.gz" .
		WORKING_DIRECTORY "${MIKAN_ROOT_INSTALL_PATH}/symbols/${ARCH_LABEL}"
		COMMENT "Packaging the installed debug symbols"
		VERBATIM)

	set_target_properties(PACKAGE_APP PACKAGE_APP_CUDA PACKAGE_SYMBOLS PROPERTIES FOLDER "Packaging")
endif()
