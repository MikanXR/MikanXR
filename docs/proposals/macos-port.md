# Proposal: macOS port

The decisions below are accepted and no phase has started. This document records the goal of the macOS port, the decisions it rests on, the assumptions made while drafting, what each phase delivers, and what is deferred. It follows the shape of [linux-port.md](./linux-port.md), whose landing rules and module seams it reuses. The build as it stands is described in [build.md](../reference/build.md).

## Goal

A windowed editor shipped to macOS users, with every feature except SteamVR tracking:

- the `Mikan` editor as a `Mikan.app` bundle, with its UI, live video sources, and the phone as its tracked camera
- `MikanCmd` with both test suites and the offline pipelines
- shared texture transport from native macOS clients to the editor
- the editor's composited output reaching OBS
- the client SDK, the C# bindings, the Unreal plugin, and the Unity package on macOS

OpenVR has no macOS runtime, so `MikanSteamVR` is not part of this port and nothing replaces it.

Windows and Linux stay the shipping platforms throughout. Every phase lands on main with both test suites passing on all three platforms.

## Decisions

### Platform and build

- **Architecture.** arm64 only. Intel Macs are unsupported, and no universal binary is built.

- **Minimum OS.** macOS 14 is the deployment target of the app and of every dependency built or fetched for it. The verification machine runs macOS 27.2, so versions between the two are built for and not run.

- **Dependencies.** A macOS setup script beside `InitialSetup_x64.bat` and `InitialSetup.sh`. Homebrew installs build tools only. Every linked library is a pinned upstream binary or a source build into `deps/` at the deployment target, so a development build and a release build link the same binaries. Homebrew's own libraries are not linked, since they are built for the host's macOS version with absolute install names and do not bundle into a shipped app.

- **Reflection.** The reflection generator links the `libclang.dylib` in Xcode's toolchain, the one built for the SDK's headers. No LLVM release is fetched.

- **Landing.** Incremental on main behind platform guards. A `build-macos` CI job on a GitHub-hosted arm64 runner arrives with the first milestone, and the set of targets it requires grows with each phase.

- **First milestone linking.** As on Linux, each module with no macOS implementation yet gets one behind its existing interface that reports the feature unavailable. No `MIKAN_ENABLE_*` feature options are added.

### Rendering and window

- **Backend.** Apple's OpenGL 4.1 core profile, through SDL's Cocoa path, and the editor ships on it. Apple has deprecated OpenGL since macOS 10.14 and still provides it: a probe on macOS 27.2 with the 27.3 SDK got a `4.1 Metal - 91.7` core context with GLSL 4.10 on an M3 Max. The `MikanRenderer` pipeline-state refactor and any Metal or Vulkan backend stay separate items in [plan.md](../plan.md), taken up if Apple removes OpenGL.

- **GL loader.** The vendored glad, as on Linux. It is generated for `gl:core=4.1` with `GL_KHR_debug`, so the Linux build already proves the editor calls nothing past GL 4.1. macOS has no `KHR_debug`, and the null-checking helpers in `GlDebug.h` do nothing there.

- **Shaders.** The shaders are `#version 330 core`, except the built-in ones in `GlLineRenderer.cpp` and `GlShaderCache.cpp`, which are `#version 410`. Both fit the profile. None has been compiled by Apple's GLSL compiler, which is the first thing the windowed editor phase finds out.

- **Retina.** High-DPI windows. The framebuffer is in pixels, ImGui scales its fonts and layout by the display's backing scale, and viewport and mouse math keep window units apart from pixels. Windows and Linux render one framebuffer pixel per window unit today, so this includes an audit of every place that assumes the two are equal.

### Shared texture transport

- **Library.** Syphon in both directions. Each client buffer is a Syphon server named the way a Spout sender is named on Windows, and the editor's output is a Syphon server too.

- **Frame pairing.** As on Windows. A Spout sender carries no frame index, and `PublishCameraRenderTargetTextures` over the websocket is what pairs the senders' contents with a video frame. Syphon has no per-buffer metadata either, and needs none. The wire contract does not change.

- **Writers.** Metal and OpenGL. `SharedClientGraphicsApi::Metal` is already in the enum with nothing behind it. Vulkan through MoltenVK is deferred.

- **Receiver.** The editor reads each server's IOSurface as an OpenGL texture. `CGLTexImageIOSurface2D` binds an IOSurface to a rectangle texture only, so the receive path copies into a 2D texture, as the PipeWire path copies from its imported buffer.

- **Editor output.** A Syphon server, which OBS reads with its own Syphon source.

### Devices

- **Tracking.** The phone only. `MikanARKitVideo` already delivers a pose with each video frame, so a tracked camera on macOS is a phone running MikanARStreamer. USB and network cameras are static, calibrated once with no tracker. No tracking plugin is written for this port.

- **Phone decode.** The plugin keeps its GStreamer pipeline. VideoToolbox's `vtdec` decodes in hardware and hands NV12 frames in system memory, which the software tier converts to packed BGR and uploads as it does on the other platforms. The CUDA interop tier is not built. Measured at 1920x1440 and 60 fps on an M3 Max, the decode holds the frame rate and the conversion to BGR costs about 0.6 of a core. A tier that uploads the two NV12 planes, or keeps decoded frames on the GPU, is built only if that cost is judged too high.

- **USB video.** A new AVFoundation plugin, sibling of `MikanWMFVideo` and `MikanV4L2Video`, under the existing plugin module contract. It lists, opens, and streams cameras through a capture session, Continuity Camera devices included. A USB camera is identified by its vendor id, product id, and serial number, so a saved source finds its camera on any port. A camera with no serial number, the built-in camera, and a Continuity Camera use AVFoundation's id.

- **Camera controls.** AVFoundation on macOS exposes almost no controls for an external UVC camera. The plugin carries a small IOKit USB layer that sends UVC control requests for exposure, gain, white balance, and focus, since an auto exposure that drifts undermines calibration and keying.

### Runtime services

- **ONNX Runtime.** The pinned 1.20.1, whose arm64 macOS build carries the CoreML execution provider, with CPU fallback. CoreML takes the subgraphs it supports and leaves the rest on the CPU, so the phase's done condition includes a measurement of each model against a CPU-only run. A model that is slower or wrong on CoreML is pinned to the CPU.

- **Crash reports.** Breakpad, as on Linux, so all three platforms write minidump files and macOS reuses the source build, `dump_syms`, and the symbolizing CI step. `MikanCmd -crash` runs on arm64 macOS in the first phase. That check passes for a bad access, an abort, and a stack overflow. The stack overflow case needs one patch to Breakpad's stack copy, which the setup script applies. Breakpad's macOS handler is in maintenance, and Crashpad is the alternative if it stops working on a later macOS.

- **Remote clients.** `MikanRemoteClient` reports unavailable on macOS. Receiving on a platform other than Windows is one deferred item shared with Linux.

### Clients

- **C++ SDK.** `MikanClientCore` and `MikanClientAPI` as macOS dynamic libraries in a tree under `dist/ClientSDK` beside `Win64` and `Linux64`. `MikanClientTestCPP` is the verifying client, with `-gl` for the OpenGL writer and a new `-metal` backend for the Metal writer.

- **C# bindings.** `MikanClientCSharp` and `MikanClientTestCSharp -gl` under `dotnet`, as on Linux. The native import already names `MikanClientCore` with no extension.

- **Unreal plugin.** `MikanXR_UE` on Unreal's Metal RHI, in its own repo, proven in its Unreal 5.8 test project.

- **Unity package.** `MikanXR_Unity` with KlakSyphon in place of KlakSpout on macOS, in its own repo. Its Windows hosts, VNyan and Warudo, have no macOS builds, so the proof is a bare test project on Unity 2022.3 with the built-in render pipeline on Metal.

### Packaging and release

- **Bundle.** `Mikan.app`, with the identifier `org.mikanxr.mikan`, which CEF requires in any case for its helper processes. The helpers run under Chromium's sandbox.

- **Distribution.** A signed and notarized download attached to the GitHub release, as the Windows installer is. A Steam depot and a macOS MikanLauncher are deferred, since MikanTrack and MikanStudio have no macOS builds for the launcher to start.

- **Signing.** A Developer ID Application certificate from the MikanXR Project, LLC Apple Developer team. The macOS job in `release.yml` signs with the hardened runtime, notarizes, and staples, from secrets held in GitHub Actions. No release depends on a developer's machine.

## Assumptions

These were chosen while drafting and not put to a decision. Each stands until corrected.

- GStreamer comes from the official macOS framework package, unpacked into `deps/` without a system install.
- `MikanGStreamerVideo` builds on macOS, with `vtenc_h264` as its hardware encoder tier.
- The system's Bonjour API is the DNS-SD registration behind `ServiceAdvertiser`, which is how the phone finds the editor.
- Depth and shadow travel through Syphon with the packing the Spout writers use, since a Syphon server carries one 8-bit four-channel surface.
- Syphon is built from source for the deployment target.
- Objective-C++ is confined to private `.mm` files behind the existing interfaces. The build is Ninja with Apple clang.
- The client SDK tree is named `dist/ClientSDK/MacArm64`.
- `MikanCmd` and the plugins ship inside `Mikan.app`.
- `MovieWriter` encodes H.264 through VideoToolbox.
- Development happens in a checkout on the Mac, with CI as the gate for the other two platforms.

## Prerequisites

These are steps for the maintainer, outside the repo.

- [ ] Add the Developer ID Application certificate and the App Store Connect API key to the repo's Actions secrets. Both exist, and the release phase names the secrets.
- [x] Install Homebrew on the Mac. Needed by the first phase.
- [ ] Install Unreal 5.8 and Unity 2022.3 on the Mac. Needed by the clients phase.

## What macOS does not have yet

The Linux port left each platform-bound module behind an interface with an implementation that reports the feature unavailable. macOS starts from those and replaces each one, apart from the two that stay unavailable.

- **Shared textures.** `MikanSharedTexture` is Spout on Windows and PipeWire on Linux. macOS gets Syphon writers and a Syphon receiver.

- **USB video.** `MikanWMFVideo` is Media Foundation and `MikanV4L2Video` is V4L2. Neither is built on macOS.

- **Phone decode.** The hardware tier of `MikanARKitVideo` is NVIDIA's decoder with CUDA GL interop. macOS gets `vtdec` on the software tier's upload path.

- **Tracking.** `MikanSteamVR` stays unavailable.

- **Remote clients.** `MikanRemoteClient` stays unavailable until the deferred receive path exists.

- **ONNX.** DirectML on Windows and CUDA on Linux. macOS gets CoreML.

- **Service advertising.** Written against `windns.h` on Windows and the Avahi daemon on Linux.

- **GL context.** Linux creates its own EGL context on SDL's X11 window. macOS has no EGL, and uses the SDL binding in `SdlGlBinding_Sdl.cpp`, whose macOS branch asks for the 4.1 core profile and has not run yet.

- **Install and packaging.** No install rule builds an app bundle.

### Dependencies

The macOS column is the plan, not a record, apart from the rows the headless build already uses.

| Dependency | Windows | Linux | macOS |
|---|---|---|---|
| SDL2, SDL2_image, SDL2_ttf | prebuilt | distro packages | the Windows versions, source builds |
| OpenCV | 4.10.0 prebuilt | 4.10.0 source build | 4.10.0 source build |
| GL loader | GLEW 2.2.0 | vendored glad | vendored glad |
| Shared textures | Spout2 2.007h | PipeWire | Syphon, source build |
| libclang, for the reflection generator | vendored in Kodgen | distro package | Xcode's toolchain |
| CEF | 145.0.27 | the same build's Linux tarball | the same build's macOS arm64 tarball |
| ONNX Runtime | 1.20.1 DirectML | 1.20.1 GPU for Linux | 1.20.1 for macOS arm64, with CoreML |
| OpenVR | submodule | `linux64` binaries | none |
| Breakpad | none | `v2026.07.24` source build | the same source build |
| .NET SDK, for the C# bindings | 10 | 10 | 10 |

## Phases

Each phase lands on main and ends with both test suites passing on Windows, on the Linux CI job, and on the macOS CI job.

1. **Headless build.** In. Done when `MikanCmd`, `Mikan`, and `unit_test_suite_cpp` build on macOS 14 or newer for arm64, both suites pass, the `build-macos` CI job enforces it, and `MikanCmd -crash` writes a minidump that symbolizes.
	- the macOS setup script and its pinned dependencies
	- the reflection generator on Xcode's libclang
	- unavailable-reporting implementations for whatever does not link
	- the Breakpad branch of `CrashHandler.cpp`

2. **Windowed editor.** In. Done when `Mikan.app` runs with its panels, node editors, and browser windows working on a Retina display.
	- the GL 4.1 core context through SDL, which the editor's own secondary windows reuse
	- every shader through Apple's GLSL compiler
	- the app bundle, with CEF's framework and helper apps
	- high-DPI windows and the audit of window units against pixels
	- ImGui with multi-viewports
	- the macOS install rules

3. **Video sources.** In. Done when a USB camera calibrates through the lens intrinsics flow with its exposure held by the UVC layer, and a phone streams video and poses through the ARKit source.
	- the AVFoundation plugin and its UVC control layer
	- camera and local network permission prompts and their usage strings
	- GStreamer in `deps/`, and `MikanGStreamerVideo` verified
	- the `vtdec` tier of `MikanARKitVideo`, with its cost measured
	- `MovieWriter`'s backend order
	- the Bonjour registration behind `ServiceAdvertiser`

4. **Shared texture transport.** Done when `MikanClientTestCPP` composites through the editor with `-gl` and `-metal`, and OBS shows the editor's output through its Syphon source.
	- the Syphon backend behind `SharedTextureWriter.h` and the receiver
	- the Metal writer and the OpenGL writer
	- the `-metal` backend of `MikanClientTestCPP`
	- the editor's Syphon output
	- the macOS client SDK tree

5. **ONNX on CoreML.** Done when the depth, matte, and lighting models run with CoreML and CPU fallback, each measured against a CPU-only run, with any model that loses pinned to the CPU.

6. **Client bindings.** Done when a C# client, the Unreal plugin, and the Unity package each connect and publish on macOS, and each one's layer is seen in a composite.
	- `MikanClientCSharp` and `MikanClientTestCSharp -gl` under `dotnet`
	- `MikanXR_UE` on Unreal 5.8's Metal RHI
	- `MikanXR_Unity` with KlakSyphon, and its Unity 2022.3 test project

7. **Release.** Done when the macOS job in `release.yml` attaches a signed, notarized, and stapled `Mikan.app` to a release, and that download opens on a Mac with no Gatekeeper override.
	- the hardened runtime and the entitlements CEF's helpers need
	- every bundled library and plugin signed
	- symbol files written and the binaries stripped

## Deferred

Each is tracked in [plan.md](../plan.md).

- A Vulkan writer through MoltenVK.
- A Steam depot and a macOS MikanLauncher.
- Receiving remote clients, together with Linux.
- A phone decode tier that skips the conversion to BGR, if its measured cost is judged too high.

## Open questions

- [ ] Which alpha convention OBS's Syphon source expects from the editor's output. The Linux node is premultiplied because obs-pwvideo assumes it, and the Windows Spout output keeps its own convention.
- [ ] What the Spout output's labels read on macOS. The same question is open for Linux, where the component publishes a PipeWire node under strings that say Spout.
