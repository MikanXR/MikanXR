#!/usr/bin/env bash
# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

#
# Configures the Ninja build tree in build/, the Linux counterpart of
# GenerateProjectFiles_X64.bat. Run InitialSetup.sh first. Extra arguments are passed to
# cmake, e.g. -DCMAKE_BUILD_TYPE=Debug.
#
# The build tree is <repo>/build unless MIKAN_BUILD_TREE names another folder under the repo.
# Whichever tree builds, the reflection generator writes to build/RfkGenerated, which its
# settings files name.
#
# The tree carries the Tracy profiler client. Pass -DMIKAN_TRACY=OFF to leave it out, which a
# release build does.
#
# MIKAN_COMMON_DIR builds against a local MikanCommon checkout in place of the pinned commit.
# The build tree remembers it, so clear it with cmake -UFETCHCONTENT_SOURCE_DIR_MIKANCOMMON.

set -euo pipefail

REPO_ROOT_PATH="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DEPS_ROOT_PATH="${REPO_ROOT_PATH}/deps"
THIRDPARTY_ROOT_PATH="${REPO_ROOT_PATH}/thirdparty"
DIST_ROOT_PATH="${REPO_ROOT_PATH}/dist/Linux64"
BUILD_ROOT_PATH="${REPO_ROOT_PATH}/${MIKAN_BUILD_TREE:-build}"

MIKAN_COMMON_OVERRIDE=()
if [ -n "${MIKAN_COMMON_DIR:-}" ]; then
	MIKAN_COMMON_OVERRIDE=("-DFETCHCONTENT_SOURCE_DIR_MIKANCOMMON=${MIKAN_COMMON_DIR}")
fi

cmake -S "${REPO_ROOT_PATH}" -B "${BUILD_ROOT_PATH}" -G Ninja \
	-DCMAKE_BUILD_TYPE=Release \
	-DCMAKE_INSTALL_PREFIX="${DIST_ROOT_PATH}" \
	-DOpenCV_DIR="${DEPS_ROOT_PATH}/opencv/lib/cmake/opencv4" \
	-DOPENVR_ROOT_DIR="${THIRDPARTY_ROOT_PATH}/openvr" \
	-DOPENVR_HEADERS_ROOT_DIR="${THIRDPARTY_ROOT_PATH}/openvr/include" \
	-DMIKAN_TRACY=ON \
	-DCMAKE_RUNTIME_OUTPUT_DIRECTORY="${BUILD_ROOT_PATH}/bin" \
	-DCMAKE_LIBRARY_OUTPUT_DIRECTORY="${BUILD_ROOT_PATH}/bin" \
	-DCMAKE_UNITY_BUILD=ON \
	"${MIKAN_COMMON_OVERRIDE[@]}" \
	"$@"
