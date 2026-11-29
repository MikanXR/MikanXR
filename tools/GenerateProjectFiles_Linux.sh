#!/usr/bin/env bash
#
# Configures the Ninja build tree in build/, the Linux counterpart of
# GenerateProjectFiles_X64.bat. Run InitialSetup.sh first. Extra arguments are passed to
# cmake, e.g. -DCMAKE_BUILD_TYPE=Debug.
#
# The build tree has to be <repo>/build: the reflection generator's settings files name
# build/RfkGenerated as their output directory.

set -euo pipefail

REPO_ROOT_PATH="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DEPS_ROOT_PATH="${REPO_ROOT_PATH}/deps"
THIRDPARTY_ROOT_PATH="${REPO_ROOT_PATH}/thirdparty"
DIST_ROOT_PATH="${REPO_ROOT_PATH}/dist/Linux64"

cmake -S "${REPO_ROOT_PATH}" -B "${REPO_ROOT_PATH}/build" -G Ninja \
	-DCMAKE_BUILD_TYPE=Release \
	-DCMAKE_INSTALL_PREFIX="${DIST_ROOT_PATH}" \
	-DOpenCV_DIR="${DEPS_ROOT_PATH}/opencv/lib/cmake/opencv4" \
	-DOPENVR_ROOT_DIR="${THIRDPARTY_ROOT_PATH}/openvr" \
	-DOPENVR_HEADERS_ROOT_DIR="${THIRDPARTY_ROOT_PATH}/openvr/include" \
	-DCMAKE_PREFIX_PATH="${DEPS_ROOT_PATH}/easy_profiler/lib/cmake/easy_profiler" \
	-DCMAKE_RUNTIME_OUTPUT_DIRECTORY="${REPO_ROOT_PATH}/build/bin" \
	-DCMAKE_LIBRARY_OUTPUT_DIRECTORY="${REPO_ROOT_PATH}/build/bin" \
	-DCMAKE_UNITY_BUILD=ON \
	"$@"
