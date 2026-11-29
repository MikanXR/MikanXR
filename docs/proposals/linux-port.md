# Proposal: Linux port

The decisions are accepted. Nothing is built. This document records the goal of the Linux port, the decisions it rests on, what a survey of the Windows-only surface found, and the phases in the order they land. The transport research behind the PipeWire decisions is in [linux-shared-texture-transport.md](./linux-shared-texture-transport.md). macOS is out of scope here, and its items stay in [plan.md](../plan.md).

## Goal

Full editor parity on Linux, shipped as a Steam app:

- the `Mikan` editor with its UI, live video sources, and SteamVR tracking
- `MikanCmd` with both test suites and the offline pipelines
- shared texture transport from native Linux clients to the editor
- the editor's composited output reaching OBS
- the client SDK, the C# bindings, and the Unreal plugin on Linux

Windows stays the shipping platform throughout. Every phase lands on main with both test suites passing on both platforms.

## Decisions

### Platform and build

- **Baseline.** Ubuntu 24.04 LTS with its system GCC 13 is the developer and CI baseline. No other distro or compiler is verified.

- **Release build.** Release builds compile inside the Steam Linux Runtime SDK container and bundle every dependency the runtime does not provide, so the depot runs in the runtime on any distro. The runtime's glibc and libraries are older than Ubuntu 24.04's, so distro packages serve development only.

- **Packaging.** A relocatable tarball built from the CMake install tree, with bundled libraries found through relative RPATHs. The same tree is the Steam depot content.

- **Dependencies.** An `InitialSetup.sh` beside `InitialSetup_x64.bat`. It installs distro packages where Ubuntu 24.04 ships a usable version, and fetches pinned upstream binaries or builds from source into `deps/` for the rest. The Windows script is untouched.

- **Landing.** Incremental on main behind platform guards. A Linux CI job arrives with the first milestone, and the set of targets it requires grows with each phase.

- **First milestone linking.** `MikanCmd` links the whole editor, so each Windows-only module gets a Linux implementation file behind its existing interface that reports the feature unavailable. Later phases replace each one. No `MIKAN_ENABLE_*` feature options are added.

### Rendering and window

- **GL context.** EGL on every path. `SDL_HINT_VIDEO_X11_FORCE_EGL` is set before `SDL_Init`, and the context request names GL 4.1 core.

- **GL loader.** glad replaces GLEW on all platforms, since a GLX build of GLEW fails `glewInit()` on an EGL context.

- **Display server.** SDL's X11 backend only, which is XWayland on a Wayland session. Native Wayland is deferred.

- **Backend.** OpenGL stays. The `MikanRenderer` pipeline-state refactor in plan.md is independent of this port.

### Shared texture transport

- **Library.** libpipewire on both sides, with the sender and receiver code owned here. libfunnel is not used.

- **Client paths.** Native Linux clients and the editor's output to OBS. Windows clients under Proton are deferred.

- **Writers.** OpenGL and Vulkan. The D3D11 and D3D12 writers stay Windows only.

- **Frame pairing.** Color, depth, and shadow stay three streams. Each stream's buffer metadata carries the frame index, and the editor's receiver matches the three by index before the compositor consumes them. `PublishCameraRenderTargetTextures` stays on the wire unchanged as the commit signal.

- **Editor output.** A PipeWire video node with premultiplied alpha, which is what obs-pwvideo assumes. The Windows Spout output keeps its current alpha convention.

- **Verification hardware.** One hybrid laptop (Intel HD 630 and GTX 1060 Mobile) covers three cases: Mesa on the Intel GPU, the NVIDIA proprietary driver with sender and receiver on the same GPU, and the memory-buffer fallback across the two. The laptop runs the spike in PRIME `on-demand` mode, where each process picks its GPU through the offload variables. In `nvidia` mode every process renders on the NVIDIA GPU by default, so only the same-GPU NVIDIA case comes without extra setup. Neither mode has been tried against the spike.

### Devices

- **USB video.** A new `MikanV4L2Video` plugin against the V4L2 API, sibling of `MikanWMFVideo`, under the existing plugin module contract.

- **Tracking.** `MikanSteamVR` only, through OpenVR's `linux64` binaries. Monado and OpenXR are not part of this port. Verification uses real devices.

### Runtime services

- **ONNX Runtime.** The CUDA execution provider with CPU fallback. Other GPU vendors are deferred. The pinned 1.20.1 GPU build targets CUDA 12, which the verification laptop's Pascal card (GTX 1060) runs on the 580 driver branch. A later ONNX Runtime that requires CUDA 13 is expected to drop Pascal, so a version bump has to be checked against that card or against new verification hardware. The Pascal cutoff is from memory and not confirmed against NVIDIA's release notes.

- **Crash reports.** Breakpad minidumps, verified through `MikanCmd -crash`.

### Clients

- **C++ SDK.** `MikanClientCore` and `MikanClientAPI` as Linux shared libraries in a `dist/ClientSDK/Linux64` tree beside `Win64`. `MikanClientTestCPP` with `-gl` and `-vk` is the verifying client.

- **C# bindings.** SDK-style projects built with `dotnet`, and a native library name that resolves on both platforms.

- **Unreal plugin.** `MikanXR_UE` on Linux, in its own repo, as the real-engine proof.

## Assumptions

These were chosen while drafting and not put to a decision. Each stands until corrected.

- OpenCV 4.10 is built from source by the setup script. The code needs 4.7 or later for `objdetect/aruco_detector.hpp`, and Ubuntu 24.04 ships 4.6.
- Breakpad is Linux only. The Windows SEH filter and minidump writer stay, so both platforms produce minidump-format files.
- The POSIX replacements for the stub branches are inotify for `DirectoryWatcher`, libcurl for `HttpDownloader`, and Avahi for `ServiceAdvertiser`.
- `LocalizationRemoteFetcher` is ported onto `HttpDownloader` as plan.md already asks, so Linux needs one HTTP implementation.
- Linux CI runs GL through Mesa llvmpipe if `-runTests` needs a context.
- `MikanARKitVideo` keeps its GStreamer path and gets a Linux branch for its CUDA GL interop.

## What the survey found

Read from the repo's own sources. Nothing was compiled on Linux.

### The first milestone is larger than plan.md assumed

`MikanCmd -runTests` skips CEF, ImGui, OpenVR, and the window system at runtime only. The test sources compile into the `MikanEditor` object library, and `MikanCmd` links all of it, so the headless build needs every editor dependency to configure, compile, and link. `unit_test_suite_cpp` links `MikanOnnx` and depends on `MikanSharedTexture`, so it inherits both of their problems.

### CMake

- The Linux branches select the GL and X11 libraries and `ARCH_LABEL`. Every install and post-build copy step has an empty `ELSE()` block.
- These have no Linux path:
	- libharu (hardcoded `.lib` paths)
	- Spout2
	- ONNX Runtime
	- CEF (`CEF_ROOT` is set on Windows only, and `src/Editor/CMakeLists.txt` links `crypt32 dnsapi wintrust shlwapi` unconditionally)
	- CUDA detection
- `add_subdirectory(MikanWMFVideo)` is unconditional.
- `find_package(LUA)` does not find `FindLua.cmake` on a case-sensitive file system.
- `thirdparty/CMakeLists.txt` adds `IxWebSocket`, and the directory is `IXWebSocket`.
- `Environment.cmake` appends `-std=c++14` for GCC and Clang.
- The four `RefurekuSettings.toml` files name `msvc` as the compiler, and Kodgen on Linux links the system libclang.
- The TypeScript and C# binding steps generate `.bat` wrappers.

### Windows-only modules

- `MikanSharedTexture`: Spout over D3D11 and D3D12, the registry, and `ShellExecute`. `VK_USE_PLATFORM_WIN32_KHR` is defined unconditionally.
- `MikanWMFVideo`: Media Foundation, SetupAPI, and `Dbt.h`.
- `MikanOnnx`: `OnnxSession.cpp` always includes `dml_provider_factory.h` and passes a wide model path, where ONNX Runtime on Linux takes `char`.
- `Editor/Interprocess/ServiceAdvertiser.cpp`: `windns.h` with no guard.
- `MikanARKitVideo`: `Cuda/CudaGLInterop.cpp` includes `windows.h` unguarded.
- The editor's `SharedTextureReader.cpp` and `SpoutLogRelay.cpp` include `SpoutLibrary.h`.

### Stub branches

These compile on Linux and do nothing, so the tests that reach them fail:

- `DirectoryWatcher`
- `HashUtils::sha256File`
- `HttpDownloader`
- `LocalizationRemoteFetcher`
- `CrashHandler`

### Source-level breaks

- `strncpy_s` in 16 files and `localtime_s` in 3, all unguarded.
- `__debugbreak()` unguarded in `GlGraphicsContext.cpp` and `SerializationVisitor.cpp`.
- Include case mismatches: `COlliderComponent.h`, `IMKWireframeMesh.h`, and `IxWebSocket/IxNetSystem.h`.
- Backslash include paths in `SpoutDX.h`.

### Already portable

- `MikanDMX`, `MikanClientCore`, `MikanMath`, and `MikanWindow` have working POSIX branches, and the export headers have visibility macros.
- `AutomationSocket.cpp` and `LuaDebugSocket.cpp` have POSIX branches.
- `MikanGStreamerVideo` is portable. `MovieDecoder` uses the FFmpeg backend, and `MovieWriter` lists `CAP_MSMF` first and falls back to FFmpeg.
- `cmake/FindOpenVR.cmake` has a `linux64` path. Only the editor's copy step names `bin/win64/openvr_api.dll`.
- `ClientCodeGen` is plain C++.

### Dependencies

| Dependency | Windows version | Linux source |
|---|---|---|
| SDL2, SDL2_image, SDL2_ttf | 2.30.10, 2.8.8, 2.24.0 | distro package |
| OpenCV | 4.10.0 | source build, since the distro ships 4.6 |
| GLEW | 2.2.0 | replaced by glad |
| Spout2 | 2.007h | none, replaced by PipeWire |
| easy_profiler | 2.1.0 | source build |
| DXC | 1.9.2607 | distro package or upstream release |
| clang-format | 19.1.5 | pip, as CI does today |
| libharu | 2.4.5 | distro package |
| CEF | 145.0.27 | upstream Linux tarball |
| ONNX Runtime | 1.20.1 DirectML | upstream Linux GPU release |
| OpenVR | submodule | `linux64` binaries in the submodule |

The distro column describes development builds. A release build bundles whatever the Steam Linux Runtime lacks, and which packages that covers is settled in the first milestone.

### C#

The bindings, their tests, and `MikanClientTestCSharp` use CMake's `LANGUAGES CSharp`, which only the Visual Studio generators support, so they are skipped under Ninja today. `MikanClientTestCSharp` targets .NET Framework 4.7.2 with SharpDX and stays Windows only. `MikanCoreNative.cs` uses `[DllImport("MikanClientCore.dll")]`.

## Phases

Each phase lands on main and ends with both test suites passing on Windows and on the Linux CI job.

1. **Headless build.** Done when the Linux CI job builds `MikanCmd` and `unit_test_suite_cpp` and both suites pass.
	- `InitialSetup.sh`
	- the CMake Linux branches, install rules, and post-build copies
	- the source-level fixes
	- Refureku generating under GCC with the system libclang
	- unavailable-reporting Linux implementations for shared texture, USB video, and service advertising
	- ONNX Runtime on the CPU provider
	- POSIX `DirectoryWatcher`, `sha256File`, and `HttpDownloader`
	- one compile inside the Steam Linux Runtime SDK, to confirm the compiler and glibc fit before the dependency choices harden

2. **Transport spike.** Done when the transport proposal is revised from measured behavior on all three GPU cases. A standalone prototype outside the editor, not shipped code.
	- OpenGL and Vulkan senders
	- an EGL receiver importing DMA-BUFs as `GL_TEXTURE_2D`
	- format and modifier negotiation over libpipewire
	- the frame index in buffer metadata
	- the memory-buffer fallback

3. **Windowed editor.** Done when `Mikan` runs on an X11 session with its panels, node editors, and browser windows working.
	- glad in place of GLEW on both platforms
	- the EGL context and the GL 4.1 core request
	- CEF's Linux binary and helper process
	- ImGui with multi-viewports

4. **Video sources.** Done when a USB camera calibrates through the lens intrinsics flow and a phone streams through the ARKit source.
	- `MikanV4L2Video`
	- `MikanGStreamerVideo` verified
	- the `MikanARKitVideo` Linux branch
	- `MovieWriter`'s backend order

5. **Production transport.** Done when `MikanClientTestCPP` composites through the editor with `-gl` and `-vk`, and OBS shows the editor's output through obs-pwvideo. The wire-protocol rules apply if the contract changes.
	- the PipeWire backend behind `SharedTextureWriter.h` and `SharedTextureReadAccessor`
	- the editor's premultiplied output node
	- the `dist/ClientSDK/Linux64` tree

6. **SteamVR.** Done when live poses from real devices drive a calibrated camera in the editor.

7. **ONNX on CUDA and crash reports.** Done when the depth, matte, and lighting models run on the CUDA provider with CPU fallback, and `MikanCmd -crash` writes a minidump that symbolizes in Linux CI.

8. **Client bindings.** Done when a C# client and the Unreal plugin each connect and composite on Linux.
	- SDK-style C# projects under `dotnet`
	- the portable native library name
	- `MikanXR_UE` on Linux

9. **Steam release.** Done when a release build from the Steam Linux Runtime SDK runs from a Steam depot.
	- the bundled-library tarball
	- a Linux job in `release.yml`
	- the depot layout

## Deferred

Each is tracked in [plan.md](../plan.md).

- Windows clients under Proton, which need a Spout to PipeWire bridge.
- Native Wayland.
- GPU execution providers for vendors other than NVIDIA.

## Open questions

- [ ] Which editor dependencies the Steam Linux Runtime already provides, and so which the release build bundles. Answered by the first milestone's compile inside the SDK.
- [ ] How the Linux tarball reaches the Steam package. MikanLauncher's Package action assembles the package from the release zips its `components.json` pins, and it has no Linux path yet.
