#!/usr/bin/env bash
# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

#
# macOS counterpart of InitialSetup_x64.bat and InitialSetup.sh: fetches the dependencies
# the build reads out of deps/, and builds the ones no upstream binary covers.
#
#   ./InitialSetup_macOS.sh            fetch and build whatever is missing under deps/
#   ./InitialSetup_macOS.sh --brew     also install the build tools with Homebrew first
#   ./InitialSetup_macOS.sh --brew --skip-deps
#                                      install the build tools and leave deps/ alone, for a
#                                      machine that restores deps/ from a cache
#   ./InitialSetup_macOS.sh --clean    remove build/ and deps/ first
#
# Homebrew supplies tools only. Every library the build links is built or unpacked here for
# the deployment target below, since a Homebrew library is built for the host's macOS and
# names an absolute install path, so it cannot ship inside an app.
#
# Each dependency is skipped when its folder already exists, so a rerun after a failed
# step picks up where it stopped. Baseline: Apple silicon, Xcode's clang.

set -euo pipefail

# A dependency's folder under deps/ is what marks it done, so one that a failed step left
# half filled is removed on the way out
IN_PROGRESS_DIR=""
trap 'if [[ -n "${IN_PROGRESS_DIR}" ]]; then rm -rf "${IN_PROGRESS_DIR}"; fi' EXIT

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DEPS_DIR="${ROOT_DIR}/deps"
JOBS="$(sysctl -n hw.ncpu)"

# The oldest macOS the app and every library here runs on
export MACOSX_DEPLOYMENT_TARGET="14.0"
ARCH="arm64"

# The versions InitialSetup_x64.bat and InitialSetup.sh fetch or build
SDL2_VERSION="2.30.10"
SDL2_IMAGE_VERSION="2.8.8"
SDL2_TTF_VERSION="2.24.0"
LIBHARU_VERSION="2.4.5"
LIBPNG_VERSION="1.6.43"
OPENCV_VERSION="4.10.0"
FFMPEG_VERSION="7.1.1"
ONNXRUNTIME_VERSION="1.32.0"
ONNXRUNTIME_SHA256="8ddca23f532b9d4fbb279ba9b08dab6c0ac94fdc9aec2eb44a1db7049216c043"
BREAKPAD_VERSION="v2026.07.24"
SYPHON_COMMIT="f4761677a45b8034a3c2069ec0f3d2553da81fba"
OPENSSL_VERSION="3.5.4"
OPENSSL_SHA256="967311f84955316969bdb1d8d4b983718ef42338639c621ec4c34fddef355e99"
CEF_VERSION="145.0.27+g4ddda2e+chromium-145.0.7632.117"
LUA_VERSION="5.4.7"
GSTREAMER_VERSION="1.26.10"
GSTREAMER_RUNTIME_SHA256="48898f1969dc79f8d0523a717215e30d7fd5cb58640a810a824410c684353abc"
GSTREAMER_DEVEL_SHA256="fee92b27b495b74117a215067cb4df8520fefd016acecaba305b548720f0837d"

# dotnet@10 is the SDK the C# projects build with. Homebrew leaves a versioned formula off the
# PATH, so GenerateProjectFiles_macOS.sh names it to cmake.
BREW_PACKAGES=(cmake ninja nasm pkg-config ccache dotnet@10)

DO_BREW=0
DO_CLEAN=0
DO_DEPS=1
for arg in "$@"; do
	case "${arg}" in
		--brew) DO_BREW=1 ;;
		--clean) DO_CLEAN=1 ;;
		--skip-deps) DO_DEPS=0 ;;
		*)
			echo "Unknown argument: ${arg}" >&2
			exit 2
			;;
	esac
done

if [[ "${DO_BREW}" -eq 1 ]]; then
	echo "Installing build tools..."
	brew install "${BREW_PACKAGES[@]}"
fi

if [[ "${DO_CLEAN}" -eq 1 ]]; then
	echo "Removing build/ and deps/..."
	rm -rf "${ROOT_DIR}/build" "${DEPS_DIR}"
fi

if [[ "${DO_DEPS}" -eq 0 ]]; then
	exit 0
fi

mkdir -p "${DEPS_DIR}"
cd "${DEPS_DIR}"

# download <url> <output file>
download()
{
	echo "Downloading $2..."
	curl --fail --location --retry 3 --output "$2" "$1"
}

# cmake_dependency <name> <source folder> <cmake arguments...>
# Configures, builds, and installs a CMake project into deps/<name>. The policy floor lets
# a current CMake configure the projects here that declare a minimum it no longer supports.
cmake_dependency()
{
	local name="$1"
	local source_dir="$2"
	shift 2
	cmake -S "${source_dir}" -B "${name}-build" -G Ninja \
		-DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_INSTALL_PREFIX="${DEPS_DIR}/${name}" \
		-DCMAKE_OSX_ARCHITECTURES="${ARCH}" \
		-DCMAKE_OSX_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET}" \
		-DCMAKE_INSTALL_NAME_DIR="@rpath" \
		-DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
		"$@"
	cmake --build "${name}-build" --parallel "${JOBS}"
	cmake --install "${name}-build" || { rm -rf "${DEPS_DIR:?}/${name}"; exit 1; }
	rm -rf "${name}-build"
}

# SDL2 and its two companions, built from source as dynamic libraries. SDL2_image reads
# through the system's ImageIO, and SDL2_ttf builds the FreeType its archive carries, so
# neither brings a library of its own.
if [[ ! -d sdl2 ]]; then
	download "https://github.com/libsdl-org/SDL/releases/download/release-${SDL2_VERSION}/SDL2-${SDL2_VERSION}.tar.gz" sdl2.tar.gz
	mkdir -p sdl2-src
	tar -xzf sdl2.tar.gz -C sdl2-src --strip-components=1
	rm sdl2.tar.gz
	cmake_dependency sdl2 sdl2-src -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TEST=OFF
	rm -rf sdl2-src
fi

if [[ ! -d sdl2_image ]]; then
	download "https://github.com/libsdl-org/SDL_image/releases/download/release-${SDL2_IMAGE_VERSION}/SDL2_image-${SDL2_IMAGE_VERSION}.tar.gz" sdl2_image.tar.gz
	mkdir -p sdl2_image-src
	tar -xzf sdl2_image.tar.gz -C sdl2_image-src --strip-components=1
	rm sdl2_image.tar.gz
	cmake_dependency sdl2_image sdl2_image-src \
		-DCMAKE_PREFIX_PATH="${DEPS_DIR}/sdl2" \
		-DBUILD_SHARED_LIBS=ON -DSDL2IMAGE_SAMPLES=OFF -DSDL2IMAGE_TESTS=OFF \
		-DSDL2IMAGE_DEPS_SHARED=OFF -DSDL2IMAGE_VENDORED=OFF -DSDL2IMAGE_BACKEND_IMAGEIO=ON \
		-DSDL2IMAGE_AVIF=OFF -DSDL2IMAGE_JXL=OFF -DSDL2IMAGE_TIF=OFF -DSDL2IMAGE_WEBP=OFF
	rm -rf sdl2_image-src
fi

if [[ ! -d sdl2_ttf ]]; then
	download "https://github.com/libsdl-org/SDL_ttf/releases/download/release-${SDL2_TTF_VERSION}/SDL2_ttf-${SDL2_TTF_VERSION}.tar.gz" sdl2_ttf.tar.gz
	mkdir -p sdl2_ttf-src
	tar -xzf sdl2_ttf.tar.gz -C sdl2_ttf-src --strip-components=1
	rm sdl2_ttf.tar.gz
	cmake_dependency sdl2_ttf sdl2_ttf-src \
		-DCMAKE_PREFIX_PATH="${DEPS_DIR}/sdl2" \
		-DBUILD_SHARED_LIBS=ON -DSDL2TTF_SAMPLES=OFF -DSDL2TTF_VENDORED=ON -DSDL2TTF_HARFBUZZ=OFF
	rm -rf sdl2_ttf-src
fi

# libpng, as a static library, which libharu embeds PNG images through
if [[ ! -d libpng ]]; then
	download "https://github.com/pnggroup/libpng/archive/refs/tags/v${LIBPNG_VERSION}.tar.gz" libpng.tar.gz
	mkdir -p libpng-src
	tar -xzf libpng.tar.gz -C libpng-src --strip-components=1
	rm libpng.tar.gz
	cmake_dependency libpng libpng-src -DPNG_SHARED=OFF -DPNG_TESTS=OFF -DPNG_TOOLS=OFF -DPNG_FRAMEWORK=OFF
	rm -rf libpng-src
fi

# libharu, the PDF writer, as a static library like the Windows package
if [[ ! -d libharu ]]; then
	download "https://github.com/libharu/libharu/archive/refs/tags/v${LIBHARU_VERSION}.tar.gz" libharu.tar.gz
	mkdir -p libharu-src
	tar -xzf libharu.tar.gz -C libharu-src --strip-components=1
	rm libharu.tar.gz
	cmake_dependency libharu libharu-src -DBUILD_SHARED_LIBS=OFF -DLIBHPDF_EXAMPLES=OFF \
		-DCMAKE_PREFIX_PATH="${DEPS_DIR}/libpng" -DCMAKE_FIND_FRAMEWORK=LAST
	rm -rf libharu-src
fi

# Lua, as a static library. Its makefile has no install prefix that suits deps/, so the
# library and the headers are copied out.
if [[ ! -d lua ]]; then
	download "https://www.lua.org/ftp/lua-${LUA_VERSION}.tar.gz" lua.tar.gz
	mkdir -p lua-src
	tar -xzf lua.tar.gz -C lua-src --strip-components=1
	rm lua.tar.gz
	make -C lua-src/src -j "${JOBS}" liblua.a \
		MYCFLAGS="-arch ${ARCH} -DLUA_USE_MACOSX" MYLDFLAGS="-arch ${ARCH}"
	IN_PROGRESS_DIR="${DEPS_DIR}/lua"
	mkdir -p lua/include lua/lib
	cp lua-src/src/liblua.a lua/lib/
	cp lua-src/src/lua.h lua-src/src/luaconf.h lua-src/src/lualib.h lua-src/src/lauxlib.h lua-src/src/lua.hpp lua/include/
	rm -rf lua-src
	IN_PROGRESS_DIR=""
fi

# FFmpeg, built from source with the containers and codecs the editor uses and no external
# library, which keeps it under the LGPL. The configure line is InitialSetup.sh's, with
# VideoToolbox, the system's own encoder, added so a recording is H.264. Each library is
# named by run path, so the app finds the copies it ships.
if [[ ! -d ffmpeg ]]; then
	download "https://ffmpeg.org/releases/ffmpeg-${FFMPEG_VERSION}.tar.xz" ffmpeg.tar.xz
	mkdir -p ffmpeg-src
	tar -xJf ffmpeg.tar.xz -C ffmpeg-src --strip-components=1
	rm ffmpeg.tar.xz
	(
		cd ffmpeg-src
		./configure \
			--prefix="${DEPS_DIR}/ffmpeg" \
			--arch="${ARCH}" \
			--install-name-dir="@rpath" \
			--enable-shared --disable-static \
			--disable-programs --disable-doc --disable-autodetect \
			--disable-avdevice --disable-avfilter --disable-swresample --disable-network \
			--disable-everything \
			--enable-protocol=file,subfile \
			--enable-demuxer=mov,avi,matroska \
			--enable-muxer=mp4,mov,avi,matroska \
			--enable-decoder=h264,hevc,mpeg4,mjpeg,rawvideo \
			--enable-videotoolbox \
			--enable-encoder=mpeg4,mjpeg,rawvideo,h264_videotoolbox \
			--enable-parser=h264,hevc,mpeg4video,mjpeg \
			--enable-bsf=h264_mp4toannexb,hevc_mp4toannexb
		make -j "${JOBS}"
		make install || { rm -rf "${DEPS_DIR}/ffmpeg"; exit 1; }
	)
	rm -rf ffmpeg-src
	# An OpenCV from before this step links another FFmpeg
	rm -rf opencv
fi

# OpenCV, built from source with the module list InitialSetup.sh builds. It finds the
# FFmpeg above through pkg-config. The capture and image formats the editor never opens
# are named off, since OpenCV otherwise links whichever of their libraries the machine has.
if [[ ! -d opencv ]]; then
	download "https://github.com/opencv/opencv/archive/refs/tags/${OPENCV_VERSION}.tar.gz" opencv.tar.gz
	mkdir -p opencv-src
	tar -xzf opencv.tar.gz -C opencv-src --strip-components=1
	rm opencv.tar.gz
	PKG_CONFIG_PATH="${DEPS_DIR}/ffmpeg/lib/pkgconfig" cmake_dependency opencv opencv-src \
		-DBUILD_LIST=core,imgproc,imgcodecs,calib3d,features2d,flann,objdetect,video,videoio,dnn \
		-DBUILD_SHARED_LIBS=ON \
		-DBUILD_TESTS=OFF -DBUILD_PERF_TESTS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_opencv_apps=OFF \
		-DBUILD_JAVA=OFF -DBUILD_opencv_python3=OFF -DBUILD_opencv_python2=OFF \
		-DBUILD_ZLIB=ON -DBUILD_PNG=ON -DBUILD_JPEG=ON -DBUILD_TIFF=ON \
		-DWITH_FFMPEG=ON -DWITH_GSTREAMER=OFF -DWITH_QT=OFF -DWITH_AVFOUNDATION=OFF \
		-DWITH_OPENCL=ON -DWITH_CUDA=OFF -DWITH_IPP=OFF -DWITH_ITT=OFF \
		-DWITH_1394=OFF -DWITH_OPENEXR=OFF -DWITH_WEBP=OFF -DWITH_OPENJPEG=OFF -DWITH_JASPER=OFF \
		-DWITH_EIGEN=OFF -DWITH_PROTOBUF=ON -DBUILD_PROTOBUF=ON \
		-DCMAKE_SHARED_LINKER_FLAGS="-Wl,-rpath,${DEPS_DIR}/ffmpeg/lib"
	rm -rf opencv-src
fi

# Breakpad, built from source. The client library writes the crash minidumps, dump_syms
# turns a binary's debug info into a symbol file, and minidump_stackwalk reads a dump
# against those files. Breakpad's makefile builds no macOS client, so its sources are
# compiled here, the list its Xcode project names for an in-process handler.
if [[ ! -d breakpad ]]; then
	download "https://github.com/google/breakpad/archive/refs/tags/${BREAKPAD_VERSION}.tar.gz" breakpad.tar.gz
	mkdir -p breakpad-src breakpad-build/obj
	tar -xzf breakpad.tar.gz -C breakpad-src --strip-components=1
	rm breakpad.tar.gz
	# A stack overflow leaves the stack pointer in the guard region, and the handler as
	# released fails to read the stack from there, leaving a dump nothing can open
	patch -d breakpad-src -p1 < "${ROOT_DIR}/tools/patches/breakpad-mac-stack-overflow.patch"

	breakpad_client_sources=(
		client/mac/handler/breakpad_nlist_64.cc
		client/mac/handler/dynamic_images.cc
		client/mac/handler/exception_handler.cc
		client/mac/handler/minidump_generator.cc
		client/mac/handler/protected_memory_allocator.cc
		client/mac/crash_generation/crash_generation_client.cc
		client/minidump_file_writer.cc
		common/mac/MachIPC.mm
		common/mac/arch_utilities.cc
		common/mac/bootstrap_compat.cc
		common/mac/file_id.cc
		common/mac/macho_id.cc
		common/mac/macho_utilities.cc
		common/mac/macho_walker.cc
		common/mac/string_utilities.cc
		common/convert_UTF.cc
		common/md5.cc
		common/string_conversion.cc
	)
	# The two forced includes define the macros minidump_generator.h tests to leave out its
	# PowerPC support, which the SDK has no headers for
	for source in "${breakpad_client_sources[@]}"; do
		clang++ -arch "${ARCH}" -O2 -std=c++20 -Ibreakpad-src/src \
			-include AvailabilityMacros.h -include TargetConditionals.h \
			-Wno-deprecated-declarations \
			-c "breakpad-src/src/${source}" -o "breakpad-build/obj/$(basename "${source}").o"
	done
	IN_PROGRESS_DIR="${DEPS_DIR}/breakpad"
	mkdir -p breakpad/bin breakpad/lib breakpad/include/breakpad
	ar rcs breakpad/lib/libbreakpad_client.a breakpad-build/obj/*.o

	xcodebuild -quiet -project breakpad-src/src/tools/mac/dump_syms/dump_syms.xcodeproj \
		-configuration Release -arch "${ARCH}" SYMROOT="${DEPS_DIR}/breakpad-build/dump_syms" \
		MACOSX_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET}"
	cp breakpad-build/dump_syms/Release/dump_syms breakpad/bin/
	(
		cd breakpad-build
		../breakpad-src/configure --disable-dependency-tracking
		make --jobs "${JOBS}" src/processor/minidump_stackwalk
	)
	cp breakpad-build/src/processor/minidump_stackwalk breakpad/bin/

	# The headers, in the folders the sources include them by
	(cd breakpad-src/src && find client common google_breakpad -name '*.h' -print0 | cpio -0pdm "${DEPS_DIR}/breakpad/include/breakpad" 2> /dev/null)
	cp breakpad-src/LICENSE breakpad/LICENSE
	rm -rf breakpad-src breakpad-build
	IN_PROGRESS_DIR=""
fi

# Syphon, the shared texture transport, at a commit of its main branch, since the last tagged
# release has no Metal server. Built as a static library with every Objective-C class,
# protocol, and category renamed, so a host process that loads a Syphon of its own never
# holds two classes of one name.
if [[ ! -d syphon ]]; then
	download "https://github.com/Syphon/Syphon-Framework/archive/${SYPHON_COMMIT}.tar.gz" syphon.tar.gz
	mkdir -p syphon-src syphon-build
	tar -xzf syphon.tar.gz -C syphon-src --strip-components=1
	rm syphon.tar.gz
	# The Metal server loads its shader from the framework bundle's compiled library, which a
	# static build has none of
	patch -d syphon-src -p1 < "${ROOT_DIR}/tools/patches/syphon-metal-shader-from-source.patch"
	# The OpenGL client could drop the news of a new surface that came while it looked up the
	# old one, and then gave an empty frame for as long as it was linked
	patch -d syphon-src -p1 < "${ROOT_DIR}/tools/patches/syphon-opengl-client-frame-order.patch"

	IN_PROGRESS_DIR="${DEPS_DIR}/syphon"
	mkdir -p syphon/lib syphon/include/Syphon
	cp syphon-src/*.h syphon/include/Syphon/

	# The renames, forced into every Syphon source here and included ahead of the Syphon
	# headers by the code that uses them. The two method names are those of the categories
	# Syphon adds to Foundation classes.
	syphon_prefix_header="${DEPS_DIR}/syphon/include/SyphonClassPrefix.h"
	{
		echo "#pragma once"
		grep -h -o '^@implementation [A-Za-z_]*' syphon-src/*.m | awk '{print $2}' | grep '^Syphon' | sort -u \
			| sed 's/.*/#define & Mikan&/'
		grep -h -o '^@protocol [A-Za-z_]*' syphon-src/*.h | awk '{print $2}' | sort -u \
			| sed 's/.*/#define & Mikan&/'
		grep -h -o '^@implementation [A-Za-z_]* *([A-Za-z_]*)' syphon-src/*.m | sed 's/.*(\(.*\))/\1/' | sort -u \
			| sed 's/.*/#define & Mikan&/'
		echo "#define pimpedVersionForSyphon MikanPimpedVersionForSyphon"
		echo "#define indexOfDescriptionForSyphonServerUUID MikanIndexOfDescriptionForSyphonServerUUID"
	} > "${syphon_prefix_header}"

	syphon_flags=(-arch "${ARCH}" -O2 -fvisibility=hidden -DSYPHON_CORE_SHARE -DGL_SILENCE_DEPRECATION
		-Wno-deprecated-declarations -include "${syphon_prefix_header}" -Isyphon-src -Isyphon/include)
	for source in syphon-src/*.m; do
		clang "${syphon_flags[@]}" -fobjc-arc -fobjc-weak -include syphon-src/Syphon_Prefix.pch \
			-c "${source}" -o "syphon-build/$(basename "${source}").o"
	done
	for source in syphon-src/*.c; do
		clang "${syphon_flags[@]}" -std=gnu99 -c "${source}" -o "syphon-build/$(basename "${source}").o"
	done
	ar rcs syphon/lib/libSyphon.a syphon-build/*.o

	cp syphon-src/License.txt syphon/LICENSE
	rm -rf syphon-src syphon-build
	IN_PROGRESS_DIR=""
fi

# OpenSSL, as static libraries, for the libdatachannel the remote client plugin is built with.
# macOS has no OpenSSL of its own. Only the libraries are built, and the folder OpenSSL would
# read certificates from is one no machine has, so nothing a machine happens to hold there is
# ever trusted.
if [[ ! -d openssl ]]; then
	download "https://github.com/openssl/openssl/releases/download/openssl-${OPENSSL_VERSION}/openssl-${OPENSSL_VERSION}.tar.gz" openssl.tar.gz
	echo "${OPENSSL_SHA256}  openssl.tar.gz" | shasum -a 256 --check
	mkdir -p openssl-src
	tar -xzf openssl.tar.gz -C openssl-src --strip-components=1
	rm openssl.tar.gz

	IN_PROGRESS_DIR="${DEPS_DIR}/openssl"
	(
		cd openssl-src
		./Configure "darwin64-${ARCH}-cc" no-shared no-tests no-apps no-docs \
			"-mmacosx-version-min=${MACOSX_DEPLOYMENT_TARGET}" \
			--prefix="${DEPS_DIR}/openssl" --openssldir=/nonexistent/mikan-openssl > /dev/null
		make -j"${JOBS}" > /dev/null
		make install_sw > /dev/null
	)
	cp openssl-src/LICENSE.txt openssl/LICENSE
	rm -rf openssl-src
	IN_PROGRESS_DIR=""
fi

# ONNX Runtime, the release archive for Apple silicon, which carries the CoreML provider
if [[ ! -d onnxruntime ]]; then
	download "https://github.com/microsoft/onnxruntime/releases/download/v${ONNXRUNTIME_VERSION}/onnxruntime-osx-arm64-${ONNXRUNTIME_VERSION}.tgz" onnxruntime.tgz
	echo "${ONNXRUNTIME_SHA256}  onnxruntime.tgz" | shasum -a 256 --check
	IN_PROGRESS_DIR="${DEPS_DIR}/onnxruntime"
	mkdir -p onnxruntime
	tar -xzf onnxruntime.tgz -C onnxruntime --strip-components=1
	rm onnxruntime.tgz
	IN_PROGRESS_DIR=""
fi

# GStreamer, from the project's own macOS packages at the version the Windows setup installs.
# Nothing is installed: the two packages are unpacked, and the plugins, libraries and headers
# Mikan uses are copied out for this architecture. A package holds component packages, each
# with a part of one prefix as its payload.
if [[ ! -d gstreamer ]]; then
	gstreamer_url="https://gstreamer.freedesktop.org/data/pkg/osx/${GSTREAMER_VERSION}"
	download "${gstreamer_url}/gstreamer-1.0-${GSTREAMER_VERSION}-universal.pkg" gstreamer-runtime.pkg
	download "${gstreamer_url}/gstreamer-1.0-devel-${GSTREAMER_VERSION}-universal.pkg" gstreamer-devel.pkg
	echo "${GSTREAMER_RUNTIME_SHA256}  gstreamer-runtime.pkg" | shasum -a 256 --check
	echo "${GSTREAMER_DEVEL_SHA256}  gstreamer-devel.pkg" | shasum -a 256 --check

	rm -rf gstreamer-pkg
	mkdir gstreamer-pkg
	pkgutil --expand-full gstreamer-runtime.pkg gstreamer-pkg/runtime
	pkgutil --expand-full gstreamer-devel.pkg gstreamer-pkg/devel
	rm gstreamer-runtime.pkg gstreamer-devel.pkg
	for payload in gstreamer-pkg/runtime/*.pkg/Payload gstreamer-pkg/devel/*.pkg/Payload; do
		for folder in bin include lib libexec share; do
			if [[ -d "${payload}/${folder}" ]]; then
				ditto "${payload}/${folder}" "gstreamer-pkg/root/${folder}"
			fi
		done
	done

	IN_PROGRESS_DIR="${DEPS_DIR}/gstreamer"
	python3 "${ROOT_DIR}/tools/macos_extract_gstreamer.py" gstreamer-pkg/root "${DEPS_DIR}/gstreamer" --arch "${ARCH}"
	rm -rf gstreamer-pkg
	IN_PROGRESS_DIR=""
fi

# CEF (Chromium Embedded Framework), the build the other two platforms fetch
if [[ ! -d cef ]]; then
	cef_url_version="${CEF_VERSION//+/%2B}"
	download "https://cef-builds.spotifycdn.com/cef_binary_${cef_url_version}_macosarm64.tar.bz2" cef_binary_macosarm64.tar.bz2
	IN_PROGRESS_DIR="${DEPS_DIR}/cef"
	mkdir -p cef
	tar -xjf cef_binary_macosarm64.tar.bz2 -C cef
	rm cef_binary_macosarm64.tar.bz2
	IN_PROGRESS_DIR=""
fi

echo "Done. Dependencies are in ${DEPS_DIR}"
