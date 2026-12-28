<!--
SPDX-AI-Disclosure: ai-generated
SPDX-AI-Provider: Anthropic
-->

# Proposal: Linux port

The decisions are accepted, and phases 1 to 7 are in, from the headless build through GPU inference, hardware video decode, and crash reports. This document records the goal of the Linux port, the decisions it rests on, what is still Windows only, and the phases in the order they land. The build as it stands is described in [build.md](../reference/build.md). The transport research behind the PipeWire decisions is in [linux-shared-texture-transport.md](./linux-shared-texture-transport.md). macOS is out of scope here, and has its own proposal in [macos-port.md](./macos-port.md).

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

- **Release build.** Release builds compile inside the SDK container of Steam Linux Runtime 4.0 (steamrt4, Debian 13), the runtime link-engine and MikanStudio build for, and bundle every dependency the runtime does not provide, so the depot runs in the runtime on any distro. Its glibc is newer than Ubuntu 24.04's, so a release binary does not run on the development baseline outside the runtime.

- **Packaging.** A relocatable tarball built from the CMake install tree, with bundled libraries found through relative RPATHs. The same tree is the Steam depot content.

- **Dependencies.** An `InitialSetup.sh` beside `InitialSetup_x64.bat`. It installs distro packages where Ubuntu 24.04 ships a usable version, and fetches pinned upstream binaries or builds from source into `deps/` for the rest. The Windows script is untouched.

- **Landing.** Incremental on main behind platform guards. A Linux CI job arrives with the first milestone, and the set of targets it requires grows with each phase.

- **First milestone linking.** `MikanCmd` links the whole editor, so each Windows-only module gets a Linux implementation behind its existing interface that reports the feature unavailable. Later phases replace each one. No `MIKAN_ENABLE_*` feature options are added.

### Rendering and window

- **GL context.** EGL on every path, GL 4.1 core. On X11 SDL creates a plain window and the window layer creates the EGL surface and context on it. SDL 2.30.0's own EGL path, `SDL_HINT_VIDEO_X11_FORCE_EGL`, fails to create a window on the NVIDIA driver.

- **GL loader.** glad on Linux, since a GLX build of GLEW fails `glewInit()` on an EGL context. Both loaders sit behind one header, `MkGL.h`. Windows keeps GLEW until the swap can be made and tested on a Windows machine, because it changes the client SDK's runtime files.

- **Display server.** SDL's X11 backend only, which is XWayland on a Wayland session. Native Wayland is deferred.

- **Backend.** OpenGL stays. The `MikanRenderer` pipeline-state refactor in plan.md is independent of this port.

### Shared texture transport

- **Library.** libpipewire on both sides, with the sender and receiver code owned here. libfunnel is not used.

- **Client paths.** Native Linux clients and the editor's output to OBS. Windows clients under Proton are deferred.

- **Writers.** OpenGL and Vulkan. The D3D11 and D3D12 writers stay Windows only.

- **Frame pairing.** Color, depth, and shadow stay three streams. Each stream's buffer metadata carries the frame index, and the editor's receiver matches the three by index before the compositor consumes them. `PublishCameraRenderTargetTextures` stays on the wire unchanged as the commit signal.

- **Links and receive thread.** The editor makes its own PipeWire links from the registry, and takes buffers in PipeWire's realtime callback. The spike found the session manager links an orphaned receiver to the webcam, and that receiving on the main loop loses buffers with more than one stream.

- **Editor output.** A PipeWire video node with premultiplied alpha, which is what obs-pwvideo assumes. The Windows Spout output keeps its current alpha convention.

- **Verification hardware.** One hybrid laptop (Intel HD 630 and GTX 1060 Mobile) covers three cases: Mesa on the Intel GPU, the NVIDIA proprietary driver with sender and receiver on the same GPU, and the memory-buffer fallback across the two. The spike reached all three from one session in PRIME `nvidia` mode, with each headless program opening its GPU by render node.

### Devices

- **USB video.** A new `MikanV4L2Video` plugin against the V4L2 API, sibling of `MikanWMFVideo`, under the existing plugin module contract.

- **Tracking.** `MikanSteamVR` only, through OpenVR's `linux64` binaries. Monado and OpenXR are not part of this port. Verification uses real devices.

### Runtime services

- **ONNX Runtime.** The CUDA execution provider with CPU fallback. Other GPU vendors are deferred. The pinned 1.20.1 GPU build targets CUDA 12, which the verification laptop's Pascal card (GTX 1060) runs on the 580 driver branch. A later ONNX Runtime that requires CUDA 13 is expected to drop Pascal, so a version bump has to be checked against that card or against new verification hardware. The Pascal cutoff is from memory and not confirmed against NVIDIA's release notes. cuDNN 9.5 and the CUDA 12.4 libraries run all three models on that card.

- **Crash reports.** In. Breakpad minidumps, verified through `MikanCmd -crash` and symbolized in CI.

### Clients

- **C++ SDK.** `MikanClientCore` and `MikanClientAPI` as Linux shared libraries in a `dist/ClientSDK/Linux64` tree beside `Win64`. `MikanClientTestCPP` with `-gl` and `-vk` is the verifying client.

- **C# bindings.** In. SDK-style projects built with `dotnet` on both platforms, and imports that name `MikanClientCore` with no extension, which each runtime resolves to its platform's library. `MikanClientTestCSharp` with `-gl` is the verifying client.

- **Unreal plugin.** `MikanXR_UE` on Linux, in its own repo, as the real-engine proof.

## Assumptions

These were chosen while drafting and not put to a decision. Each stands until corrected.

- Breakpad is Linux only. The Windows SEH filter and minidump writer stay, so both platforms produce minidump-format files.
- Avahi is the DNS-SD registration behind `ServiceAdvertiser` on Linux.
- `MikanARKitVideo` keeps its GStreamer path. On Linux it is built with its software decode tier in phase 4, and gets a Linux branch for its CUDA GL interop with phase 7's CUDA.

## What is still Windows only

Phase 1 closed the build system, source-level, and stub findings of the survey that preceded it. What remains is feature work, each item behind an interface that already reports it unavailable on Linux.

- **Shared textures.** `MikanSharedTexture` is Spout over D3D11 and D3D12. On Linux its OpenGL and Vulkan writers and its receiver are built on PipeWire, and the editor's output is a node OBS reads through obs-pwvideo. With client and editor on different GPUs the transport falls to memory copies, which the spike measured at 7 to 14 ms per 1080p stream, so that arrangement is a degraded case.

- **USB video.** In. `MikanV4L2Video` is the Linux backend, where `MikanWMFVideo` is Media Foundation and is not built.

- **Service advertising.** In. The DNS-SD registration is written against `windns.h` on Windows and against the Avahi daemon on Linux.

- **Install and packaging.** Every install rule and post-build copy has an empty Linux branch.

- **C#.** In. The bindings, their tests, and `MikanClientTestCSharp` are `dotnet` projects. The test client keeps its Direct3D backend on Windows and has an OpenGL backend everywhere.

- **Bindings codegen.** In. The TypeScript and C# codegen targets run `ClientCodeGen` directly on both platforms.

### Dependencies

| Dependency | Windows | Linux |
|---|---|---|
| SDL2, SDL2_image, SDL2_ttf | 2.30.10, 2.8.8, 2.24.0 prebuilt | distro packages |
| OpenCV | 4.10.0 prebuilt | 4.10.0 source build, since the distro ships 4.6 |
| GLEW | 2.2.0 prebuilt | none, replaced by the vendored glad |
| Spout2 | 2.007h | none, replaced by PipeWire in phase 5 |
| easy_profiler | 2.1.0 prebuilt | 2.1.0 source build |
| libharu | 2.4.5 static | distro package, 2.3.0 |
| Lua | 5.4 vendored | distro package, 5.4 |
| libclang, for the reflection generator | 23.1.2 vendored in Kodgen | distro package, 18 |
| CEF | 145.0.27 | the same build's Linux tarball |
| ONNX Runtime | 1.20.1 DirectML | 1.20.1 GPU for Linux, from the same NuGet feed |
| CUDA 12.4 and cuDNN 9.5 libraries | none | NVIDIA's redistributable archives, fetched with `--cuda` |
| OpenVR | submodule | `linux64` binaries in the submodule |
| Breakpad | none | `v2026.07.24` source build, for the client library and two tools |
| CUDA driver API headers | an installed CUDA Toolkit, 13.0 or newer | the CUDA 13.0 runtime archive's headers |
| DXC | 1.9.2607 | the same release's Linux archive, trimmed to the compiler and its two libraries |
| .NET SDK, for the C# bindings | 10, through winget | `dotnet-sdk-10.0`, distro package |

The reflection generator calls only functions libclang has carried for many releases, so the older system library serves the headers Kodgen vendors.

The Linux column describes development builds. A release build bundles whatever the Steam Linux Runtime lacks.

## Phases

Each phase lands on main and ends with both test suites passing on Windows and on the Linux CI job.

1. **Headless build.** In. `MikanCmd`, `Mikan`, and `unit_test_suite_cpp` build on Ubuntu 24.04, both suites pass, and the `build-linux` CI job enforces it. `Mikan` links and has not been run.

2. **Transport spike.** In. A standalone prototype measured zero-copy DMA-BUF transfer over PipeWire on both GPUs from OpenGL and Vulkan senders, the frame index in buffer metadata, three-stream matching, and the memory fallback. The results and what they changed are in [linux-shared-texture-transport.md](./linux-shared-texture-transport.md).

3. **Windowed editor.** In. Done when `Mikan` runs on an X11 session with its panels, node editors, and browser windows working.
	- glad in place of GLEW on Linux, behind the one GL header
	- the EGL surface and GL 4.1 core context created on SDL's X11 window, with swap and the secondary windows' shared contexts
	- CEF's Linux binary and helper process
	- ImGui with multi-viewports
	- the Linux install rules and post-build copies, which the editor is the first to need for CEF's resources

4. **Video sources.** In, apart from the checks by hand that `plan.md` lists. Done when a USB camera calibrates through the lens intrinsics flow and a phone streams through the ARKit source.
	- `MikanV4L2Video`
	- `MikanGStreamerVideo` verified
	- the `MikanARKitVideo` Linux branch
	- `MovieWriter`'s backend order
	- the Avahi registration behind `ServiceAdvertiser`, which is how the phone finds the editor

5. **Production transport.** In, apart from the items `plan.md` lists. Done when `MikanClientTestCPP` composites through the editor with `-gl` and `-vk`, and OBS shows the editor's output through obs-pwvideo. The wire-protocol rules apply if the contract changes.
	- the PipeWire backend behind `SharedTextureWriter.h` and `SharedTextureReadAccessor`
	- registry-driven linking and the realtime receive path
	- writer synchronization, which is a fence the PipeWire loop watches
	- the check against an OBS new enough for obs-pwvideo, which the spike could not run
	- the editor's premultiplied output node
	- the `dist/ClientSDK/Linux64` tree

6. **SteamVR.** In, apart from the items `plan.md` lists. Done when live poses from real devices drive a calibrated camera in the editor.

7. **ONNX on CUDA and crash reports.** In, apart from the items `plan.md` lists. Done when the depth, matte, and lighting models run on the CUDA provider with CPU fallback, the ARKit plugin's hardware decode tier builds and runs on Linux, and `MikanCmd -crash` writes a minidump that symbolizes in Linux CI.

8. **Client bindings.** In, apart from the items `plan.md` lists. A C# client and the Unreal plugin each connect and publish on Linux with no copy. Unreal's C++ runtime is libc++, so the plugin links a second flavor of the client SDK built against it (`build.md`). Neither client's layer has been looked at in a composite.
	- SDK-style C# projects under `dotnet`, in
	- the portable native library name, in
	- `MikanXR_UE` on Linux

9. **Steam release.** In, apart from the items `plan.md` lists. The release tree, its tarballs, and the `release-linux` job are in (`build.md`), and the tree runs inside Steam Linux Runtime 4.0: the editor reaches its main menu, connects to SteamVR, and takes a host client's frames with no copy, started from a Steam library entry. It has not been installed from a depot.
	- the bundled-library tarball, in
	- a Linux job in `release.yml`, in, passing as a manual dry run
	- the depot layout: the main tarball is the depot, and the CUDA tarball a second, optional one

## Deferred

Each is tracked in [plan.md](../plan.md).

- Windows clients under Proton, which need a Spout to PipeWire bridge.
- Native Wayland.
- GPU execution providers for vendors other than NVIDIA.

## Open questions

- [ ] How the Linux tarball reaches the Steam package. MikanLauncher's Package action assembles the package from the release zips its `components.json` pins, and it has no Linux path yet.
