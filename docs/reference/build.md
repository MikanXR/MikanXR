<!--
SPDX-AI-Disclosure: ai-generated
SPDX-AI-Provider: Anthropic
-->

# Build System

How MikanXR is configured and built: toolchain, dependency setup, CMake targets, the CI configuration, and build gotchas. Directory context is in [layout.md](./layout.md); a copy-paste command cheat sheet is in [commands.md](./commands.md).

---

## Toolchain

- Windows (Win10/11) is the shipping platform and the only one with every plugin. Linux builds and installs `MikanCmd` and `Mikan`, and passes both test suites, with several features reporting unavailable. See [Linux](#linux) below. macOS on arm64 builds `MikanCmd`, `Mikan`, and `unit_test_suite_cpp` and passes both suites, and does not start the editor yet. See [macOS](#macos) below.

- MSVC via Visual Studio 2022 or 2026. CMake minimum 3.15 (`cmake_minimum_required` in the root `CMakeLists.txt`), but the `Visual Studio 18 2026` generator needs CMake 4.2 or newer.

- C++20 (`CMAKE_CXX_STANDARD 20` in `cmake/Environment.cmake`), `/W4` with a suppression list, `/MP`, `NOMINMAX` and `_CRT_SECURE_NO_WARNINGS` defined globally.

- Project version is parsed out of `src/Editor/AppCore/Version.h` by `cmake/Version.cmake` (`MIKAN_RELEASE_VERSION_*` defines) into `MIKAN_VERSION_STRING`.

---

## First-time setup

Setup is two scripts with a clean split. `tools/SetupDevEnvironment.bat` makes every machine-wide install and is safe to rerun, while `InitialSetup_x64.bat` only downloads into the repo's `deps/` folder. The first installs whichever of Git, CMake, Node.js LTS, and Python 3.12 winget does not already list. It compares winget's exit codes exactly, since winget fails with negative codes that `if errorlevel 1` does not catch. It never installs Visual Studio: with no 2022 or newer instance it stops and names the workloads to install. For every 2022 or newer instance lacking the C++ toolset, the C# compiler, or the .NET Framework 4.7.2 targeting pack (the C# bindings and test app target `v4.7.2`), it adds the desktop C++ and .NET workloads through the Visual Studio Installer's `modify` command, using the Build Tools workload ids for a Build Tools instance. Last, it creates a repo-local Python environment at `.venv` and installs the pinned `tools/requirements.txt` into it, creating the environment through the `py` launcher rather than `python`, which on a fresh machine can resolve to the Microsoft Store alias. The `LocalizationSync`/`LocalizationCheck` targets, `SyncLocalizationFiles.bat`, and `UpdateAIUsageStage.bat` prefer the `.venv` interpreter when it exists. CI installs the same `tools/requirements.txt` into its own Python.

`InitialSetup_x64.bat` (run from the repo root) deletes any existing `build/` and `deps/` folders, then downloads and unpacks prebuilt dependencies into `deps/` using `tools/7zip/7za.exe`: SDL2 2.30.10, SDL2_image 2.8.8, SDL2_ttf 2.24.0 (the devel zips, which carry the runtime DLLs; SDL2_ttf 2.24 statically links freetype so no separate `libfreetype-6.dll`/`zlib1.dll` ship anymore), OpenCV 4.10.0, GLEW 2.2.0, Spout2 2.007h, libdatachannel 0.25.0 (the official prebuilt Windows x64 package, MPL-2.0, with its TLS library linked inside `datachannel.dll`, unpacked to `deps/libdatachannel/libdatachannel-v0.25.0-windows-x64` whether or not the zip wraps its files in a folder), the Tracy 0.15.0 viewer, libharu 2.4.5, CEF (Chromium 145 binary distribution), ONNX Runtime 1.20.1 (DirectML flavor) and DirectML 1.15.4 (both from NuGet packages), `nuget.exe`, the DirectX Shader Compiler v1.9.2607 release (`dxc_2026_07_29.zip`, unpacked to `deps/dxc`), clang-format 19.1.5 (the `clang-format.exe` out of the PyPI Windows wheel, unpacked to `deps/clang-format`), and Doxygen 1.18.0 (the Windows binary zip from Doxygen's GitHub releases, unpacked to `deps/doxygen`).

The clang-format copy exists because CI checks formatting with 19.1.x and other major versions format differently. VS2022 bundles a 19.x, but VS2026 bundles 22.x, so the pinned copy gives every machine the CI version without a system install. `cmake/RunClangFormat.cmake` is the one place that locates clang-format. It takes the first 19.x among `deps/clang-format`, PATH, the Visual Studio bundled copies (`VC/Tools/Llvm/bin` in 2022, `VC/Tools/Llvm/x64/bin` in 2026), and a standalone LLVM install, and falls back to the first candidate found, with a warning, only when none is 19.x.

The Doxygen copy exists for the same reason. `tools/api_docs.py` reads Doxygen's XML, which shifts between releases, so the API reference targets run 1.18.0 on every machine and in CI. `cmake/ApiDocs.cmake` holds the pinned version and is the one place that locates Doxygen. A Linux machine gets the same release from the `doxygen-1.18.0.linux.bin.tar.gz` asset, unpacked so that `deps/doxygen/bin/doxygen` exists, which is what the `build-linux` job does.

Refureku is not among them. It builds from source as part of the tree, out of the `thirdparty/Refureku` submodule, so it arrives with `git submodule update --init --recursive` rather than through the setup script. See the Refureku section below.

`deps/dxc` exists for one consumer: the Vulkan path of `MikanClientTestCPP` compiles its HLSL to SPIR-V at build time with `dxc -spirv`. The Windows SDK also ships a `dxc.exe`, and its help even lists the `-spirv` options, but that build has no SPIR-V code generator and fails with "SPIR-V CodeGen not available". The harness's CMake therefore looks only under `deps/dxc` and at an explicit `-DDXC_EXECUTABLE=<path>`, and warns and skips the shader step when neither is present, so a tree without `deps/dxc` still configures and builds everything else. The Vulkan headers and volk arrive as `thirdparty/` submodules rather than through the setup script, and nothing in the build links a Vulkan library: volk loads `vulkan-1.dll` at runtime.

The DirectML package ships every architecture at roughly 350MB. The script keeps only `bin/x64-win` and deletes the rest, which matters because CI caches `deps/` keyed on the hash of `InitialSetup_x64.bat`. ONNX Runtime backs the two ML capture tools through the `MikanOnnx` library: the scene lighting estimator ([scene-lighting.md](./scene-lighting.md)) and the depth proxy mesh capture ([depth-proxy-mesh.md](./depth-proxy-mesh.md)).

The model checkpoints those tools consume are not dependencies and `InitialSetup_x64.bat` does not fetch them. They live under a gitignored `models/` at the repo root and are produced by the Python tools in `tools/` (see [commands.md](./commands.md)).

GStreamer installs through `tools/InstallGStreamer.bat`, which `SetupDevEnvironment.bat` calls unless given `-nogstreamer`, and which the release workflow calls on its own. It downloads the runtime and devel MSIs (1.26.10 mingw x86_64) into `%TEMP%\MikanXR-gstreamer` and installs them system-wide via `msiexec`, silently (`/qn`) and under `start /wait`, because a plain `msiexec` call from a batch file in an unattended session returns at once without installing. The per-machine install needs elevation, so from an unelevated shell msiexec runs through PowerShell's `Start-Process -Verb RunAs`, one UAC prompt per MSI. Each install writes a `gstreamer-*-install.log` next to its MSI. An MSI whose product is already installed at that version is skipped, download included: run over an identical install, msiexec switches to maintenance mode, and the secure repair check there rejects the devel package's elevated custom action under `/qn` (error 1730, msiexec exit code 1603).

The CUDA Toolkit follows GStreamer in `SetupDevEnvironment.bat` and is handled much the same way. The 10MB network installer downloads and runs as `-s cudart_<version>`, which fetches only the `include/cuda.h` and `lib/x64/cuda.lib` that `MikanARKitVideo` needs, no nvcc and no driver. `-s` is also how NVIDIA's license is accepted, and the install needs administrator rights. A Toolkit the build can already use, meaning 13.0 or newer at `CUDA_PATH` or the pinned version already in the default install directory, is left alone: installing over a newer one would point `CUDA_PATH` back at the older release for every project on the machine. The installer writes `CUDA_PATH` machine-wide rather than into the shell that ran setup, and configure still finds the new Toolkit through its install-directory fallback. `-nocuda` declines the Toolkit, and `-nogstreamer` implies it, since `MikanARKitVideo` needs both.

Since the script wipes `build/` and `deps/`, rerun project generation afterwards.

The repo's batch files must keep CRLF line endings. `cmd` seeks by byte offset when it resolves `call :label`, and in an LF-only file the second call to a given label fails with "The system cannot find the batch label specified". `.gitattributes` normalizes them on checkout, so the trap is an editor or script that rewrites one with bare newlines.

---

## Linux

The baseline is Ubuntu 24.04 with its system GCC 13, and CI builds nothing else. The build is Ninja only.

- **Setup.** `InitialSetup.sh` is the counterpart of `InitialSetup_x64.bat`. With `--apt` it first installs the distro packages its `APT_PACKAGES` list names, through sudo. It then fills `deps/`, skipping any dependency whose folder already exists, so a rerun resumes after a failed step. `--clean` removes `build/` and `deps/` first, and `--skip-deps` stops after the packages.

- **What comes from where.**
	- From apt: SDL2, SDL2_image, SDL2_ttf, EGL and X11 headers, libharu, libjpeg, Lua 5.4, libcurl, OpenSSL, the Avahi client library, PipeWire, GBM, libdrm, libclang 18, GStreamer with its base and bad plugin libraries, the .NET 10 SDK, nasm, and the libraries CEF loads at run time
	- Built from source into `deps/`: FFmpeg 7.1.1, OpenCV 4.10.0, and Breakpad `v2026.07.24`, of which the client library, its headers, `dump_syms`, and `minidump_stackwalk` are kept
	- Downloaded into `deps/`: ONNX Runtime 1.20.1 (the GPU package for Linux, from the NuGet feed the Windows script uses, with its TensorRT provider library removed), the Linux build of the same CEF version, and the Linux archive of the same DirectX Shader Compiler release, of which only `dxc` and its two libraries are kept

- **FFmpeg is a minimal build of its own.** OpenCV reads and writes movie files through it, and the Steam Linux Runtime carries none. A distro's FFmpeg links several dozen codec libraries, some under the GPL, so `InitialSetup.sh` configures one with `--disable-everything` and enables only what the editor uses:
	- containers: mov and mp4, avi, matroska
	- decoders: H.264, HEVC, MPEG-4, MJPEG, raw video
	- encoders: MPEG-4, MJPEG, raw video
	- protocols: `file` and `subfile`, the second for a movie read in place inside a capture archive

	It links no external library and stays under the LGPL, with neither `--enable-gpl` nor `--enable-nonfree`. It cannot encode H.264. OpenCV finds it through `PKG_CONFIG_PATH` and is built with 1394, OpenEXR, and V4L off, since it otherwise links whichever of their libraries the machine has. A `deps/` from before this step keeps its OpenCV on the distro's FFmpeg until `deps/opencv` is removed and the script rerun, which building FFmpeg does on its own.

- **The CUDA provider's libraries are optional.** `InitialSetup.sh --cuda` downloads NVIDIA's redistributable archives for CUDA 12.4 and cuDNN 9.5, about 1.8 GB, and keeps the shared libraries beside `libonnxruntime.so` in `deps/onnxruntime/runtimes/linux-x64/native`, with each archive's license under `deps/onnxruntime/nvidia-licenses`. That is the CUDA 12 and cuDNN 9 pairing ONNX Runtime 1.20.1 was built against. The archives, with the sha256 each is checked against, are listed in MikanCommon's `nvidia/runtime.txt` and fetched by its `nvidia/fetch-nvidia.sh`. The setup script reads both at the MikanCommon commit `cmake/ThirdParty.cmake` pins, into `deps/nvidia-runtime`, so the libraries are the ones the compiled preload asks for, and a list that changes with a new pin fetches them again. Without them the provider library fails to load and every session runs on the CPU, which is the state the CI jobs build, test, and package. `libonnxruntime_providers_cuda.so` is 694 MB and names no run path, so MikanCommon's `OnnxProviders` loads the NVIDIA libraries itself before it asks for the provider, from the folder `libonnxruntime.so` was loaded from or from an `nvidia` folder beside that folder, the one copy the applications of a package share. The install step copies whatever is in the `deps` folder, so `dist/Linux64` carries the NVIDIA libraries when they were fetched and runs on an NVIDIA card as it is. `OnnxSession` asks `CudaDriverUtils` for the NVIDIA driver's CUDA version before any of that and stays on the CPU below 12.0, since the provider library crashes as it loads on a machine that has the NVIDIA libraries and no driver under them.

- **The CUDA driver API headers** come from NVIDIA's redistributable archive of the CUDA 13.0 runtime, fetched into `deps/cuda-headers` with only its `include` folder kept. `MikanARKitVideo`'s hardware decode tier compiles against them and links nothing from CUDA: it opens the NVIDIA driver's `libcuda.so.1` at run time ([videosources.md](./videosources.md)). The tier also needs `libgstcuda-1.0`, whose headers are in `libgstreamer-plugins-bad1.0-dev`, and the installed plugin then needs that library's runtime package on the machine it runs on.

- **OpenCV is a source build** because the code needs 4.7 or later for `objdetect`'s ArUco detector and Ubuntu 24.04 packages 4.6. Its `BUILD_LIST` names only the modules the editor includes, so a new `opencv2/<module>` include in the editor needs that module added to the list in `InitialSetup.sh`.

- **CEF's `libcef.so` is stripped** by the setup script. It ships with its symbol tables at over a gigabyte per configuration, which is most of what CI would otherwise cache.

- **The OpenGL loader is glad**, vendored under `thirdparty/glad` and built as the shared library `libglad.so`. The distro's GLEW is built for GLX and fails `glewInit` on the EGL contexts the editor makes. The files were generated once with `pipx run --spec glad2==2.0.8 glad --reproducible --api gl:core=4.1 --extensions GL_KHR_debug --out-path thirdparty/glad c`, and nothing regenerates them at build time. A call the renderer adds from a later OpenGL version or another extension needs them regenerated with that added.

- **CEF's runtime files are copied beside `Mikan`** by a post-build step: `libcef.so`, the ANGLE and SwiftShader libraries, the resource packs, `icudtl.dat`, the V8 snapshot, and `locales/`. Chromium reads its data files from the directory `libcef.so` was loaded from and aborts at startup without them, so `Mikan` carries `$ORIGIN` at the front of its build run path to load that copy ahead of the one under `deps/`.

- **Running the editor.** `build/bin/Mikan` is launched from the repo root, since it resolves `resources/` from the working directory, on an X11 session or XWayland.

- **Configuring.** `tools/GenerateProjectFiles_Linux.sh` configures `build/` with Ninja, a Release build type, unity builds on, and both the runtime and library output directories set to `build/bin`. Shared libraries go to the library output directory on Linux, so setting both is what puts the plugin and library `.so` files beside the executables, where the module loader looks. Extra arguments pass through to cmake.

- **Running.** The build tree runs in place. CMake's build RPATH points each binary at `build/bin` and at the `deps/` folders its libraries come from.

- **Installing.** `cmake --install build` fills `dist/Linux64`, one flat folder that runs from wherever it is moved or unpacked, with that folder as the working directory. It needs every target built first (`cmake --build build`). The folder holds:
	- `Mikan` and `MikanCmd`
	- the Mikan libraries and the plugins that built
	- `libglad.so`
	- the libraries the distro does not provide: OpenCV, FFmpeg, ONNX Runtime, Refureku, and OpenVR
	- CEF's runtime files
	- `resources/`
	- `mikan.sh` and `mikancmd.sh`, which change to the folder and start `Mikan` and `MikanCmd`, so the tree starts from anywhere, and `mikan-env.sh`, which both source

- **The remote client plugin links the `deps/` FFmpeg and the distro's OpenSSL.** MikanTap's decoder is libavcodec, which it finds through pkg-config, so the configure puts `deps/ffmpeg/lib/pkgconfig` first on `PKG_CONFIG_PATH` around the MikanTap fetch. A distro's libavcodec is then never linked beside the one OpenCV loads. That FFmpeg has no H.264 encoder, so MikanTap's encoders find none, and the editor only decodes. libdatachannel is fetched and built from source against the distro's OpenSSL as a static library inside the plugin, so `libMikanRemoteClient.so` loads the installed FFmpeg, OpenSSL, and Mikan's own libraries, and the install tree carries no library for it. MikanTap's static libraries are built position independent, since they go into a shared library.

- **Install run paths.** `CMAKE_INSTALL_RPATH` is `$ORIGIN` on Linux, so every installed target looks beside itself. OpenCV's and FFmpeg's libraries are built with the absolute path of their `deps/` folder as their run path, and an install step rewrites it to `$ORIGIN` on the installed copies. In a development build SDL2, Lua, libharu, GStreamer, and the libraries CEF needs still come from the distro's packages.

- **Packaging.** `cmake/LinuxPackage.cmake` adds two targets that archive whatever the last install wrote:
	- `PACKAGE_APP`: `dist/Mikan_<version>_Linux64.tar.gz`, the tree without the CUDA provider library and NVIDIA's libraries
	- `PACKAGE_SYMBOLS`: `dist/Mikan_<version>_Linux64_symbols.tar.gz`

	No archive holds the CUDA provider library or an NVIDIA library, which keeps 2.5 GB that only an NVIDIA card can use out of the download. The tree carries `fetch-nvidia.sh` and `nvidia-runtime.txt` in their place, installed from the MikanCommon the build compiles. Run from the unpacked folder with no arguments, the script downloads ONNX Runtime's GPU package from nuget.org, of which it keeps the provider library, and NVIDIA's archives, of which it keeps the libraries the provider loads, with each archive's license text in `nvidia-licenses/`. It checks every archive against the sha256 in the list, changes no file, and leaves the folder as it was when a download or a check fails. It needs `tar`, `xz`, `unzip`, `sha256sum`, and `curl` or `wget`. Until it has run every model runs on the CPU. In MikanLauncher's package the same list fills one `nvidia` folder beside the application folders, and each application folder holds a link to the provider library there, since ONNX Runtime opens a provider only from beside its own library.

- **What reports unavailable.**
	- Shared textures: `MikanSharedTexture` builds its OpenGL and Vulkan writers on PipeWire where `libpipewire-0.3`, `gbm`, and `libdrm` are found, and `Private/UnavailableTextureWriter.cpp` supplies the Direct3D factories, which return no writer. Without those three packages it supplies all four, and the receiver the editor reads client frames through. The editor's other Spout users (`SpoutTextureSourceComponent`, `SpoutLogRelay`) compile against `Interprocess/SpoutUnavailable/SpoutLibrary.h`, a stand-in whose `GetSpout()` returns no library

- **The Refureku generator** links the system libclang, found under `/usr/lib/llvm-18/lib`, or `llvm-19` in the release container. The settings files name `msvc` as the compiler, which the generator can only query on Windows, so `cmake/ThirdParty.cmake` passes it GCC's implicit include directories through `--native-include-dir`. The generator logs one `msvc doesn't exist` error per run and carries on.

---

### The release build

A development build links the distro's libraries and runs on that distro. A release build has to run inside Steam Linux Runtime 4.0 on any distro, so it is made in that runtime's SDK and carries what the runtime lacks.

- **The container.** `tools/steamrt` is the `MikanXR/MikanSteamRT` submodule, the container tooling MikanTrack and MikanLauncher build through as well, so the apps of the Steam package link against one runtime build. Its `Dockerfile` pins Valve's steamrt4 SDK image (Debian 13, GCC 14.2, glibc 2.41) by build number. `tools/steamrt-project/provision.sh` is this repository's addition to it: the development packages `InitialSetup.sh` names, patchelf, Debian's GStreamer plugin packages, and the .NET SDK from Microsoft's install script, since Debian packages none. `tools/steamrt-project/config.sh` names the image and the folders the container keeps for itself. It needs podman.

- **`tools/steamrt/run.sh <command>`** builds the image when the pin or `provision.sh` changed and runs the command inside with the checkout mounted at its own path. The container's `build/`, `deps/`, `dist/`, and home folder are folders under `build-steamrt/` on the host, mounted over the checkout's own, so every script runs unchanged inside and the host's trees are untouched. `MIKAN_STEAMRT_PODMAN_ARGS` adds arguments to `podman run`, such as a memory limit.

- **`-DMIKAN_BUNDLE_RUNTIME=ON`** (`cmake/LinuxRuntimeBundle.cmake`) copies the libraries the runtime lacks into the install tree, from two explicit lists. Nothing is bundled without being named.
	- libraries, beside the executables: libharu, Lua, SDL2_ttf, CEF's two accessibility libraries, GStreamer's core and support libraries, and OpenH264
	- GStreamer plugins, in `gstreamer-1.0/`: the fifteen whose elements the video sources and the RTP sender name, or that `decodebin` needs to get from an RTSP or RTMP address to them, with `gst-plugin-scanner`

	A distro's libraries carry no run path, so patchelf gives each bundled library `$ORIGIN` and each plugin `$ORIGIN/..`. `mikan-env.sh` points GStreamer at the plugin folder and at a registry cache of its own where that folder exists. GStreamer's FFmpeg plugin is left out, since it would bring the distro's FFmpeg back, so `openh264dec` is the one software H.264 decoder.

- **The Platform check.** The SDK image has more than a player's machine does. `MIKAN_STEAMRT_IMAGE=platform tools/steamrt/run.sh tools/steamrt/check_platform.sh` runs inside the runtime's Platform image, resolves every binary of the installed tree, and fails on a library that is not found or is found in the checkout outside the tree. A library missing from the bundle lists fails here. NVIDIA's libraries are skipped, since they depend on the driver's own.

- **What the runtime provides.** Of the 62 libraries the tree takes from outside itself, 46 are in the Platform image, among them SDL2, PipeWire, GBM, EGL, libdrm, Avahi, NSS, CUPS, ATK, libcurl, and OpenSSL. GStreamer is absent entirely.

- **Running it in the runtime.** `~/.steam/debian-installation/steamapps/common/SteamLinuxRuntime_4/run -- <tree>/mikan.sh` starts the tree inside the installed runtime the way the Steam client would, without a library entry. From inside, the editor reaches SteamVR, which runs in the sniper runtime, and a client on the host shares DMA-BUFs with it through PipeWire.

- **The CEF sandbox stays off.** `App.cpp` sets `no_sandbox` on Linux. Chromium's sandbox needs a setuid `chrome-sandbox`, which a Steam depot cannot install, or unprivileged user namespaces, which are not dependable inside the runtime's own container.

## macOS

The baseline is arm64 on macOS 14 or newer, built with Xcode's Apple clang. The build is Ninja only. `MikanCmd`, `Mikan`, and `unit_test_suite_cpp` build, and both test suites pass. `Mikan` builds as the application bundle `Mikan.app` and runs on Apple's OpenGL 4.1 core profile, on a Retina display included.

- **Dependencies.** `InitialSetup_macOS.sh` fills `deps/`, skips a dependency already there, and takes `--clean` and `--skip-deps` as the Linux script does. `--brew` first installs the build tools with Homebrew:
	- `cmake`
	- `ninja`
	- `nasm`
	- `pkg-config`
	- `ccache`
	- `dotnet@10`, the .NET 10 SDK the C# projects build with

	Homebrew leaves a versioned formula off the `PATH`, so `tools/GenerateProjectFiles_macOS.sh` passes `/opt/homebrew/opt/dotnet@10/bin/dotnet` to cmake as `DOTNET_EXECUTABLE` when it is there. A program `dotnet` built finds that runtime through `DOTNET_ROOT`, which is `/opt/homebrew/opt/dotnet@10/libexec`.

- **Homebrew supplies tools only.** A Homebrew library is built for the host's macOS and not for the deployment target, so every library the build links is built or unpacked into `deps/` for arm64 at deployment target 14.0, and a development build and a release build link the same binaries. `build-macos` fails if a built binary or a library under `deps/` names a library under `/opt/homebrew` or `/usr/local` as a dependency.
	- Built from source:
		- SDL2 2.30.10
		- SDL2_image 2.8.8
		- SDL2_ttf 2.24.0, with its vendored FreeType
		- libpng 1.6.43 and libharu 2.4.5, both static, so marker sheets embed their PNG images
		- Lua 5.4.7
		- FFmpeg 7.1.1, with the Linux configure line plus VideoToolbox and its H.264 encoder, which is what makes a recording H.264
		- OpenCV 4.10.0, with the Linux module list
		- Breakpad `v2026.07.24`
		- Syphon, at a pinned commit of `Syphon/Syphon-Framework`, as the static library `deps/syphon/lib/libSyphon.a`
	- Downloaded:
		- ONNX Runtime 1.32.0 (`osx-arm64`), checked against a pinned SHA-256
		- the `macosarm64` build of the same CEF version, whose framework the application bundle carries and the editor loads at run time
		- GStreamer 1.26.10, the runtime and development packages the GStreamer project publishes for macOS, each checked against a pinned SHA-256

- **ONNX Runtime is newer on macOS than on the other two platforms.** Windows and Linux stay on 1.20.1. At 1.20.1 the CoreML provider takes too few of the models' operators for any graph to beat the CPU, and it has no cache for the graphs it compiles. The archive's `libonnxruntime.dylib` is a second whole copy of the library, not a link, so `tools/macos_assemble_bundle.sh` copies only the versioned names, which are the ones the binaries load.

- **Breakpad carries one patch.** `tools/patches/breakpad-mac-stack-overflow.patch` is applied to the source before it is built. Without it a stack overflow writes an unreadable dump, because the generator copies the stack from a stack pointer that sits in the unreadable guard pages. The patch starts the copy at the first readable address above them. The client library is compiled from the macOS source list directly, `dump_syms` through its Xcode project, and `minidump_stackwalk` through `configure`. The two tools keep the signature their build gave them: stripping `dump_syms` invalidates it, and the system then kills the tool as it starts.

- **Syphon is static and renamed.** The setup script compiles the framework's sources into a static library that `MikanSharedTexture` links, so neither the application bundle nor the client SDK carries a framework. It generates `deps/syphon/include/SyphonClassPrefix.h`, a `#define` per Objective-C class, protocol, and category method that puts `Mikan` in front of each name, and force-includes it into every source. A host application that loads its own Syphon then shares no class with the copy inside `libMikanSharedTexture.dylib`, where two classes of one name would be a runtime warning and an arbitrary pick. `tools/patches/syphon-metal-shader-from-source.patch` makes the Metal server compile its shader from source, since the framework loads a compiled library from its own bundle and a static library has none. `tools/patches/syphon-opengl-client-frame-order.patch` makes the OpenGL client mark its frame valid before it looks up the surface rather than after. A server names a new surface once, and a name that arrived during the lookup was lost, so the receiver stayed linked with no picture. The setup script skips a library that is already in `deps/`, so a change to a patch reaches a checkout once `deps/syphon` is deleted and the script is run again. `cmake/ThirdParty.cmake` sets `MIKAN_SYPHON_FOUND` and fails the configure when the library is missing. Syphon's license is copied to `deps/syphon/LICENSE` and ships in the client SDK.

- **Shared textures.** `MikanSharedTexture` builds its OpenGL and Metal writers and its receiver on Syphon ([wire-protocol.md](./wire-protocol.md)). `Private/UnavailableTextureWriter.cpp` supplies the Direct3D and Vulkan factories, which return no writer. `MikanClientTestCPP` builds with `-gl` and `-metal`, and `MikanSharedTextureTest` builds. `MikanClientTestCSharp` builds with `-gl` where a .NET SDK is found.

- **Reflection links Xcode's libclang.** The generator links `libclang.dylib` from the toolchain `xcrun --find clang` names, with that folder as its build run path, so it parses the SDK's headers with the library that matches them.

- **The C++ runtime is libc++, and that is the whole build.** `MIKAN_CXX_RUNTIME_LIBCXX` means libc++ beside an editor built on another runtime, which is the Linux client SDK flavor. It is never set on Apple, where libc++ is the only runtime.

- **OpenGL through glad.** The vendored glad loader is built on macOS as on Linux, and the context request is the 4.1 core profile, the newest macOS provides.

- **OpenVR is headers only.** OpenVR ships no arm64 library for macOS. `cmake/FindOpenVR.cmake` finds the headers the editor compiles against and no library, and the `MikanSteamVR` plugin is not built. `VRObjectSystem` asks for no module there, so a tracking volume's runtime reports unavailable in one log line.

- **System libraries stand in for two dependencies.** SHA-256 is CommonCrypto's and libcurl is the SDK's, so the editor links no OpenSSL.

- **OpenSSL is static, and only the remote client plugin links it.** The setup script builds OpenSSL 3.5.4 from source into `deps/openssl` for the deployment target, as static libraries with no apps, tests or docs, and copies its license to `deps/openssl/LICENSE`. libdatachannel links it, and MikanTap builds libdatachannel static on macOS, so `libMikanRemoteClient.dylib` loads only Mikan's own libraries and the system's and the bundle carries no library for it.

- **GStreamer lives in `deps/`.** Nothing is installed. The setup script unpacks the two packages with `pkgutil --expand-full`, merges the payloads of their component packages into one prefix, and `tools/macos_extract_gstreamer.py` copies out the arm64 slice of what Mikan uses, some 37 MB of the package's 2.5 GB:

	- the fifteen plugins whose elements the video sources and the RTP sender name, or that `decodebin` needs to get from an RTSP or RTMP address to them, with `applemedia` for VideoToolbox and `openh264` for software
	- every library those and the Mikan plugins link, followed through `otool`
	- `gst-plugin-scanner`, `gst-inspect-1.0`, and `gst-launch-1.0`
	- the GStreamer and GLib headers, and the licenses of the projects copied

	The package's libraries are named by run path and carry relative run paths, so the copy works from any folder. `cmake/ThirdParty.cmake` sets `GSTREAMER_ROOT` to `deps/gstreamer` and `MIKAN_GSTREAMER_ROOT_ONLY` on macOS, under which the GStreamer, GLib, and GObject find modules skip pkg-config and the default search paths, so a copy Homebrew installed is never linked. The plugins find the libraries in `deps/` through their build run paths, and nothing is copied into the build tree's bundle. A plugin added to a pipeline is added to the tool's list.

- **Configuring.** `tools/GenerateProjectFiles_macOS.sh` configures `build/` as the Linux script does, with the deployment target and architecture above. `MIKAN_WITH_GSTREAMER` stays `AUTO`, which finds the copy in `deps/`, and `-DMIKAN_WITH_GSTREAMER=OFF` configures a build without the two plugins. Extra arguments pass through to cmake.

- **The application bundle.** `Mikan` is a `MACOSX_BUNDLE` target with `src/Editor/mac/Info.plist.in`, the identifier `org.mikanxr.mikan`, and an icon `sips` converts from the branding icon. Chromium on macOS runs its other processes from helper apps, so the build makes five `Mikan Helper` apps from `AppCore/HelperEntryPoint.cpp`, one for each suffix in CEF's `CEF_HELPER_APP_SUFFIXES`, and copies them and `Chromium Embedded Framework.framework` into `Contents/Frameworks`. The main executable loads the framework with `CefScopedLibraryLoader` before anything else calls CEF. It also creates the `NSApplication` subclass CEF requires (`AppCore/MacApplication.mm`) before SDL starts, since SDL keeps an application object that already exists. The helpers run under Chromium's sandbox. The copy into the bundle is a step of linking `Mikan`, so a change to the helper's entry point alone reaches the bundle when `Mikan` next links.

- **Two layouts.** The bundle in the build tree, `build/bin/Mikan.app`, holds the executable, the helpers, and the framework. Its libraries stay in `build/bin` and `deps/`, found through the build run paths, and it reads `resources/` from the working directory, so it is started from the repo root. `MikanCmd` and the test suite stay bare in `build/bin`. `cmake --install build`, which needs every target built first, writes a self-contained bundle to `dist/MacArm64/Mikan.app` and the symbol files to `dist/symbols/MacArm64`:
	- `Contents/MacOS`: `Mikan`, `MikanCmd`, and GStreamer's `gst-plugin-scanner`

	- `Contents/Frameworks`: the project's libraries, the `deps/` libraries with GStreamer's among them, the Chromium framework, and the helper apps

	- `Contents/Frameworks/gstreamer`: GStreamer's plugins. The folder has no period in its name, since code signing reads a folder with one as a bundle.

	- `Contents/Resources/resources`: the `resources/` tree

	The last install step, `tools/macos_assemble_bundle.sh`, moves the installed files into place, copies the `deps/` libraries in, and rewrites every run path to `@executable_path/../Frameworks` for a program, `@loader_path` for a library, and `@loader_path/..` for a GStreamer plugin. GStreamer goes in only when the build has a plugin that links it. `tools/macos_check_bundle.py` resolves each library a binary names through that binary's own run paths, and fails if one resolves to no file in the bundle or a run path points outside it. `PACKAGE_APP` zips the bundle with `ditto`, which keeps its links and its signature.

- **Signing.** arm64 runs nothing unsigned, and changing a binary voids its signature. `tools/macos_sign_bundle.sh` signs after each build of the bundle and as the last install step, from the inside out: libraries, GStreamer's plugins, the framework, the helper apps, the other programs, then the bundle, which signs the main executable. `codesign` refuses a bundle whose folders carry extended attributes, so the script clears them first. A checkout under a folder iCloud syncs, which `~/Documents` is with Desktop and Documents sync on, gets those attributes back within seconds and cannot be signed, so the checkout lives elsewhere. The signature is ad hoc unless the `MIKAN_CODESIGN_IDENTITY` environment variable names a signing identity in the keychain, such as an Apple Development certificate (`security find-identity -v -p codesigning` lists them). macOS ties a privacy grant to an ad hoc build's code hash, which every rebuild changes, and to the bundle id and team of a build signed with a certificate, so a development machine sets the variable to keep its Documents, camera, and local network grants across rebuilds. When the keychain refuses the key, which it does to a session that came in over ssh, the script warns and signs the whole bundle ad hoc. A dev build is never signed for a release.

- **Release signing.** `MIKAN_CODESIGN_RELEASE=1` makes the same script sign for notarization, with `MIKAN_CODESIGN_IDENTITY` naming a Developer ID Application identity. Every item then gets the hardened runtime and a timestamp from Apple's server, and a signature the keychain refuses fails the script, with no ad hoc signature in its place. The hardened runtime takes away what a program has no entitlement for, so the programs are signed with the entitlements in `src/Editor/mac`:
	- `Mikan.entitlements`, for `Mikan` and `MikanCmd`: the camera, and `allow-jit`, since GStreamer's ORC library generates its pixel routines as it runs and falls back to slower plain ones without it
	- `helper-renderer.entitlements` and `helper-gpu.entitlements`, for those two helper apps: `allow-jit`, since they run code they generate
	- nothing for the plain, Alerts, and Plugin helpers, or for `gst-plugin-scanner`

	The libraries need no entitlement, and none disables library validation, since everything the bundle loads is signed by the one team. `tools/macos_sign_bundle.sh --libraries <folder>` signs the libraries of a folder the same way, which the client SDK's `lib` folder gets. `tools/macos_check_bundle.py --release` fails on any binary in the bundle, the Chromium framework's included, that has no team, no hardened runtime, or no timestamp.

- **Notarization.** `tools/macos_notarize.sh <Mikan.app> [<folder of libraries>]` zips the bundle, sends it to Apple's notary service with an App Store Connect API key (`MIKAN_NOTARY_KEY`, `MIKAN_NOTARY_KEY_ID`, and `MIKAN_NOTARY_ISSUER_ID` in the environment), prints the service's log, staples the ticket to the bundle, and asks Gatekeeper for its verdict with `spctl`. The libraries of the folder go as a second submission. A library cannot hold a ticket, so Gatekeeper asks Apple about one when it is first loaded. `PACKAGE_APP` runs after the staple, so the zip holds the stapled bundle.

- **Paths inside a bundle.** `PathUtils::getResourceDirectory` is `Contents/Resources/resources` when the executable is in a bundle that has one, and the working directory's `resources` otherwise. `PathUtils::getLibraryDirectory`, where `MikanModule` looks for a plugin, is `Contents/Frameworks` when that folder holds libraries and the folder the bundle is in otherwise.

- **User data.** `PathUtils::getHomeDirectory` is `~/Library/Application Support`, under which the editor keeps its settings in `Mikan`. Downloaded models go under `~/Library/Caches/MikanXR` (`$XDG_CACHE_HOME` when it is set), and projects and crash reports under `~/Documents/MikanXR`.

What the build lacks:

- SteamVR tracking
- shared textures to and from clients
- the client SDK tree

## Configuring

`GenerateProjectFiles_X64_VS2022.bat` and `GenerateProjectFiles_X64_VS2026.bat` are thin wrappers around `tools/GenerateProjectFiles_X64.bat`, which takes the generator name (`Visual Studio 17 2022` or `Visual Studio 18 2026`), configures `build/` with it and `-A x64`, and produces `build/Mikan.sln`. Neither passes `-T`, so each builds with its Visual Studio's default toolset. The helper stops early when `cmake` is not on PATH, since Visual Studio only puts its bundled CMake there inside a Developer Command Prompt. It passes the dependency locations as cache variables: `CEF_ROOT`, `OpenCV_DIR`, `OPENVR_ROOT_DIR`/`OPENVR_HEADERS_ROOT_DIR` (from `thirdparty/openvr`), the `SDL2*_LIBRARY`/`SDL2*_INCLUDE_DIR` pairs, `MIKAN_TRACY=ON`, `NUGET_PATH`, `CMAKE_INSTALL_PREFIX=dist/Win64`, and `-DCMAKE_UNITY_BUILD=ON`.

Notable CMake options (defined in `cmake/ThirdParty.cmake` unless noted):

- `MIKAN_BRANDING_DIR` (a path, default empty): the folder the app icon and the splash image come from, holding `icon.ico` and `splash.png`. Empty selects `branding/official/mikanxr` when that folder exists, else `branding/generic`. `branding/official` is a gitignored checkout of the private `MikanXR/MikanBranding` repository, which holds the MikanXR logo art. That art is trademark art and is never committed here, so a clone without access builds with the generic set. `cmake/Branding.cmake` resolves the folder, prints it as `Branding:` at configure time, and fails the configure when either file is missing. Both files are compiled into `Mikan.exe` and `MikanCmd.exe` through `src/Editor/winapp_resources.rc.in`.
- `MIKAN_WITH_GSTREAMER` (`AUTO`, `ON` or `OFF`, default `AUTO`): whether to build the GStreamer video plugins. `AUTO` builds them when GStreamer is installed and otherwise configures without them, saying so. `ON` makes a missing GStreamer a configure error, which the release workflow relies on so a release never ships without the plugins. `OFF` skips them, as the Windows CI job does. The resolved answer is `MIKAN_GSTREAMER_ENABLED`, and everything downstream reads that rather than the setting, since `if()` reads the string `AUTO` as true. It gates the GStreamer `find_package` calls, the `MikanGStreamerVideo` plugin (`src/Plugins/CMakeLists.txt`), and the plugin's DLL copy next to `Mikan.exe`.

- `MIKAN_WITH_REMOTE_CLIENT` (`AUTO`, `ON` or `OFF`, default `AUTO`): whether to build the `MikanRemoteClient` plugin. `AUTO` builds it on Windows when the libdatachannel package `InitialSetup_x64.bat` unpacks is under `deps/libdatachannel`, on macOS when the OpenSSL `InitialSetup_macOS.sh` builds is under `deps/openssl`, on Linux when the FFmpeg `InitialSetup.sh` builds is under `deps/ffmpeg`, and otherwise configures without it, saying why. `ON` makes a missing dependency a configure error. `OFF` skips it. The resolved answer is `MIKAN_REMOTE_CLIENT_ENABLED`, which gates the libdatachannel `find_package` on Windows, the MikanTap fetch, the plugin (`src/Plugins/CMakeLists.txt`), the `remote_client_module` test group in `MikanCmd -runTests` (through the `MIKAN_REMOTE_CLIENT_ENABLED` define on `MikanEditor`), the copies of `MikanRemoteClient.dll` and `datachannel.dll` next to `Mikan.exe`, and the install of `datachannel.dll`. On macOS the plugin is `libMikanRemoteClient.dylib` in `build/bin`, installed with the other plugins and moved into `Mikan.app/Contents/Frameworks` by `tools/macos_assemble_bundle.sh`. On Linux it is `libMikanRemoteClient.so` in `build/bin`, installed beside `Mikan` with the other plugins. Configure prints whether the plugin is built.

- `MIKAN_TRACY` (default `OFF`): builds the Tracy profiler client in ([debugging.md](./debugging.md#profiling-tracy)). The project generation scripts pass `ON`, so a local build carries it, and a configure that does not pass it includes no Tracy header and links no Tracy code, which is what a release build is. An existing `build/` keeps its cached value. When on, `thirdparty/tracy` (pinned to the `v0.15.0` tag) is built as the shared library `TracyClient`, so the editor, the Mikan libraries, and the plugins record into one client. It is built with `TRACY_ON_DEMAND`, `TRACY_ONLY_LOCALHOST`, `TRACY_NO_BROADCAST`, and `TRACY_DATA_PORT=8287`. The port is the editor's own because Tracy's default, 8086, goes to whichever program on the machine took it first, and a viewer pointed there reaches that program. The `INTERFACE` target `MikanProfiler` carries the client and the `MIKAN_TRACY` define, and `MikanCoreApp` links it `PUBLIC`, so every target that links `MikanCoreApp` can open zones. The viewer under `deps/tracy` is the same version, which the two must be.

- `MIKAN_WITH_ARKIT_VIDEO`: derived, not set by hand. It gates the `MikanARKitVideo` plugin and the copies of its DLL next to `Mikan.exe` and the test executable. On Windows it is on when GStreamer is enabled (`MIKAN_GSTREAMER_ENABLED`) and a CUDA Toolkit of 13.0 or newer was found (see `CUDA_PATH` below). On Linux and macOS it is on when GStreamer is enabled with its app, video, and rtp libraries.
- `MIKAN_ARKIT_CUDA_ENABLED`: derived. On Windows it is on when that CUDA Toolkit was found. On Linux it is on when `deps/cuda-headers` holds CUDA 13.0 or newer headers and GStreamer's CUDA library was found, and without either the plugin is built with its software decode tier alone. It gates the plugin's hardware decode tier (the `Private/Cuda` sources and the `MIKAN_ARKIT_CUDA_TIER` define), the editor's `MIKAN_ARKIT_CUDA_VERSION` on Windows, and the `CudaGLInterop` sources the unit test suite dual-compiles (`MIKAN_ARKIT_CUDA_GL_INTEROP_AVAILABLE`, which switches `arkit_cuda_gl_interop_unit_tests.cpp` to a skip stub). The remaining ARKit test modules build either way and report a skip when the plugin DLL cannot load. Configure prints which way it resolved.

- `CMAKE_UNITY_BUILD`: on in both local and CI configurations; see the gotcha below. The one exception is the weekly CI run on `main`, which builds with it off.

- `CEF_ROOT`: defaults to the versioned folder under `deps/cef` if not given.

- `CUDA_PATH` (environment): with GStreamer enabled, the first place configure looks for the CUDA Toolkit headers and `cuda.lib` for the ARKit plugin's CUDA-GL interop. Toolkit 13 or newer: the plugin uses the four-argument `cuCtxCreate` that 13.0 introduced, so an older Toolkit is read as absent rather than failing the compile. The version comes from `CUDA_VERSION` in the Toolkit's own `cuda.h`. `CUDA_PATH` names whichever Toolkit was installed last, which can be an older one another project needs, so when it is unset or too old configure takes the newest 13+ Toolkit under `%ProgramFiles%\NVIDIA GPU Computing Toolkit\CUDA`. With neither, `MIKAN_WITH_ARKIT_VIDEO` stays off. Building against Toolkit 13 also means the plugin needs an NVIDIA driver supporting CUDA 13 (R580 or newer) at runtime, which it checks at startup ([videosources.md](./videosources.md)). The release workflow installs 13.1.

- `DOXYGEN_EXE`: names the Doxygen the API reference targets run. When unset, `cmake/ApiDocs.cmake` looks in `deps/doxygen` and then on PATH.

- `CLANG_FORMAT_EXE`: overrides clang-format discovery for the format targets. When unset, `RunClangFormat.cmake` searches at build time.

Header-only third-party libraries are one include variable each in `cmake/ThirdParty.cmake` (`CONFIGURU_INCLUDE_DIR`, `STB_INCLUDE_DIRS`, `FAST_OBJ_LOADER_INCLUDE_DIRS`, `CGLTF_INCLUDE_DIR`). cgltf's one implementation unit is `src/Editor/Asset/GltfImplementation.cpp`, excluded from the unity build like the other `*_IMPLEMENTATION` files.

Third-party source builds: `thirdparty/CMakeLists.txt` builds `fast_obj_lib`, `ixwebsocket`, and CEF's `libcef_dll_wrapper` (forced to `/MD` to match Mikan's dynamic CRT). `dylib` is fetched via `FetchContent` at configure time.

MikanCommon ([MikanXR/MikanCommon](https://github.com/MikanXR/MikanCommon)) is fetched the same way, in `cmake/ThirdParty.cmake`. It holds the sources this repo shares with MikanTrack and builds no library. Its `cmake/MikanCommonSources.cmake` sets file lists that this repo compiles into its own targets:

- `MIKAN_COMMON_UTILITY_SOURCES` into `MikanUtility`
- `MIKAN_COMMON_COREAPP_SOURCES` and `MIKAN_COMMON_VIDEO_HEADERS` into `MikanCoreApp`
- `MIKAN_COMMON_MATH_SOURCES` into `MikanMath`
- `MIKAN_COMMON_APP_SOURCES` into `MikanEditor`, with `MIKAN_COMMON_APP_NO_UNITY_SOURCES` kept out of its unity files
- `MIKAN_COMMON_OPENCV_SOURCES` into `MikanEditor`
- `MIKAN_COMMON_CALIBRATION_SOURCES` into `MikanEditor`, which reads `thirdparty/nlohmann_json` for the lens calibrator's capture set
- `MIKAN_COMMON_WMFVIDEO_SOURCES` into `MikanWMFVideo`
- `MIKAN_COMMON_V4L2VIDEO_SOURCES` into `MikanV4L2Video`
- `MIKAN_COMMON_ONNX_SOURCES` into `MikanOnnx`, which links `MIKAN_COMMON_ONNX_LIBS`

`MikanUtility`, `MikanCoreApp` and `MikanMath` add the shared header folders as `PUBLIC` include directories, so a target that links one finds its shared headers with no path of its own. The `MATH` set compiles against this repo's GLM submodule. `MikanUtility` also defines `MIKAN_PROJECTS_FOLDER_NAME` and `MIKAN_FONT_FOLDER_NAME`, the two folder names `PathUtils.cpp` leaves to the application, and links `MIKAN_COMMON_UTILITY_LIBS`, the library the set's `HashUtils` hashes through on each platform. The `OPENCV` set's converters and camera math name the Mikan math and intrinsics types, which it takes from MikanClientAPI's headers on the editor's include path. It reads the matrix types as column-major arrays and asserts their size at compile time.

The fetch is pinned to a full commit SHA, and taking a MikanCommon change means moving that pin. To build against a local checkout instead, set the `MIKAN_COMMON_DIR` environment variable before running a `GenerateProjectFiles` script, which passes `-DFETCHCONTENT_SOURCE_DIR_MIKANCOMMON`. The build tree keeps that cache entry until it is cleared with `cmake -UFETCHCONTENT_SOURCE_DIR_MIKANCOMMON build`. The configure log prints `MikanCommon sources:` with the folder in use, which is `build/_deps/mikancommon-src` for the pin. A build made through the override is not a build of the pinned commit.

MikanTap ([MikanXR/MikanTap](https://github.com/MikanXR/MikanTap)) is fetched in `cmake/ThirdParty.cmake` when `MIKAN_REMOTE_CLIENT_ENABLED` is on. It provides the static libraries `mikantap_transport` (the relay lobby and the peer link over libdatachannel) and `mikantap_codec` (the H.264 decoder and the picture layer), which `MikanRemoteClient` links. On Windows the configure finds the libdatachannel package itself, so MikanTap takes the existing `LibDataChannel::LibDataChannel` target in place of its own lookup. On macOS the configure passes `deps/openssl` as `MIKANTAP_OPENSSL_DIR`, and MikanTap fetches libdatachannel, builds it static against that OpenSSL, and keeps it out of the `all` target and the install. On Linux MikanTap fetches libdatachannel the same way and builds it against the distro's OpenSSL. Its `datachannel` target follows `BUILD_SHARED_LIBS`, which the configure sets off ahead of the fetch, so it is a static library there too. MikanTap's tools and tests are off, and `MIKANTAP_NVENC_INCLUDE_DIR` names a folder with no `nvEncodeAPI.h`, so its NVIDIA encoder builds to a stub, since the editor only decodes. Everything the fetch adds builds with the unity build off and as position independent code. The fetch is pinned to a full commit SHA. `MIKAN_TAP_DIR` builds against a local checkout the way `MIKAN_COMMON_DIR` does, through `-DFETCHCONTENT_SOURCE_DIR_MIKANTAP`, cleared with `cmake -UFETCHCONTENT_SOURCE_DIR_MIKANTAP build`. The configure log prints `Building MikanRemoteClient against MikanTap sources:` with the folder in use, which is `build/_deps/mikantap-src` for the pin.

---

## Refureku

The reflection library and its generator build from the `thirdparty/Refureku` submodule, which carries its own nested `Kodgen` submodule, so the checkout needs `git submodule update --init --recursive`. `cmake/ThirdParty.cmake` owns the whole integration and exports the same four variables the rest of the tree consumes:

- `RFK_INCLUDE_DIR`: the submodule's `Library/Include/Public`
- `RFK_LIBRARIES`: the `Refureku` target
- `RFK_GENERATOR_EXE`: `$<TARGET_FILE:RefurekuGenerator>`
- `RFK_SHARED_LIBRARIES`: `$<TARGET_FILE:Refureku>`

It also exports `RFK_GENERATOR_ARGS`, which every `*Reflection` target passes to the generator ahead of its settings toml.

The generator parses with the `libclang.dll` that the Kodgen fork carries (LLVM 23.1.2), against the MSVC standard library headers. Left to itself, Kodgen asks vswhere for the newest Visual Studio install and adds the include folder of every toolset in it, so with VS2022 and VS2026 side by side a VS2022 build would parse the VS2026 headers. Under MSVC, `RFK_GENERATOR_ARGS` therefore carries `--native-include-dir <toolset>/include`, derived from `CMAKE_CXX_COMPILER` (`cl.exe` sits at `<toolset>/bin/Host<arch>/<arch>/cl.exe`), which replaces the vswhere query and pins parsing to the toolset the build compiles with. The libclang version matters too: the VS2026 (14.5x) STL headers reject any Clang older than 20 with error STL1000, while the VS2022 (14.4x) headers accept 19 or newer. Kodgen counts any clang error diagnostic as a parse error, and the generator exits non-zero when parsing or generation fails, so a header that does not compile under libclang fails the reflection step, and the build, instead of producing code from an incomplete parse.

Four things about the integration are load-bearing, and each exists because the submodule's CMake assumes it is the top-level project:

- **The submodule's own `Refureku/CMakeLists.txt` is skipped.** `ThirdParty.cmake` adds `Generator/` and `Library/` directly. The file in between hardcodes the output directories to `${CMAKE_BINARY_DIR}/Bin` and `/Lib`, and it also carries an `include(CTest)` and the `Dist` target that assembled the prebuilt package this replaced.

- **`CMAKE_CXX_STANDARD` drops to 17 for the subtree.** Kodgen declares `cxx_std_17` as a floor rather than a pin, so Mikan's C++20 would otherwise reach its vendored toml11, which uses the `std::result_of` that C++20 removed. 17 is also what the prebuilt package was compiled as.

- **`CMAKE_UNITY_BUILD` drops to `OFF` for the subtree.** Both local generation and CI configure with it on as a cache entry, and toml11 does not compile with its translation units concatenated.

- **`RefurekuGeneratorRuntime` stages `libclang.dll` and `vswhere.exe` beside the generator.** Kodgen copies both next to its own output directory, which is not where `RefurekuGenerator.exe` lands. The generator loads libclang at startup and shells out to vswhere to confirm an MSVC toolchain is installed; without vswhere it fails with `ParsingSettings::compilerExeName must be set to parse files` even though the toml sets it. Each `*Reflection` target depends on this staging target rather than on `RefurekuGenerator` directly.

`ThirdParty.cmake` is `include()`d rather than added as a subdirectory, so it shares the root's variable scope and every override above is saved and restored around the two `add_subdirectory` calls. Everything except `Refureku` and `RefurekuGenerator` is `EXCLUDE_FROM_ALL`, so the submodule's `LibraryGenerator`, examples, and tests cost nothing.

A reflected header's `projectIncludeDirectories` in each `RefurekuSettings.toml` names the submodule's include tree, so a submodule move needs those four files updated alongside `ThirdParty.cmake`.

Kodgen's own post-build step still copies `libclang.dll` into `build/Bin/<Config>/`. That is a duplicate of the staged copy and nothing reads it, but it is 64MB and it is why the subtree's output directories are kept apart from the flattened `build/bin` CI configures.

---

## Key targets

- `MikanEditor`: OBJECT library containing all `src/Editor` code, compiled once.

- `Mikan`: GUI executable (`WIN32` subsystem, `AppCore/EntryPoint.cpp`, embedded manifest so CEF subprocesses see the real OS version). Links `MikanEditor`.

- `MikanCmd`: console executable (`AppCore/CmdEntryPoint.cpp`), same editor object code; runs the editor unit test suite via `-runTests` and the headless ML capture commands (see [commands.md](./commands.md)). `add_dependencies(MikanCmd Mikan)` so the runtime DLL copies (attached only to `Mikan`) are present and never race.

- Library targets: one per `src/Libraries` subdirectory, `SHARED` except `MikanAudio`, `MikanDMX` and `MikanOnnx`, which are `STATIC` (see [layout.md](./layout.md)). `MikanAudio` links the Windows libraries its WASAPI backend needs, `ole32` and `avrt`, and builds its stub backend in their place on Linux and macOS.

- Plugin DLLs: `MikanWMFVideo`, `MikanSteamVR`, `MikanGStreamerVideo` (GStreamer builds only), `MikanARKitVideo` (GStreamer plus CUDA builds on Windows, GStreamer builds on Linux and macOS), `MikanV4L2Video` (Linux), `MikanAVFVideo` (macOS), and `MikanRemoteClient` (Windows builds with libdatachannel, macOS builds with OpenSSL in `deps/`, Linux builds with FFmpeg in `deps/`). Each is a `SHARED` library compiled with `CXX_VISIBILITY_PRESET hidden` and its own `*_EXPORTS` define, then copied next to `Mikan.exe` by the `copy_mikan_runtime_deps` post-build step in `src/Editor/CMakeLists.txt` (along with SDL2, OpenCV, GLEW, Spout2, CEF, Lua, Refureku, ONNX Runtime, and DirectML runtime DLLs, `datachannel.dll` when `MikanRemoteClient` is built, plus `TracyClient.dll` in a `MIKAN_TRACY` build). The same step syncs the repo's `resources` tree into the output folder, so an exe run from there resolves resources without the repo root as its working directory.

- `MikanClientCodeGen`: bindings generator executable (`src/Programs/ClientCodeGen`).

- `MikanTypeScriptCodeGen` / `MikanCSharpCodeGen`: custom targets that run `MikanClientCodeGen` with `TypescriptCodeGenConfig.json` / `CSharpCodeGenConfig.json`, on every platform. The generator sits beside the libraries it loads in the build tree, so the targets run it directly. The `MikanClientTypeScript` target then runs `npm install` and `npm run build`, and is defined only where `npm` is found. The generators walk the reflection database in an order that varies between runs, so a regeneration can reorder unchanged classes in a generated file. Discard those reorders with `git checkout` rather than committing them, since the content is identical.
- `MikanApiDocs` / `MikanApiDocsCheck`: custom targets (`cmake/ApiDocs.cmake`) that write the client API reference pages into `build/ApiDocs/site/api` ([wire-protocol.md](./wire-protocol.md#api-reference-pages)). Each runs `MikanClientCodeGen` with `docs/api/DocsCodeGenConfig.json`, Doxygen in XML mode over `MIKAN_CLIENT_SDK_HEADERS` and over the hand-written C# client, TypeDoc over the hand-written TypeScript client where `npm` is found, and last `tools/api_docs.py`. `MikanApiDocsCheck` adds `--require-full-coverage`, which fails on anything left without a description. Neither is part of the default build, and both exist only where Doxygen is found at configure time: in `deps/doxygen` first, then on PATH, unless `DOXYGEN_EXE` names a copy. A copy that is not the pinned release draws a configure warning.

- `MikanClientCSharp`, `unit_test_suite_csharp`, `MikanClientTestCSharp`: custom targets that run `dotnet build` on the SDK-style project file of the same name (`cmake/DotNet.cmake`), under every generator, defined only where a `dotnet` SDK is found. They are part of the default build. Output goes to `build/dotnet/bin/<project>/<debug|release>/`, the SDK's artifacts layout, and every CMake configuration other than Debug builds as Release. Under Ninja the three run one at a time through a job pool, since two builds that share a referenced project write the same `obj` folder. The root `Directory.Build.props` gives a project opened in an IDE the same `build/dotnet` output, so no `bin` or `obj` lands beside the binding sources.

- `unit_test_suite_cpp`: C++ unit tests; its `unit_test_suite_reflection` dependency runs `RefurekuGenerator.exe` first. `MikanClientAPIReflection`, `MikanClientCoreReflection`, `MikanSerializationReflection` do the same for the reflected libraries.

- `FormatFix` / `FormatCheck`: clang-format wrappers (`cmake/ClangFormat.cmake`), both delegating to `cmake/RunClangFormat.cmake`.

- `LocalizationSync` / `LocalizationCheck`: wrappers around `tools/localization.py` (`cmake/Localization.cmake`), which regenerates the JSON string tables from the gettext catalogs. See [localization.md](./localization.md).


- `INSTALL`: installs exes, DLLs, and the bundled `resources/` tree into `dist/Win64`, every executable and DLL PDB into `dist/symbols/Win64`, and the client SDK into `dist/ClientSDK/Win64`. The app tree carries no headers or import libraries, only the `RUNTIME` artifact of each library and plugin. `MikanClientCSharp.dll`, `Newtonsoft.Json.dll`, and `MikanClientTestCSharp.exe` with its SharpDX and Silk.NET assemblies install there on Windows, since the test client loads its assemblies from its own folder. On Linux the C# test client has no install rule and stays in the build tree. `unit_test_suite_cpp`, `MikanClientTestCPP`, and `MikanClientCodeGen` have no install rule and stay in the build tree, though their PDBs still reach the symbols tree. The resources filter ships the graph, material, shader, and model sources as well as images, fonts, scripts, and ONNX models, since a project reads the bundled assets in place rather than owning copies.

- `INSTALL_CLIENT_SDK` (`cmake/ClientSdk.cmake`): builds the client libraries and bindings and installs only the client SDK, described below. `INSTALL` installs it too.

- `PACKAGE_APP` / `PACKAGE_SYMBOLS` (`cmake/Symbols.cmake`): zip `dist/Win64` and `dist/symbols/Win64` into `dist/Mikan_<version>_Win64.zip` and `dist/Mikan_<version>_Win64_symbols.zip`. Both assume `INSTALL` has run.

- `PACKAGE_CLIENT_SDK` (`cmake/ClientSdk.cmake`): zips `dist/ClientSDK/Win64` into `dist/Mikan_<version>_Win64_ClientSDK.zip`, with `include/`, `lib/`, and `bin/` at the archive root. It assumes `INSTALL` or `INSTALL_CLIENT_SDK` has run.

Output locations: under the VS generator, executables land in per-target config folders (`build\src\Editor\<Config>\Mikan.exe`, `build\src\Programs\Tests\UnitTests\<Config>\unit_test_suite_cpp.exe`). CI overrides this with `CMAKE_RUNTIME_OUTPUT_DIRECTORY=build\bin`.

---

## Client SDK

`cmake/ClientSdk.cmake` installs what a client compiles, links, and loads into `dist/ClientSDK/Win64`, apart from the app tree:

- `include/`: the headers named in `MIKAN_CLIENT_SDK_HEADERS`
- `lib/`: the import libraries of `MikanClientAPI`, `MikanClientCore`, and `MikanSerialization`, the DLLs those headers export from
- `bin/`: `MikanClientAPI.dll` and the DLLs it loads, apart from the system `D3DCOMPILER_47.dll`
- `bindings/csharp/`: `MikanClientCSharp.dll` and `Newtonsoft.Json.dll`, where a `dotnet` SDK is found
- `bindings/csharp/src/`: the C# binding sources (the hand-written runtime, `Generated/`, `Serialization/`), with or without a `dotnet` SDK, for a host such as Unity that compiles them against its own Newtonsoft.Json instead of loading the assembly
- `bindings/typescript/`: `package.json` and the compiled `dist/`, when npm was found
- `symbols/`: the PDBs of the Mikan DLLs in `bin/`
- `version.txt`

On Linux the tree is `dist/ClientSDK/Linux64`, and it is smaller:

- `include/`: the same headers
- `lib/`: `libMikanClientAPI.so` and the libraries it loads that this build makes, which are the five other Mikan libraries, `libRefureku.so`, and `libglad.so`
- `bindings/csharp/`: the same assembly and reference as the Windows tree
- `bindings/csharp/src/`: the C# binding sources
- `version.txt`

A shared library is both what a client links and what it loads, so `lib/` does the work of the Windows tree's `lib/` and `bin/`. The Mikan libraries and glad are installed as targets, which gives each the `$ORIGIN` run path, so the tree works from wherever it is unpacked. PipeWire, GBM, and EGL are not in it: they come from the client machine's distro. `PACKAGE_CLIENT_SDK` writes a `.tar.gz` there.

On macOS the tree is `dist/ClientSDK/MacArm64/`:

- `include/`: the same headers
- `lib/`: `libMikanClientAPI.dylib` and the libraries it loads that this build makes, which are the five other Mikan libraries, `libRefureku.dylib`, and `libglad.dylib`
- `bindings/csharp/`, `bindings/csharp/src/`, and `bindings/typescript/`: the same bindings as the Windows tree, under the same conditions
- `licenses/Syphon.txt`: the notice of the Syphon code inside `libMikanSharedTexture.dylib`
- `version.txt`

Each library's install name is `@rpath/lib<name>.dylib` and its run path is `@loader_path`, so the tree works from wherever it is unpacked, and each keeps the ad hoc signature its link gave it. A client links `MikanClientAPI`, `MikanClientCore`, and `MikanSerialization`, links no framework for them, and needs a run path that reaches `lib/`. `cmake --install` installs it beside the application bundle, and `PACKAGE_CLIENT_SDK` writes a `.tar.gz`.

### The libc++ flavor

A shared library's C++ runtime has to match its host's wherever standard library types cross the boundary, and the client API's headers pass strings, vectors, and shared pointers. The default Linux SDK is built with GCC against libstdc++. Unreal Engine on Linux compiles with its bundled clang against libc++, so it needs the SDK built the same way. A client built with clang against libstdc++ links the default SDK.

`tools/BuildClientSdk_LinuxLibcxx.sh [toolchain root]` configures a second tree, `build-libcxx`, with the toolchain file `cmake/toolchains/LinuxClangLibcxx.cmake`, builds `INSTALL_CLIENT_SDK` there without the profiler client, and writes `dist/ClientSDK/Linux64_libcxx`, laid out like the default Linux tree. It needs `deps/` populated, since the tree configures the whole project.

- **The toolchain root** is a clang toolchain that carries its own libc++, named by `MIKAN_LIBCXX_TOOLCHAIN_ROOT`. For Unreal that is `Engine/Extras/ThirdPartyNotUE/SDKs/HostLinux/Linux_x64/<version>/x86_64-unknown-linux-gnu`. Its `libc++.a` and `libc++abi.a` are linked statically into each library, as the engine links them into its own modules. Without a root, clang comes from `PATH` and links the distro's shared libc++, which is what CI does.

- **Each static copy of the runtime is private to its library.** The version script `cmake/toolchains/LinuxClangLibcxxPrivateRuntime.map` binds every `std::` and `__cxxabiv1` name inside the library that links it. Exported, the copies bind to each other symbol by symbol at load, and the first stream setup throws `std::bad_cast` before `main`. This holds because the client libraries pass only header-inlined types between each other (strings, vectors, shared pointers, `std::function`), never a stream or a locale, and throw no exception across a library boundary. A change that does either breaks this flavor and nothing else.

- **`operator new` and `operator delete` stay exported and replaceable.** Unreal replaces them for the whole process with its own allocator. The script leaves them out of its local list, so the host's replacement serves the client libraries too, and a string or shared pointer one side allocates is freed by the same allocator on the other. Bound privately, the first request an Unreal client awaits frees memory through the wrong allocator and crashes.

- **Both modes link with lld.** A self-contained toolchain's GNU `ld` does not search the distro's library folders.

- **`MIKAN_CXX_RUNTIME_LIBCXX`** is set by a compile check in `cmake/Environment.cmake`, and everything that differs keys on it. The SDK tree and package get the `_libcxx` suffix. `MikanCoreApp` leaves Breakpad and the crash handler out, since `libbreakpad_client.a` is a libstdc++ build and a host application brings its own crash handling. The root marks `src/`, `bindings/`, and `thirdparty/` `EXCLUDE_FROM_ALL`, because the editor's prebuilt C++ dependencies are libstdc++ builds, so a bare `cmake --build build-libcxx` builds nothing.

- **A client needs no RTTI.** Unreal's own classes carry no type information on Linux, so a module deriving from them cannot be built with RTTI. The client API therefore tells requests apart by `requestTypeName`, and a client tells events apart by `eventTypeName`, never by `typeid`.

- **No sysroot is set.** The flavor is built against the host's glibc, whichever toolchain compiles it.

- **`build/RfkGenerated` is shared.** The reflection generator's settings name that folder, so both trees write the same generated headers there.

The header list is explicit, so a header reaches clients only by being named there, and the file holds every SDK rule. Its rules belong to two components. `ClientSDK` first clears the tree, so a file dropped from a list does not survive a reinstall, then installs everything but the C# bindings. `ClientSDKCSharp` installs the C# bindings into the existing tree. A `ClientSDK`-only install therefore leaves no C# bindings, and `INSTALL_CLIENT_SDK` runs both in order.

`src/Programs/Tests/ClientSdkConsumer` is a standalone project, never added to the main build, that builds against an installed SDK the way a client does. It compiles each installed header in a translation unit of its own, against only the SDK's `include/` and `thirdparty/Vulkan-Headers` (which `MikanCoreVulkanTypes.h` needs from the client), and links an executable that calls into all three import libraries. A header that includes an unlisted repo header, or a missing import library, fails it. CI installs the SDK and builds the consumer after the test targets.

The release build needs no second tree for the C# bindings. `dotnet` builds `MikanClientCSharp` inside the Ninja tree, and the full install runs the `ClientSDKCSharp` component with every other one. `release.yml` installs the .NET 10 SDK through `actions/setup-dotnet` ahead of the configure.

---

## Symbols

Release builds compile with `/Z7` and link with `/DEBUG:FULL /OPT:REF /OPT:ICF` (`cmake/Environment.cmake`), so every executable and DLL has a PDB while the optimized code stays what a plain Release link produces. The options are directory-scoped on purpose: `cmake/cef_variables.cmake` clears `CMAKE_CXX_FLAGS_RELEASE` under Ninja in the scope where `find_package(CEF)` runs, which would silently drop a flag set that way. `/Z7` rather than `/Zi` because sccache and unity builds need the debug info inside the object file; `thirdparty/CMakeLists.txt` forces `CEF_DEBUG_INFO_FLAG` to the same for `libcef_dll_wrapper`.

`cmake/Symbols.cmake` walks the `src` target tree and installs the PDB of every executable, shared, and module library under `dist/symbols/Win64` (the type filter matters: `$<TARGET_PDB_FILE>` is a generate-time error for OBJECT, static, and utility targets). A crash minidump from a shipped build is only readable against that build's PDBs, which is why every release carries the symbols zip (see [debugging.md](./debugging.md)).

On Linux, Release builds compile with `-gdwarf-4`, directory-scoped for the same reason, so every binary in `build/bin` carries its debug info. DWARF 4 rather than GCC's default of 5 because Breakpad's `dump_syms` does not read the version 5 range lists: it drops every function the optimizer split into a hot and a cold part, and those frames of a stack then print without a source line.

The Linux branch of `cmake/Symbols.cmake` walks the same target tree and adds an install rule per executable, shared, and module library, which runs `cmake/InstallBreakpadSymbols.cmake`. That script runs `dump_syms` on the built binary, files the result under `dist/symbols/Linux64/<name>/<id>/<name>.sym`, which is the layout `minidump_stackwalk` looks symbols up by, and strips the installed copy. The id comes from the binary's build id, which stripping keeps, so one symbol file serves the built binary and the installed one. The rules are declared after every `add_subdirectory`, which is what makes them run after the rules that install the binaries. A rebuild that changes a binary leaves its old symbol folder beside the new one.

macOS takes the same branch and writes `dist/symbols/MacArm64`. A binary there keeps its debug info in the object files it was linked from, so the script first runs `dsymutil` on the built binary and gives `dump_syms` the resulting dSYM, which it then deletes. The installed copy is stripped with `strip -x`, which keeps the global symbols a plugin resolves against. The id comes from the binary's UUID.

---

## CI configuration

`.github/workflows/build-and-test.yml` has eight jobs:

- `changes` (Linux): classifies the diff against `main`. When every change in it is one of the kinds below, the `build`, `build-linux`, `build-macos` and `format-check` jobs are skipped. The rest of `resources/` counts as code because the tests read it, and a picture that is added, deleted or renamed counts because materials and tests name textures by path. A skipped job satisfies a required check, so branch protection is unchanged. `localization-check` and `ai-usage-check` take seconds and run on every change. Pushes to `main` and manual runs always run everything. The translation side is in [localization.md](./localization.md).
	- files under `docs/`
	- Markdown files anywhere
	- translations
	- `credits.txt`, `LICENSE.txt` and `OFL.txt` under `resources/`
	- in-place edits to pictures and PDFs in `resources/textures` and `resources/callibration`

- `ai-disclosure-check` (Linux, no build tree): `python tools/ai_disclosure.py --check`. Fails when a file in the script's scope has no `SPDX-AI-Disclosure` header, or carries one with a value the project does not use.

- `ai-usage-check` (Linux, no build tree): `python tools/token_stats.py --check`. Fails when the README badges or `TOKEN_STATS.md` have drifted from `docs/ai-usage.json`.

- `format-check` (Linux, no build tree): `pipx install clang-format==19.1.5`, then `cmake -P cmake/RunClangFormat.cmake -- --check`. The version matches the 19.1.5 that `InitialSetup_x64.bat` puts in `deps/clang-format`; other major versions format differently.

- `localization-check` (Linux, no build tree): `pip install polib`, then `python tools/localization.py check`. Fails when a committed string table is not what the generator produces from the catalogs, or when a translation breaks a loader rule. See [localization.md](./localization.md).

- `build-linux` (`ubuntu-24.04`, GCC 13): initializes the same submodule list as `build`, installs the distro packages on every run (`InitialSetup.sh --apt --skip-deps`), caches `deps/` keyed on the hash of `InitialSetup.sh` and runs the script on a miss, then configures through `tools/GenerateProjectFiles_Linux.sh` with `-DMIKAN_WITH_GSTREAMER=ON` and ccache as the compiler launcher, so `MikanGStreamerVideo` is built there and a runner without the GStreamer packages fails at configure. It builds `MikanRemoteClient` as a step of its own, which fails if the plugin dropped out of the configure and gives the `MikanCmd` tests the plugin they load, then builds `MikanCmd` and `unit_test_suite_cpp` and runs both suites from the workspace root. It then builds the remaining targets, installs, moves `dist/Linux64` out of the workspace, fails if any installed binary resolves a library into the workspace or not at all, and runs `MikanCmd -runTests` from the moved tree. Last, it starts the installed `Mikan` under Xvfb on Mesa's software renderer (`LIBGL_ALWAYS_SOFTWARE=1`), on a runner with no OpenCL device, and through the automation channel reads `app info`, captures the main window, and quits. The step fails unless the drive and the editor both exit 0 and the capture exists. It also installs the client SDK, moves `dist/ClientSDK/Linux64` out of the workspace, builds `ClientSdkConsumer` against the moved tree, fails if any SDK library resolves into the workspace or not at all, and runs the consumer. It then installs `clang`, `lld`, `libc++-dev`, and `libc++abi-dev`, builds the libc++ flavor of the SDK with them, and puts it through the same relocated consumer check, which also fails if a library names `libstdc++` among its dependencies. After the relocated test run it crashes the installed `MikanCmd` on purpose with `-crash=access` and `-crash=stackoverflow`, and fails unless each leaves a `.dmp` and a `.txt` and `tools/symbolize_minidump.sh` names the crashing function in the crashed thread's stack. The build of the remaining targets includes the three C# projects, and the job runs `unit_test_suite_csharp`. It also fetches the pinned Doxygen into `deps/doxygen` before configuring, runs the API reference renderer's tests, and builds `MikanApiDocs`, writing how much of the API carries a description to the job summary.

- `build-macos` (`macos-15`, arm64, Apple clang): initializes the same submodule list, installs the build tools on every run (`InitialSetup_macOS.sh --brew --skip-deps`), caches `deps/` keyed on the hash of `InitialSetup_macOS.sh`, the Breakpad and Syphon patches, and `tools/macos_extract_gstreamer.py` and runs the script on a miss, then configures through `tools/GenerateProjectFiles_macOS.sh` with ccache as the compiler launcher and `MIKAN_WITH_GSTREAMER=ON`, so a GStreamer that is not found fails the configure. It builds `MikanRemoteClient` as a step of its own, which fails if the plugin dropped out of the configure and gives the `MikanCmd` tests the plugin they load, then builds `MikanCmd` and `unit_test_suite_cpp` and runs both suites from the workspace root. It then builds the remaining targets, which include `Mikan.app`, its helpers, and the C# projects, runs the C# suite, fails if a built binary or a `deps/` library names a Homebrew library as a dependency, and installs. It runs `MikanSharedTextureTest` as a sender and a receiver in two processes for an OpenGL and a Metal sender, including the packed depth and the half float color, then installs the client SDK, moves it out of the workspace, fails if the C# or TypeScript bindings are missing from it, and builds and runs `ClientSdkConsumer` against the moved copy. It checks the installed bundle for the Chromium framework, the five helpers, the resources, GStreamer's scanner and plugins, a signature that verifies, and a clean `tools/macos_check_bundle.py` run. It runs the bundled `MikanCmd -runTests` away from the workspace, then starts the installed editor with `-automationServer`, waits for `app info`, captures the main window, and quits, and fails unless the log shows the network, ARKit, and USB video managers ready. A runner has no camera and no camera access, so the USB manager comes up with an empty list. Last it crashes the built `MikanCmd` with `-crash=access` and `-crash=stackoverflow`, and fails unless each leaves a `.dmp` and a `.txt` and `tools/symbolize_minidump.sh` names the crashing function in the crashed thread's stack. It does not run the C# suite or build the API reference. The job runs on pull requests, pushes to `main`, the weekly run, and manual runs. A push to any other branch skips it, since the branch's pull request builds the same change, so a branch with no pull request needs a manual run (`gh workflow run build-and-test.yml --ref <branch>`).

- `build` (`windows-2025-vs2026`, Visual Studio 2026): initializes only the needed submodules (an explicit list in the workflow's `Init required submodules` step, so a submodule added to `.gitmodules` is added there too or the job fails on its first missing header), caches `deps/` keyed on the hash of `InitialSetup_x64.bat`, runs that script on a cache miss (it installs nothing system-wide, so no GStreamer), and configures with the Ninja generator instead of Visual Studio. Ninja is used specifically so `CMAKE_C/CXX_COMPILER_LAUNCHER=sccache` takes effect (the VS/MSBuild generator ignores compiler launchers). Key configure differences from local:

```
-G "Ninja" -DCMAKE_BUILD_TYPE=Release
-DMIKAN_WITH_GSTREAMER=OFF
-DCMAKE_RUNTIME_OUTPUT_DIRECTORY=%GITHUB_WORKSPACE%\build\bin
-DCMAKE_C_COMPILER_LAUNCHER=sccache -DCMAKE_CXX_COMPILER_LAUNCHER=sccache
-DCMAKE_UNITY_BUILD=ON
```

The deps step fetches libdatachannel, so `MIKAN_WITH_REMOTE_CLIENT` resolves on by `AUTO`. CI then builds `MikanRemoteClient` as a step of its own, which fails if the plugin dropped out of the configure, then `MikanCmd` and `unit_test_suite_cpp`, builds `INSTALL_CLIENT_SDK` and the `ClientSdkConsumer` project against the installed SDK, runs `build\bin\MikanCmd.exe -runTests` (dumping `MikanCmd.log` afterwards) and `build\bin\unit_test_suite_cpp.exe`, builds `unit_test_suite_csharp` and `MikanClientTestCSharp` through `dotnet` (the .NET 10 SDK comes from `actions/setup-dotnet`) and runs the C# suite, crashes `MikanCmd` on purpose with `-crash=access` and requires the report files to appear, and uploads `build\bin` (PDBs included) as an artifact on `main` pushes.

The `build` job keeps that exact name because `main`'s branch protection requires a check called `build`. Moving it into a reusable workflow would rename the check and block every pull request. Its runner comes from the workflow's `vs` input instead. Pushes and pull requests have no input and run on `windows-2025-vs2026`, and a manual run (`gh workflow run build-and-test.yml -f vs=2022`, or the Actions tab) runs the same job on `windows-2022` to check that Visual Studio 2022 still builds. The explicit `windows-2025-vs2026` label is used rather than `windows-2025` or `windows-latest`, which serve the same image today, so that a future relabel cannot change the toolchain unnoticed. `ilammy/msvc-dev-cmd` puts the image's newest Visual Studio on PATH, and sccache keys its cache on the compiler binary, so the two toolchains never share objects.

`.github/workflows/retry-macos.yml` runs when a Build and Test run fails. GitHub cancels a job that no hosted runner picks up, with the annotation "The job was not acquired by Runner of type hosted even after multiple attempts", and macOS runners are the ones that run short. When `build-macos` was cancelled without a runner, the workflow reruns that job alone, up to two times. A `build-macos` that ran and failed is not retried. The workflow does not cover `release.yml`, whose macOS job is rerun by hand.

`.github/workflows/release.yml` runs on a `v*` tag push, on `windows-2025-vs2026` like the test build. It restores the same `deps/` cache, installs the GStreamer MSIs (`tools/InstallGStreamer.bat`, every run, since system-wide installs are never in the cache) and a minimal CUDA toolkit (the `MikanARKitVideo` plugin builds under the GStreamer gate and includes `cuda.h`), checks out `MikanXR/MikanBranding` at a pinned tag into `branding/official` with the `MIKAN_BRANDING_DEPLOY_KEY` deploy key (skipped when the secret is absent, as in a fork, and a tagged run under the `MikanXR` owner fails without it), checks the tag against `src/Editor/AppCore/Version.h`, configures like CI with `MIKAN_WITH_GSTREAMER=ON`, builds the `install` target, runs both suites and the crash check, builds and installs the C# bindings in the second tree described under Client SDK, then runs `PACKAGE_APP`, `PACKAGE_SYMBOLS`, and `PACKAGE_CLIENT_SDK`, and drafts a GitHub release with the three assets. The same three files are also uploaded as the `MikanXR-Release` workflow artifact. A manual run (`workflow_dispatch`) is a dry run: it does everything up to that artifact and skips the tag check and the draft release, so a toolchain or packaging change can be tried without a tag. See [commands.md](./commands.md) for the tagging procedure.

After the draft, the Windows release job builds `MikanApiDocs` and uploads `build/ApiDocs/site/api` as the `MikanXR-ApiDocs` artifact. It comes last so a reference that will not build leaves the release drafted. The `publish-api-docs` job then replaces `docs/mikanxr/reference/api` in `MikanXR/MikanXR.github.io` with that artifact and opens a pull request there, on a branch named for the tag. The site deploys on a push to its `main`, so nothing is published until that pull request is merged, and its own build is the check that the site accepts the pages. This repository's token cannot write to another repository, so the job mints one from the `mikanxr-docs` GitHub App, which is installed on the site repository with contents and pull request write. Its id is the `DOCS_APP_ID` variable and its key the `DOCS_APP_PRIVATE_KEY` secret. The job runs only under the `MikanXR` owner, on a tag push or on a manual run with `site_pull_request=true`, where the pull request is a draft.

Its `release-linux` job runs on `ubuntu-24.04` and does everything through `tools/steamrt/run.sh`, so it builds in the same container a workstation does. It inits the `tools/steamrt` submodule with the others, caches `build-steamrt/deps` keyed on `InitialSetup.sh` and the container definition, fetches dependencies with `--cuda` on a miss, configures with `-DMIKAN_WITH_GSTREAMER=ON -DMIKAN_BUNDLE_RUNTIME=ON -DMIKAN_WITH_REMOTE_CLIENT=ON`, so a release without the remote client plugin fails at configure, builds, installs, and runs the three suites. Inside the Platform image it runs the Platform check, `mikancmd.sh -runTests`, and a crash on purpose that has to leave a `.dmp` and a `.txt`. It packages the app, CUDA, symbols, and client SDK tarballs, uploads them as a workflow artifact, and on a tag push adds them to the draft release the Windows job also writes to.

Its `release-macos` job runs on `macos-15` and builds as the test build's macOS job does, from the same `deps` cache key, with `-DMIKAN_WITH_REMOTE_CLIENT=ON`, so a release without the remote client plugin fails at configure and the bundle is signed and notarized with the plugin inside. It reads five secrets:

- `MACOS_DEVELOPER_ID_P12_BASE64`: the Developer ID Application certificate and its key, as a base64 `.p12`
- `MACOS_DEVELOPER_ID_P12_PASSWORD`
- `MACOS_NOTARY_KEY_P8_BASE64`: the App Store Connect API key, as a base64 `.p8`
- `MACOS_NOTARY_KEY_ID`
- `MACOS_NOTARY_ISSUER_ID`

The certificate is imported into a keychain made for the run, which the job deletes in a step that always runs. The job builds, runs the three suites, installs with `MIKAN_CODESIGN_RELEASE=1` so the installed bundle and the client SDK's libraries are signed for the release, checks the bundle with `tools/macos_check_bundle.py --release`, runs the bundled `MikanCmd -runTests` and `tools/macos_check_editor_start.sh` under the hardened runtime, notarizes and staples, and packages `Mikan_<version>_MacArm64.zip`, the symbols tarball, and the client SDK tarball. A manual run signs and notarizes too, and publishes nothing. With any of the five secrets absent, as in a fork, the bundle is signed ad hoc and not notarized, and a tagged run under the `MikanXR` owner fails.

---

## Gotchas

- Unity build: `CMAKE_UNITY_BUILD=ON` concatenates unrelated translation units, so a transitively included `windows.h` can rewrite a same-named method via macro (e.g. `GetObject` becomes `GetObjectA`) and produce an `LNK2019` far from the actual conflict. Avoid method names that collide with Win32 macros (`GetObject`, `SendMessage`, `CreateWindow`, ...). Files with inclusion-order problems are opted out via `SKIP_UNITY_BUILD_INCLUSION` in `src/Editor/CMakeLists.txt`.

- Unity build, the other direction: a source that forgets an include or a forward declaration still compiles when an earlier source in its unity unit brought the name in, and then breaks when a file is added or removed and the units regroup. `build-and-test.yml` builds `main` with `CMAKE_UNITY_BUILD=OFF` every Monday to catch that, and takes `-f unity=OFF` on a manual run ([commands.md](./commands.md)). A failure there is a source missing a declaration it uses ([standards.md](./standards.md), Files and headers), not a problem with the workflow.

- CEF's `cmake/cef_variables.cmake` sets `CMAKE_CXX_FLAGS`, `CMAKE_CXX_FLAGS_DEBUG` and `CMAKE_CXX_FLAGS_RELEASE` to empty under Ninja, in whichever directory calls `find_package(CEF)`, because CEF's own targets take their flags from `CEF_COMPILER_FLAGS`. `src/Editor/CMakeLists.txt` saves the three before the call and restores them after, or `MikanEditor`, `Mikan` and `MikanCmd` would compile without `/O2`, `/DNDEBUG`, `/EHsc` and `/W4` in CI and release builds. `thirdparty/CMakeLists.txt` leaves them cleared for `libcef_dll_wrapper`. A new directory that calls `find_package(CEF)` and defines Mikan targets needs the same restore.

- The editor's `*/Test/*.cpp` sources stay out of the unity build through `SKIP_UNITY_BUILD_INCLUSION` on the `MIKAN_EDITOR_TEST_SRC` list in `src/Editor/CMakeLists.txt`. Their anonymous namespace helpers repeat names from one test file to the next and would collide in a shared translation unit. A new editor `Test` folder joins that list.

- The C# projects are not CMake `LANGUAGES CSharp` projects, which only the Visual Studio generators support. They are SDK-style project files that `dotnet` builds, so they build under Ninja and on Linux. `MikanClientCSharp` targets `netstandard2.0`, which loads into .NET Framework 4.7.2 hosts and modern .NET alike. `netstandard2.0` does not declare `UnmanagedType.LPUTF8Str`, so `MikanCoreNative.cs` names it by value. The suite targets `net10.0`. `MikanClientTestCSharp` targets `net472` on Windows, where its Direct3D backend is WinForms and SharpDX, and `net10.0` elsewhere with the OpenGL backend alone.

- OpenCV's Windows pack maps `MSVC_VERSION` to a runtime folder only up to 194x (VS2022), so under the VS2026 compiler its `OpenCVConfig.cmake` finds no binaries and OpenCV silently drops out, surfacing later as missing `opencv2/*.hpp` includes. `cmake/ThirdParty.cmake` presets `OpenCV_ARCH`/`OpenCV_RUNTIME` to `x64`/`vc16` for `MSVC_VERSION` 1950 and newer, the only runtime the pack ships.

- The TypeScript binding targets require `npm` on PATH; if it is missing, configuration emits a warning and skips them. They are configured on Windows only, since they run the generator through a batch file wrapper.

- Refureku generated headers land in `build/RfkGenerated/<Library>`. The `*Reflection` custom targets regenerate them before each dependent build.
