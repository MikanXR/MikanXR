#!/usr/bin/env bash
# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

#
# Configures the Ninja build tree in build/, the macOS counterpart of
# GenerateProjectFiles_X64.bat and GenerateProjectFiles_Linux.sh. Run InitialSetup_macOS.sh
# first. Extra arguments are passed to cmake, e.g. -DCMAKE_BUILD_TYPE=Debug.
#
# The build tree is <repo>/build unless MIKAN_BUILD_TREE names another folder under the repo.
# Whichever tree builds, the reflection generator writes to build/RfkGenerated, which its
# settings files name.
#
# MIKAN_COMMON_DIR builds against a local MikanCommon checkout in place of the pinned commit.
# The build tree remembers it, so clear it with cmake -UFETCHCONTENT_SOURCE_DIR_MIKANCOMMON.

set -euo pipefail

REPO_ROOT_PATH="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DEPS_ROOT_PATH="${REPO_ROOT_PATH}/deps"
THIRDPARTY_ROOT_PATH="${REPO_ROOT_PATH}/thirdparty"
DIST_ROOT_PATH="${REPO_ROOT_PATH}/dist/MacArm64"
BUILD_ROOT_PATH="${REPO_ROOT_PATH}/${MIKAN_BUILD_TREE:-build}"

MIKAN_COMMON_OVERRIDE=()
if [ -n "${MIKAN_COMMON_DIR:-}" ]; then
	MIKAN_COMMON_OVERRIDE=("-DFETCHCONTENT_SOURCE_DIR_MIKANCOMMON=${MIKAN_COMMON_DIR}")
fi

# The .NET SDK InitialSetup_macOS.sh --brew installs, which Homebrew leaves off the PATH. Without
# it cmake takes whichever dotnet the PATH has, and skips the C# projects when there is none.
DOTNET_OVERRIDE=()
if [ -x "/opt/homebrew/opt/dotnet@10/bin/dotnet" ]; then
	DOTNET_OVERRIDE=("-DDOTNET_EXECUTABLE=/opt/homebrew/opt/dotnet@10/bin/dotnet")
fi

# The libraries InitialSetup_macOS.sh built, which the find modules search before the system.
# A framework of the same name installed on the machine is looked at last.
PREFIX_PATH="${DEPS_ROOT_PATH}/sdl2;${DEPS_ROOT_PATH}/sdl2_image;${DEPS_ROOT_PATH}/sdl2_ttf"
PREFIX_PATH="${PREFIX_PATH};${DEPS_ROOT_PATH}/libharu;${DEPS_ROOT_PATH}/lua"

# The deployment target and architecture are the ones InitialSetup_macOS.sh built deps/ for
cmake -S "${REPO_ROOT_PATH}" -B "${BUILD_ROOT_PATH}" -G Ninja \
	-DCMAKE_BUILD_TYPE=Release \
	-DCMAKE_OSX_DEPLOYMENT_TARGET=14.0 \
	-DCMAKE_OSX_ARCHITECTURES=arm64 \
	-DCMAKE_INSTALL_PREFIX="${DIST_ROOT_PATH}" \
	-DCMAKE_PREFIX_PATH="${PREFIX_PATH}" \
	-DCMAKE_FIND_FRAMEWORK=LAST \
	-DOpenCV_DIR="${DEPS_ROOT_PATH}/opencv/lib/cmake/opencv4" \
	-DOPENVR_ROOT_DIR="${THIRDPARTY_ROOT_PATH}/openvr" \
	-DOPENVR_HEADERS_ROOT_DIR="${THIRDPARTY_ROOT_PATH}/openvr/include" \
	-DCMAKE_RUNTIME_OUTPUT_DIRECTORY="${BUILD_ROOT_PATH}/bin" \
	-DCMAKE_LIBRARY_OUTPUT_DIRECTORY="${BUILD_ROOT_PATH}/bin" \
	-DCMAKE_UNITY_BUILD=ON \
	${MIKAN_COMMON_OVERRIDE[@]+"${MIKAN_COMMON_OVERRIDE[@]}"} \
	${DOTNET_OVERRIDE[@]+"${DOTNET_OVERRIDE[@]}"} \
	"$@"
