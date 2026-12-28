#!/usr/bin/env bash
# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

#
# Builds the client SDK against libc++ and installs it to dist/ClientSDK/Linux64_libcxx, for
# a client application whose own C++ runtime is libc++ (Unreal Engine on Linux). The build
# tree is build-libcxx, beside the default tree, and only the client SDK's targets are built
# in it. Run InitialSetup.sh first.
#
#   tools/BuildClientSdk_LinuxLibcxx.sh [toolchain root] [cmake arguments]
#
# The toolchain root is a clang toolchain carrying its own libc++, e.g. Unreal Engine's
#   <engine>/Engine/Extras/ThirdPartyNotUE/SDKs/HostLinux/Linux_x64/<version>/x86_64-unknown-linux-gnu
# Without one, clang and libc++ come from the distro's packages.

set -euo pipefail

REPO_ROOT_PATH="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

# A client SDK carries no profiler client
TOOLCHAIN_ARGS=("-DCMAKE_TOOLCHAIN_FILE=${REPO_ROOT_PATH}/cmake/toolchains/LinuxClangLibcxx.cmake" "-DMIKAN_TRACY=OFF")
if [[ $# -gt 0 && "$1" != -* ]]; then
	TOOLCHAIN_ARGS+=("-DMIKAN_LIBCXX_TOOLCHAIN_ROOT=$(cd "$1" && pwd)")
	shift
fi

MIKAN_BUILD_TREE=build-libcxx "${REPO_ROOT_PATH}/tools/GenerateProjectFiles_Linux.sh" \
	"${TOOLCHAIN_ARGS[@]}" "$@"

cmake --build "${REPO_ROOT_PATH}/build-libcxx" --target INSTALL_CLIENT_SDK
