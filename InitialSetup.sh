#!/usr/bin/env bash
#
# Linux counterpart of InitialSetup_x64.bat: fetches the dependencies the build reads
# out of deps/, and builds the ones no distro package or upstream binary covers.
#
#   ./InitialSetup.sh            fetch and build whatever is missing under deps/
#   ./InitialSetup.sh --apt      also install the distro packages first (uses sudo)
#   ./InitialSetup.sh --apt --skip-deps
#                                install the distro packages and leave deps/ alone, for a
#                                machine that restores deps/ from a cache
#   ./InitialSetup.sh --clean    remove build/ and deps/ first, as the Windows script does
#
# Each dependency is skipped when its folder already exists, so a rerun after a failed
# step picks up where it stopped. Baseline: Ubuntu 24.04 with its system GCC.

set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DEPS_DIR="${ROOT_DIR}/deps"
JOBS="$(nproc)"

OPENCV_VERSION="4.10.0"
EASY_PROFILER_VERSION="2.1.0"
ONNXRUNTIME_VERSION="1.20.1"
BREAKPAD_VERSION="v2026.07.24"
# The linux-syscall-support commit that Breakpad release's DEPS file names
BREAKPAD_LSS_COMMIT="29164a80da4d41134950d76d55199ea33fbb9613"
# The same CEF build InitialSetup_x64.bat fetches for Windows
CEF_VERSION="145.0.27+g4ddda2e+chromium-145.0.7632.117"
# The same DirectX Shader Compiler release InitialSetup_x64.bat fetches for Windows
DXC_RELEASE_TAG="v1.9.2607"
DXC_RELEASE_DATE="2026_07_29"

# The packages the build links against or needs to run its tools. Kept in step with the
# Linux job in .github/workflows/build-and-test.yml.
APT_PACKAGES=(
	build-essential cmake ninja-build ccache pkg-config git curl unzip
	pipx python3-venv
	libsdl2-dev libsdl2-image-dev libsdl2-ttf-dev
	libgl-dev libegl-dev
	libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev
	libhpdf-dev liblua5.4-dev libavahi-client-dev
	libpipewire-0.3-dev libgbm-dev libdrm-dev
	libcurl4-openssl-dev libssl-dev
	libclang-18-dev
	libgtk-3-dev libnss3-dev libasound2-dev
	libgbm1 libdrm2 libxss1 libxkbcommon0
	libavcodec-dev libavformat-dev libswscale-dev
	libjpeg-dev libpng-dev libtiff-dev zlib1g-dev
	libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev
)

DO_APT=0
DO_CLEAN=0
DO_DEPS=1
for arg in "$@"; do
	case "${arg}" in
		--apt) DO_APT=1 ;;
		--clean) DO_CLEAN=1 ;;
		--skip-deps) DO_DEPS=0 ;;
		*)
			echo "Unknown argument: ${arg}" >&2
			exit 2
			;;
	esac
done

if [[ "${DO_APT}" -eq 1 ]]; then
	echo "Installing distro packages..."
	# Retried, since one mirror answering 503 for one package otherwise fails the whole install
	sudo apt-get -o Acquire::Retries=5 update
	sudo apt-get -o Acquire::Retries=5 install -y "${APT_PACKAGES[@]}"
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

# OpenCV, built from source: the code needs 4.7 or later for objdetect's ArUco detector,
# and Ubuntu 24.04 packages 4.6. BUILD_LIST names the modules the editor includes, plus
# the two calib3d depends on.
if [[ ! -d opencv ]]; then
	download "https://github.com/opencv/opencv/archive/refs/tags/${OPENCV_VERSION}.tar.gz" opencv.tar.gz
	mkdir -p opencv-src
	tar -xzf opencv.tar.gz -C opencv-src --strip-components=1
	rm opencv.tar.gz
	cmake -S opencv-src -B opencv-build -G Ninja \
		-DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_INSTALL_PREFIX="${DEPS_DIR}/opencv" \
		-DBUILD_LIST=core,imgproc,imgcodecs,calib3d,features2d,flann,objdetect,video,videoio,dnn \
		-DBUILD_SHARED_LIBS=ON \
		-DBUILD_TESTS=OFF -DBUILD_PERF_TESTS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_opencv_apps=OFF \
		-DBUILD_JAVA=OFF -DBUILD_opencv_python3=OFF -DBUILD_opencv_python2=OFF \
		-DWITH_FFMPEG=ON -DWITH_GSTREAMER=OFF -DWITH_GTK=OFF -DWITH_QT=OFF \
		-DWITH_OPENCL=ON -DWITH_CUDA=OFF -DWITH_IPP=OFF -DWITH_ITT=OFF
	cmake --build opencv-build --parallel "${JOBS}"
	cmake --install opencv-build
	rm -rf opencv-src opencv-build
fi

# easy_profiler, built from source: no distro packages it.
if [[ ! -d easy_profiler ]]; then
	download "https://github.com/yse/easy_profiler/archive/refs/tags/v${EASY_PROFILER_VERSION}.tar.gz" easy_profiler.tar.gz
	mkdir -p easy_profiler-src
	tar -xzf easy_profiler.tar.gz -C easy_profiler-src --strip-components=1
	rm easy_profiler.tar.gz
	cmake -S easy_profiler-src -B easy_profiler-build -G Ninja \
		-DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_INSTALL_PREFIX="${DEPS_DIR}/easy_profiler" \
		-DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
		-DEASY_PROFILER_NO_GUI=ON -DEASY_PROFILER_NO_SAMPLES=ON
	cmake --build easy_profiler-build --parallel "${JOBS}"
	cmake --install easy_profiler-build
	rm -rf easy_profiler-src easy_profiler-build
fi

# Breakpad, built from source: no distro packages it. The client library writes the crash
# minidumps, dump_syms turns a binary's debug info into a symbol file, and
# minidump_stackwalk reads a dump against those files. Breakpad's own build expects its
# one dependency, linux-syscall-support, inside its source tree.
if [[ ! -d breakpad ]]; then
	download "https://github.com/google/breakpad/archive/refs/tags/${BREAKPAD_VERSION}.tar.gz" breakpad.tar.gz
	download "https://chromium.googlesource.com/linux-syscall-support/+archive/${BREAKPAD_LSS_COMMIT}.tar.gz" lss.tar.gz
	mkdir -p breakpad-src breakpad-build
	tar -xzf breakpad.tar.gz -C breakpad-src --strip-components=1
	mkdir -p breakpad-src/src/third_party/lss
	tar -xzf lss.tar.gz -C breakpad-src/src/third_party/lss
	rm breakpad.tar.gz lss.tar.gz
	(
		cd breakpad-build
		../breakpad-src/configure --prefix="${DEPS_DIR}/breakpad-install" --disable-dependency-tracking
		make --jobs "${JOBS}"
		make install
	)
	# The install holds every Breakpad tool and the processor library, built with debug
	# info. The build uses the client library, its headers, and two of the tools.
	mkdir -p breakpad/bin breakpad/lib
	mv breakpad-install/include breakpad/include
	mv breakpad-install/lib/libbreakpad_client.a breakpad/lib/
	mv breakpad-install/bin/dump_syms breakpad-install/bin/minidump_stackwalk breakpad/bin/
	cp breakpad-src/LICENSE breakpad/LICENSE
	strip --strip-unneeded breakpad/bin/dump_syms breakpad/bin/minidump_stackwalk
	strip --strip-debug breakpad/lib/libbreakpad_client.a
	rm -rf breakpad-src breakpad-build breakpad-install
fi

# ONNX Runtime, from the same NuGet feed the Windows script uses. A .nupkg is a zip
# holding the headers and a native library per platform. This is the CPU package.
if [[ ! -d onnxruntime ]]; then
	download "https://api.nuget.org/v3-flatcontainer/microsoft.ml.onnxruntime/${ONNXRUNTIME_VERSION}/microsoft.ml.onnxruntime.${ONNXRUNTIME_VERSION}.nupkg" onnxruntime.nupkg
	mkdir -p onnxruntime
	unzip -q onnxruntime.nupkg 'build/native/include/*' 'runtimes/linux-x64/native/*' -d onnxruntime
	rm onnxruntime.nupkg
	# The package names the library by its bare name, and the loader asks for its soname
	ln -s libonnxruntime.so onnxruntime/runtimes/linux-x64/native/libonnxruntime.so.1
fi

# CEF (Chromium Embedded Framework)
if [[ ! -d cef ]]; then
	cef_url_version="${CEF_VERSION//+/%2B}"
	download "https://cef-builds.spotifycdn.com/cef_binary_${cef_url_version}_linux64.tar.bz2" cef_binary_linux64.tar.bz2
	mkdir -p cef
	tar -xjf cef_binary_linux64.tar.bz2 -C cef
	rm cef_binary_linux64.tar.bz2
	# libcef.so ships with its symbol tables, well over a gigabyte per configuration. Nothing
	# here debugs into Chromium, and CEF publishes its symbols as a separate download.
	strip --strip-unneeded cef/*/Release/libcef.so cef/*/Debug/libcef.so
fi

# DirectX Shader Compiler, the same release InitialSetup_x64.bat fetches for Windows. The
# Vulkan path of MikanClientTestCPP compiles its HLSL to SPIR-V with it.
if [[ ! -d dxc ]]; then
	download "https://github.com/microsoft/DirectXShaderCompiler/releases/download/${DXC_RELEASE_TAG}/linux_dxc_${DXC_RELEASE_DATE}.x86_x64.tar.gz" dxc.tar.gz
	mkdir -p dxc
	# The archive is a whole LLVM build tree, well over a gigabyte unpacked. The compiler and
	# the two libraries it loads are all the build runs.
	tar -xzf dxc.tar.gz -C dxc --strip-components=1 --wildcards \
		'*/bin/dxc' '*/lib/libdxcompiler.so*' '*/lib/libdxil.so*' '*/LICEN*'
	rm dxc.tar.gz
	strip --strip-unneeded dxc/bin/dxc dxc/lib/*.so
fi

echo "Done. Dependencies are in ${DEPS_DIR}"
