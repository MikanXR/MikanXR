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
#   ./InitialSetup.sh --cuda     also fetch the NVIDIA libraries ONNX Runtime's CUDA provider
#                                loads, about 1.8 GB of downloads. Without them inference runs
#                                on the CPU.
#   ./InitialSetup.sh --clean    remove build/ and deps/ first, as the Windows script does
#
# Each dependency is skipped when its folder already exists, so a rerun after a failed
# step picks up where it stopped. Baseline: Ubuntu 24.04 with its system GCC.

set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DEPS_DIR="${ROOT_DIR}/deps"
JOBS="$(nproc)"

OPENCV_VERSION="4.10.0"
FFMPEG_VERSION="7.1.1"
EASY_PROFILER_VERSION="2.1.0"
ONNXRUNTIME_VERSION="1.20.1"
# The CUDA and cuDNN releases the ONNX Runtime above was built against: CUDA 12 and cuDNN 9.
# Each archive is named by its own component version within that CUDA release.
CUDA_REDIST_URL="https://developer.download.nvidia.com/compute/cuda/redist"
CUDNN_REDIST_URL="https://developer.download.nvidia.com/compute/cudnn/redist"
CUDA_RUNTIME_ARCHIVES=(
	"${CUDA_REDIST_URL}/cuda_cudart/linux-x86_64/cuda_cudart-linux-x86_64-12.4.127-archive.tar.xz"
	"${CUDA_REDIST_URL}/cuda_nvrtc/linux-x86_64/cuda_nvrtc-linux-x86_64-12.4.127-archive.tar.xz"
	"${CUDA_REDIST_URL}/libcublas/linux-x86_64/libcublas-linux-x86_64-12.4.5.8-archive.tar.xz"
	"${CUDA_REDIST_URL}/libcufft/linux-x86_64/libcufft-linux-x86_64-11.2.1.3-archive.tar.xz"
	"${CUDA_REDIST_URL}/libcurand/linux-x86_64/libcurand-linux-x86_64-10.3.5.147-archive.tar.xz"
	"${CUDNN_REDIST_URL}/cudnn/linux-x86_64/cudnn-linux-x86_64-9.5.1.17_cuda12-archive.tar.xz"
)
# The CUDA release whose driver API headers MikanARKitVideo's hardware decode tier compiles
# against. It calls a form of cuCtxCreate that arrived in CUDA 13, the same minimum the
# Windows build asks of an installed Toolkit.
CUDA_HEADERS_ARCHIVE="${CUDA_REDIST_URL}/cuda_cudart/linux-x86_64/cuda_cudart-linux-x86_64-13.0.48-archive.tar.xz"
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
	build-essential cmake ninja-build ccache pkg-config git curl unzip nasm
	pipx python3-venv dotnet-sdk-10.0
	libsdl2-dev libsdl2-image-dev libsdl2-ttf-dev
	libgl-dev libegl-dev
	libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev
	libhpdf-dev liblua5.4-dev libavahi-client-dev
	libpipewire-0.3-dev libgbm-dev libdrm-dev
	libcurl4-openssl-dev libssl-dev
	libclang-18-dev
	libgtk-3-dev libnss3-dev libasound2-dev
	libgbm1 libdrm2 libxss1 libxkbcommon0
	libjpeg-dev libpng-dev libtiff-dev zlib1g-dev
	libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev libgstreamer-plugins-bad1.0-dev
)

DO_APT=0
DO_CUDA=0
DO_CLEAN=0
DO_DEPS=1
for arg in "$@"; do
	case "${arg}" in
		--apt) DO_APT=1 ;;
		--cuda) DO_CUDA=1 ;;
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

# FFmpeg, built from source: OpenCV reads and writes movie files through it, and a release
# ships it, since the Steam Linux Runtime carries none. A distro's FFmpeg links several dozen
# codec libraries, some under the GPL. This build has only the containers and codecs the
# editor uses and no external library, which keeps it under the LGPL: no --enable-gpl and no
# --enable-nonfree. The subfile protocol reads a movie in place inside a capture archive.
# --enable-rpath gives each library a run path, which the install step then points at the
# install tree.
if [[ ! -d ffmpeg ]]; then
	download "https://ffmpeg.org/releases/ffmpeg-${FFMPEG_VERSION}.tar.xz" ffmpeg.tar.xz
	mkdir -p ffmpeg-src
	tar -xJf ffmpeg.tar.xz -C ffmpeg-src --strip-components=1
	rm ffmpeg.tar.xz
	(
		cd ffmpeg-src
		./configure \
			--prefix="${DEPS_DIR}/ffmpeg" \
			--enable-shared --disable-static --enable-rpath \
			--disable-programs --disable-doc --disable-autodetect \
			--disable-avdevice --disable-avfilter --disable-swresample --disable-network \
			--disable-everything \
			--enable-protocol=file,subfile \
			--enable-demuxer=mov,avi,matroska \
			--enable-muxer=mp4,mov,avi,matroska \
			--enable-decoder=h264,hevc,mpeg4,mjpeg,rawvideo \
			--enable-encoder=mpeg4,mjpeg,rawvideo \
			--enable-parser=h264,hevc,mpeg4video,mjpeg \
			--enable-bsf=h264_mp4toannexb,hevc_mp4toannexb
		make -j "${JOBS}"
		# The pkg-config files name the prefix, so the install goes straight to its final
		# folder, and a failed one is removed so that a rerun does not take it for finished
		make install || { rm -rf "${DEPS_DIR}/ffmpeg"; exit 1; }
	)
	rm -rf ffmpeg-src
	# An OpenCV from before this step links the distro's FFmpeg
	rm -rf opencv
fi

# OpenCV, built from source: the code needs 4.7 or later for objdetect's ArUco detector,
# and Ubuntu 24.04 packages 4.6. BUILD_LIST names the modules the editor includes, plus
# the two calib3d depends on. It finds the FFmpeg above through pkg-config, and its video
# module carries that folder as a run path beside its own. The capture and image formats
# the editor never opens are named off, since OpenCV otherwise links whichever of their
# libraries the machine happens to have.
if [[ ! -d opencv ]]; then
	download "https://github.com/opencv/opencv/archive/refs/tags/${OPENCV_VERSION}.tar.gz" opencv.tar.gz
	mkdir -p opencv-src
	tar -xzf opencv.tar.gz -C opencv-src --strip-components=1
	rm opencv.tar.gz
	PKG_CONFIG_PATH="${DEPS_DIR}/ffmpeg/lib/pkgconfig" cmake -S opencv-src -B opencv-build -G Ninja \
		-DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_INSTALL_PREFIX="${DEPS_DIR}/opencv" \
		-DBUILD_LIST=core,imgproc,imgcodecs,calib3d,features2d,flann,objdetect,video,videoio,dnn \
		-DBUILD_SHARED_LIBS=ON \
		-DBUILD_TESTS=OFF -DBUILD_PERF_TESTS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_opencv_apps=OFF \
		-DBUILD_JAVA=OFF -DBUILD_opencv_python3=OFF -DBUILD_opencv_python2=OFF \
		-DWITH_FFMPEG=ON -DWITH_GSTREAMER=OFF -DWITH_GTK=OFF -DWITH_QT=OFF \
		-DWITH_OPENCL=ON -DWITH_CUDA=OFF -DWITH_IPP=OFF -DWITH_ITT=OFF \
		-DWITH_1394=OFF -DWITH_OPENEXR=OFF -DWITH_V4L=OFF \
		-DCMAKE_SHARED_LINKER_FLAGS="-Wl,-rpath,${DEPS_DIR}/ffmpeg/lib"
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
# holding the headers and a native library per platform. This is the GPU package, which
# is the CPU package plus the CUDA provider library. A folder from before the provider
# was fetched is replaced.
ONNXRUNTIME_LIB_DIR="onnxruntime/runtimes/linux-x64/native"
if [[ ! -f "${ONNXRUNTIME_LIB_DIR}/libonnxruntime_providers_cuda.so" ]]; then
	rm -rf onnxruntime
	download "https://api.nuget.org/v3-flatcontainer/microsoft.ml.onnxruntime.gpu.linux/${ONNXRUNTIME_VERSION}/microsoft.ml.onnxruntime.gpu.linux.${ONNXRUNTIME_VERSION}.nupkg" onnxruntime.nupkg
	mkdir -p onnxruntime/build/native
	unzip -q onnxruntime.nupkg 'buildTransitive/native/include/*' 'runtimes/linux-x64/native/*' -d onnxruntime
	rm onnxruntime.nupkg
	# This package keeps its headers one folder over from where the Windows one does
	mv onnxruntime/buildTransitive/native/include onnxruntime/build/native/include
	rm -rf onnxruntime/buildTransitive
	# The TensorRT provider is not used
	rm "${ONNXRUNTIME_LIB_DIR}/libonnxruntime_providers_tensorrt.so"
	# The package names the library by its bare name, and the loader asks for its soname
	ln -s libonnxruntime.so "${ONNXRUNTIME_LIB_DIR}/libonnxruntime.so.1"
fi

# The NVIDIA libraries the CUDA provider loads, from NVIDIA's redistributable archives,
# beside the provider library, which is where the session looks for them. Only the
# libraries are kept, under the names the loader asks for, with each archive's license.
if [[ "${DO_CUDA}" -eq 1 && ! -f "${ONNXRUNTIME_LIB_DIR}/libcudnn.so.9" ]]; then
	mkdir -p cuda-runtime-src onnxruntime/nvidia-licenses
	for archive_url in "${CUDA_RUNTIME_ARCHIVES[@]}"; do
		archive_name="$(basename "${archive_url}" .tar.xz)"
		download "${archive_url}" cuda-runtime.tar.xz
		tar -xJf cuda-runtime.tar.xz -C cuda-runtime-src --wildcards '*/lib/*.so*' '*/LICENSE'
		rm cuda-runtime.tar.xz
		cp "cuda-runtime-src/${archive_name}/LICENSE" "onnxruntime/nvidia-licenses/${archive_name}.txt"
	done
	# The unversioned names are for linking, which nothing here does
	find cuda-runtime-src -name '*.so' -delete
	find cuda-runtime-src -path '*/stubs/*' -delete
	mv cuda-runtime-src/*/lib/*.so.* "${ONNXRUNTIME_LIB_DIR}/"
	rm -rf cuda-runtime-src
fi

# The CUDA driver API headers, from NVIDIA's redistributable archive of the CUDA runtime.
# Only the headers are kept: the driver library itself comes with the NVIDIA driver, and
# the plugin opens it at run time.
if [[ ! -d cuda-headers ]]; then
	download "${CUDA_HEADERS_ARCHIVE}" cuda-headers.tar.xz
	mkdir -p cuda-headers
	tar -xJf cuda-headers.tar.xz -C cuda-headers --strip-components=1 --wildcards '*/include/*' '*/LICENSE'
	rm cuda-headers.tar.xz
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
