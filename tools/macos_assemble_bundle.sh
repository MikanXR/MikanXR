#!/usr/bin/env bash
# Finishes the installed application bundle, as the last step of the install.
#
# Usage: tools/macos_assemble_bundle.sh <install folder> <repo root> [library ...]
#
# The install rules leave Mikan.app in the install folder with the Chromium framework and
# the helper applications in it, and beside it MikanCmd, the editor's own libraries, and the
# resources folder. This moves those into the bundle, copies in the libraries under deps/
# and each library named on the command line, points every run path inside the bundle, and
# signs the result. The bundle then runs from any folder on a Mac with no checkout.

set -euo pipefail

INSTALL_DIR="${1:?usage: macos_assemble_bundle.sh <install folder> <repo root> [library ...]}"
ROOT_DIR="${2:?usage: macos_assemble_bundle.sh <install folder> <repo root> [library ...]}"
shift 2

APP="${INSTALL_DIR}/Mikan.app"
PROGRAMS="${APP}/Contents/MacOS"
FRAMEWORKS="${APP}/Contents/Frameworks"
RESOURCES="${APP}/Contents/Resources"
DEPS_DIR="${ROOT_DIR}/deps"

mkdir -p "${FRAMEWORKS}" "${RESOURCES}"

mv -f "${INSTALL_DIR}/MikanCmd" "${PROGRAMS}/MikanCmd"
find "${INSTALL_DIR}" -maxdepth 1 -name '*.dylib' -exec mv -f {} "${FRAMEWORKS}/" \;

rm -rf "${RESOURCES}/resources"
mv "${INSTALL_DIR}/resources" "${RESOURCES}/resources"

# The libraries the setup script built or fetched, with the links their install names
# resolve through
copy_libraries() {
	local folder="$1"
	local pattern="$2"
	find "${folder}" -maxdepth 1 -name "${pattern}" ! -name '*.dSYM' -exec cp -af {} "${FRAMEWORKS}/" \;
}
copy_libraries "${DEPS_DIR}/SDL2/lib" 'libSDL2*.dylib'
copy_libraries "${DEPS_DIR}/SDL2_image/lib" 'libSDL2_image*.dylib'
copy_libraries "${DEPS_DIR}/SDL2_ttf/lib" 'libSDL2_ttf*.dylib'
copy_libraries "${DEPS_DIR}/opencv/lib" 'libopencv_*.dylib'
# OpenCV's video module links the Orbbec SDK its build fetched
copy_libraries "${DEPS_DIR}/opencv/lib" 'libOrbbecSDK*.dylib'
copy_libraries "${DEPS_DIR}/ffmpeg/lib" 'libav*.dylib'
copy_libraries "${DEPS_DIR}/ffmpeg/lib" 'libsw*.dylib'
copy_libraries "${DEPS_DIR}/onnxruntime/lib" 'libonnxruntime*.dylib'
for library in "$@"; do
	cp -af "${library}" "${FRAMEWORKS}/"
done

# Every run path a binary was built with names a folder of the build machine
set_run_path() {
	local binary="$1"
	local run_path="$2"
	local existing
	while IFS= read -r existing; do
		install_name_tool -delete_rpath "${existing}" "${binary}" 2>/dev/null || true
	done < <(otool -l "${binary}" | awk '/LC_RPATH/ { getline; getline; print $2 }' | sort -u)
	install_name_tool -add_rpath "${run_path}" "${binary}"
}

for program in "${PROGRAMS}/Mikan" "${PROGRAMS}/MikanCmd"; do
	set_run_path "${program}" "@executable_path/../Frameworks"
done
while IFS= read -r -d '' library; do
	set_run_path "${library}" "@loader_path"
done < <(find "${FRAMEWORKS}" -maxdepth 1 -type f -name '*.dylib' -print0)

"${ROOT_DIR}/tools/macos_sign_bundle.sh" "${APP}"
