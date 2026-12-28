#!/usr/bin/env bash
# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

# Finishes the installed application bundle, as the last step of the install.
#
# Usage: tools/macos_assemble_bundle.sh <install folder> <repo root> [library ...]
#
# The install rules leave Mikan.app in the install folder with the Chromium framework and
# the helper applications in it, and beside it MikanCmd, the editor's own libraries, and the
# resources folder. This moves those into the bundle, copies in the libraries under deps/
# and each library named on the command line, with GStreamer's plugins and plugin scanner
# when the build has the plugins that use them, points every run path inside the bundle, and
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
# The versioned names alone: the archive's unversioned name is a second whole copy that no
# binary names
copy_libraries "${DEPS_DIR}/onnxruntime/lib" 'libonnxruntime.*.dylib'
for library in "$@"; do
	cp -af "${library}" "${FRAMEWORKS}/"
done

# GStreamer, for a build that has a plugin linking it. Its libraries sit with the others, its
# plugins in a folder of their own that the editor names as the plugin path, and the program
# it scans them with beside the editor. The folder has no period in its name, since code
# signing reads a folder with one as a bundle.
GSTREAMER_DIR="${DEPS_DIR}/gstreamer"
GSTREAMER_PLUGINS="${FRAMEWORKS}/gstreamer"
GSTREAMER_SCANNER="${PROGRAMS}/gst-plugin-scanner"
rm -rf "${GSTREAMER_PLUGINS}" "${GSTREAMER_SCANNER}"
if [[ -f "${FRAMEWORKS}/libMikanGStreamerVideo.dylib" || -f "${FRAMEWORKS}/libMikanARKitVideo.dylib" ]]; then
	copy_libraries "${GSTREAMER_DIR}/lib" '*.dylib'
	mkdir -p "${GSTREAMER_PLUGINS}"
	find "${GSTREAMER_DIR}/lib/gstreamer-1.0" -maxdepth 1 -name '*.dylib' -exec cp -af {} "${GSTREAMER_PLUGINS}/" \;
	cp -af "${GSTREAMER_DIR}/libexec/gstreamer-1.0/gst-plugin-scanner" "${GSTREAMER_SCANNER}"
fi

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

while IFS= read -r -d '' program; do
	set_run_path "${program}" "@executable_path/../Frameworks"
done < <(find "${PROGRAMS}" -maxdepth 1 -type f -print0)
while IFS= read -r -d '' library; do
	set_run_path "${library}" "@loader_path"
done < <(find "${FRAMEWORKS}" -maxdepth 1 -type f -name '*.dylib' -print0)
if [[ -d "${GSTREAMER_PLUGINS}" ]]; then
	while IFS= read -r -d '' plugin; do
		set_run_path "${plugin}" "@loader_path/.."
	done < <(find "${GSTREAMER_PLUGINS}" -maxdepth 1 -type f -name '*.dylib' -print0)
fi

"${ROOT_DIR}/tools/macos_sign_bundle.sh" "${APP}"
