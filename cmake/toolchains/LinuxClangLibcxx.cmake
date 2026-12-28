# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

# LinuxClangLibcxx.cmake
#
# Builds with clang and libc++ in place of the distro's default C++ runtime, for a client
# application whose own toolchain is libc++ (Unreal Engine on Linux). A shared library's C++
# runtime has to match its host's wherever standard library types cross the boundary, and
# the client API's headers pass strings, vectors, and shared pointers.
#
#   cmake -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/LinuxClangLibcxx.cmake \
#         -DMIKAN_LIBCXX_TOOLCHAIN_ROOT=<toolchain>/x86_64-unknown-linux-gnu ...
#
# MIKAN_LIBCXX_TOOLCHAIN_ROOT names a self-contained clang toolchain: bin/clang++, the libc++
# headers in include/c++/v1, and libc++.a and libc++abi.a in lib64. That is the layout of the
# toolchain Unreal Engine ships, and the runtime is linked statically into each library, as
# the engine links it into its own modules. Left unset, clang comes from PATH and links the
# distro's shared libc++.
#
# No sysroot is set, so either way the build is against the host's C library.

set(MIKAN_LIBCXX_TOOLCHAIN_ROOT "" CACHE PATH
	"A clang toolchain carrying its own libc++ (bin/, include/c++/v1, lib64/). Empty uses clang from PATH.")

# A try_compile project reads this file again without the cache, so the root is forwarded
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES MIKAN_LIBCXX_TOOLCHAIN_ROOT)

if(MIKAN_LIBCXX_TOOLCHAIN_ROOT)
	if(NOT EXISTS "${MIKAN_LIBCXX_TOOLCHAIN_ROOT}/lib64/libc++.a")
		message(FATAL_ERROR "No libc++.a under ${MIKAN_LIBCXX_TOOLCHAIN_ROOT}/lib64")
	endif()

	set(CMAKE_C_COMPILER "${MIKAN_LIBCXX_TOOLCHAIN_ROOT}/bin/clang")
	set(CMAKE_CXX_COMPILER "${MIKAN_LIBCXX_TOOLCHAIN_ROOT}/bin/clang++")
	set(CMAKE_CXX_FLAGS_INIT "-nostdinc++ -isystem ${MIKAN_LIBCXX_TOOLCHAIN_ROOT}/include/c++/v1")
	set(CMAKE_CXX_STANDARD_LIBRARIES_INIT
		"-nostdlib++ ${MIKAN_LIBCXX_TOOLCHAIN_ROOT}/lib64/libc++.a ${MIKAN_LIBCXX_TOOLCHAIN_ROOT}/lib64/libc++abi.a -lpthread -lm")
else()
	set(CMAKE_C_COMPILER clang)
	set(CMAKE_CXX_COMPILER clang++)
	set(CMAKE_CXX_FLAGS_INIT "-stdlib=libc++")
endif()

# lld, which either clang finds beside itself. A self-contained toolchain's GNU ld does not
# search the distro's library folders for the libraries a shared library depends on.
set(CMAKE_EXE_LINKER_FLAGS_INIT "-fuse-ld=lld")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "-fuse-ld=lld")
set(CMAKE_MODULE_LINKER_FLAGS_INIT "-fuse-ld=lld")

# A statically linked runtime stays private to the library that links it, which the version
# script does. Exported, the copies bind to each other symbol by symbol at load, and one
# copy's stream setup then runs against another copy's locale tables and throws std::bad_cast
# before main. Kept private, each library uses its own copy whole, which is also what the
# engine's modules do. What crosses a library boundary is then limited to what the headers
# inline (strings, vectors, shared pointers, std::function): no stream or locale object, and
# no exception to be caught by type on the far side. The script leaves operator new and
# operator delete replaceable, for a host that replaces them.
if(MIKAN_LIBCXX_TOOLCHAIN_ROOT)
	set(_mikan_private_runtime "-Wl,--version-script=${CMAKE_CURRENT_LIST_DIR}/LinuxClangLibcxxPrivateRuntime.map")
	string(APPEND CMAKE_SHARED_LINKER_FLAGS_INIT " ${_mikan_private_runtime}")
	string(APPEND CMAKE_MODULE_LINKER_FLAGS_INIT " ${_mikan_private_runtime}")
endif()
