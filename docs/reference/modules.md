<!--
SPDX-AI-Disclosure: ai-generated
SPDX-AI-Provider: Anthropic
-->

# Modules

Architectural map of the MikanXR source tree: every CMake target under `src/`, what it wraps, and which direction the dependencies point. Directory layout is covered in [layout.md](./layout.md), build invocations in [build.md](./build.md), the request/response protocol in [wire-protocol.md](./wire-protocol.md), and code style in [standards.md](./standards.md).

---

## Dependency shape

`src/CMakeLists.txt` steps into four subtrees in order: `Libraries`, `Plugins`, `Programs`, `Editor`.

- `src/Libraries` sits at the bottom. Each library is its own DLL except `MikanAudio`, `MikanDMX` and `MikanOnnx`, which are static libs. `MikanUtility` and `MikanSerialization` have no in-repo dependencies; everything else stacks on top of them.

- `src/Plugins` are DLLs that link only low-level libraries (`MikanCoreApp`, `MikanUtility`, sometimes `MikanRenderer`/`MikanWindow`). The editor does not link them; it loads them at runtime by name through `IMikanModuleManager` (see Plugins below).

- `src/Programs` are executables (code generator, tests) that link the client-facing libraries.

- `src/Editor` is the top: all editor code compiles once into an OBJECT library `MikanEditor`, which both executables (`Mikan`, `MikanCmd`) link. On macOS `Mikan` is an application bundle, and the five `Mikan Helper` apps inside it are Chromium's other processes, built from `HelperEntryPoint.cpp` and `MikanCefApp.cpp`, with CEF and nothing else of the editor linked ([build.md](./build.md#macos)). It links every library plus the heavyweight third parties (OpenCV, CEF, Lua, OpenVR).

Dependency direction below is derived from each target's `target_link_libraries`.

---

## src/Libraries

All are `SHARED` DLLs with a `Public/` (installed headers) and `Private/` (implementation) split, unless noted. Each exports through a per-DLL macro pair (`MIKAN_<NAME>_EXPORTS` define, `MIKAN_<NAME>_FUNC(...)` decorated functions).

### MikanUtility
Leaf utility DLL (string/path helpers, a polled directory watcher, process launching, etc.). `CudaDriverUtils`, `HashUtils`, `PathUtils`, `StringUtils`, `OSUtils`, `UsbDeviceIds` and `MemoryUtils.h` are MikanCommon's `UTILITY` set, compiled into this DLL ([build.md](./build.md)). No in-repo dependencies. It links what two of its files stand on: behind `HttpDownloader` (streaming HTTPS GET to a file, with progress and cancel, used for the ML model downloads, and the raw-body POST the client SDK's avatar uploads use), `winhttp` on Windows, where the POST is asynchronous so a cancel ends it at once, and libcurl on Linux, and behind `HashUtils`, `bcrypt` on Windows and OpenSSL's libcrypto on Linux, which MikanCommon names in `MIKAN_COMMON_UTILITY_LIBS`. Linked by nearly everything: `MikanCoreApp`, `MikanClientCore`, `MikanClientAPI`, `MikanRenderer`, `MikanWindow`, `MikanGUI`, every plugin, `MikanEditor`, `MikanClientCodeGen`, both test executables.

### MikanSerialization
Wire and config (de)serialization layer. Wraps Refureku (runtime reflection, `${RFK_LIBRARIES}`) and uses nlohmann json headers. The wrapping is real rather than nominal: consumers name `Serialization::StructTypeHandle` and `ValueAccessor`'s own type questions, so `rfk::` does not appear in the editor tree at all ([wire-protocol.md](./wire-protocol.md)). Runs `RefurekuGenerator` as a pre-build step (`MikanSerializationReflection` target). Built with `CXX_VISIBILITY_PRESET hidden`. `Serialization::String` is deliberately a `const char*`-only type because this DLL crosses the DLL/EXE boundary into client applications built with a different CRT; see [wire-protocol.md](./wire-protocol.md). Linked by `MikanClientCore`, `MikanClientAPI`, `MikanMath`, `MikanEditor`, `MikanClientCodeGen`, tests.

### MikanSharedTexture
Out-of-band video-frame transport via GPU shared textures. Compiles vendored Spout2 `SpoutDX`/`SpoutGL` sources in `Private/` plus `volk.c` from `thirdparty/volk`, and links `${SPOUT2_LIBRARIES}`, GLEW, and `opengl32`. Four writers, one file per graphics API behind the `ISharedTextureWriterBackend` seam in `Private/SharedTextureWriterBackend.h`: OpenGL, D3D11, D3D12, and Vulkan, the last importing Spout's D3D11 textures into the client's device ([wire-protocol.md](./wire-protocol.md)). `SharedTextureWriter.cpp` keeps only the API-agnostic accessor, which derives the sender names and forwards frames, so adding an API adds a file rather than another arm of its dispatch. Each backend file is excluded from the unity build, since merging the three APIs' headers into one translation unit is what the split undoes. volk loads `vulkan-1.dll` at runtime, so the DLL has no Vulkan import. Public API is `SharedTextureWriter`/`SharedTextureUtility`/`SharedTextureLogger` (graphics-API enums such as `SharedClientGraphicsApi`, and the `SharedVulkan*` mirrors of the Vulkan client contract). Linked by `MikanClientCore` and `MikanEditor` (the editor-side reader is `src/Editor/Interprocess/SharedTextureReader`).

On Linux the writers are PipeWire video nodes in place of Spout senders, built where PipeWire, GBM, and libdrm are found. `Private/PipeWire/` holds what every writer shares:

- `PipeWireContext`: the process's one connection to the daemon and the thread its loop runs on
- `PipeWireSenderStream`: one node, with its format and modifier negotiation, its buffer pool, and the fence watch that sends a buffer when its copy has landed
- `PipeWireFormat`: the table from the shared buffer types to SPA formats and DRM fourccs

- `PipeWireGlSupport`: what the OpenGL writer and the receiver both need from the host's context (loading OpenGL, the importable modifiers, a DMA-BUF made a texture, the state guard around a copy)

`PipeWireTextureReceiver.cpp` is the receiving end, exported as `ISharedTextureReceiver` (`SharedTextureReceiver.h`) and used by the editor's reader and by `MikanSharedTextureTest`. On Windows the factory returns nothing, since a Spout sender is opened through Spout's own library. `PipeWireOpenGLTextureWriter.cpp` and `PipeWireVulkanTextureWriter.cpp` are the writers on top of them, the second with `VulkanDepthPacker` for float depth. It loads OpenGL itself through glad when the host has not, since a client application draws through its own loader. `SpoutGLDepthTexturePacker` is plain OpenGL and is built there too.

On macOS the writers are Syphon servers, with Syphon's sources linked in statically from `deps/syphon` under renamed classes. The files are Objective-C++ and stay out of the unity build:

- `SyphonOpenGLTextureWriter.mm`: the OpenGL writer, which also carries the editor's output
- `SyphonMetalTextureWriter.mm`: the Metal writer
- `SyphonTextureReceiver.mm`: the receiving end, an `ISharedTextureReceiver` that holds the latest frame
- `Syphon/SyphonMetalDepthPacker`: float depth packed by a Metal pass
- `Syphon/SyphonGlColorEncoder` and `Syphon/SyphonMetalColorEncoder`: half float color drawn 8-bit with the sRGB transfer
- `Syphon/SyphonGlSupport`: loading OpenGL and the state guard around a copy
- `Syphon/SyphonHeaders.h`: the one include of Syphon, behind the header that renames its classes

### MikanCoreApp
Process/plugin plumbing shared by editor and clients: `Logger`, `WorkerThread`, `ThreadUtils`, `CrashHandler` (the minidump crash reporter the two executables install; wraps `dbghelp`), `FatalStartupError` and `DiscreteGpuPreference` (see [debugging.md](./debugging.md)), `SteadyClock` and `TimedSampleHistory` (the clock and the time-stamped ring a tracking plugin keeps its pose sets in), and the plugin module system. `Logger`, `WorkerThread`, `ThreadUtils`, `MikanProfiler.h`, `IVideoDevice`, `IUsbVideoDevice` and `IUsbVideoDeviceManager` are MikanCommon's `COREAPP` and `VIDEO` sets, compiled into this DLL ([build.md](./build.md)). `MikanProfiler.h` defines the `MIKAN_PROFILE_*` macros every target opens its profiler zones through, the shared capture backends among them. They are empty unless the build carries the Tracy client ([debugging.md](./debugging.md#profiling-tracy)). Defines `IMikanModule` (the plugin interface: `startup()`/`shutdown()` plus the exported C entry points `AllocatePluginModule`/`FreePluginModule`) and `IMikanModuleManager` (`getMikanModuleManager()->getModule<T>(name)`). Also declares the per-device-category module interfaces plugins implement: `IUsbVideoDeviceModule`, `INetworkVideoDeviceModule`, `IVRDeviceModule`, and the device interfaces (`IVideoDevice`, `IUsbVideoDevice`, `INetworkVideoDevice`, `IVRDevice`) with their managers. `IARKitVideoDeviceModule` / `IARKitVideoDevice` sit alongside them. Wraps `dylib` for runtime DLL loading. Links `MikanUtility`. Linked by `MikanClientAPI`, `MikanRenderer`, `MikanWindow`, `MikanGUI`, all plugins, `MikanEditor`, programs.

### MikanClientCore
Client-side transport core: the websocket RPC client (`Private/Interprocess/WebsocketInterprocessMessageClient`, wrapping `ixwebsocket`) and render-target/shared-texture handoff (Spout DX enabled via `ENABLE_SPOUT_DX`; lock-free queue headers), and the avatar data buffer with the worker thread that uploads it (`MikanAvatarDataBuffer`, `MikanUploadWorker`). `Public/MikanCoreVulkanTypes.h` is the Vulkan client contract (the device interface and the per-frame texture struct), the one SDK header that includes a Vulkan header and the only one Refureku does not parse. Refureku-reflected (`MikanClientCoreReflection` pre-build target). Hidden symbol visibility; ships to client apps. Links `MikanSerialization`, `MikanSharedTexture`, `MikanUtility`, `ixwebsocket`, `${RFK_LIBRARIES}`. Linked by `MikanClientAPI`, `MikanEditor`, `MikanClientCodeGen`, tests.

### MikanClientAPI
The public client API DLL (`IMikanAPI` in `Public/MikanAPI.h`) plus the reflected request/response/event structs that define the wire contract (`MikanAnchorTypes.h`, `MikanCameraRequests.h`, ...). Changing these structs changes the protocol and the generated C#/TypeScript bindings under `bindings/`; regenerate rather than hand-edit (see [wire-protocol.md](./wire-protocol.md)). Refureku-reflected (`MikanClientAPIReflection` pre-build target), hidden visibility, `/bigobj`. Links `MikanClientCore`, `MikanCoreApp`, `MikanSerialization`, `MikanUtility`, `${RFK_LIBRARIES}`. Linked by `MikanMath`, `MikanEditor`, `MikanClientCodeGen`, tests.

### MikanMath
Math helper DLL over GLM (header-only, `thirdparty/glm`), with conversions to the `MikanClientAPI` math types (`MathMikan`). `MathUtility`, `MathGLM` and `Transform.h` are MikanCommon's `MATH` set, compiled into this DLL ([build.md](./build.md)). Also holds `SphericalHarmonics.h`: the order-2 SH environment type, its basis evaluation, and the least-squares solver the lighting estimate is built on. That lives here rather than in the editor because it is pure math with no ECS or OpenCV dependency, which is what lets `unit_test_suite_cpp` cover it without linking the editor. Links `MikanClientAPI` and `MikanSerialization`. Linked by `MikanEditor` and `unit_test_suite_cpp`.

### MikanRenderer
OpenGL rendering abstraction (`IMkTexture`, `MkMaterial`, `MkStateModifiers`, shader/vertex constants; `Mk` prefix). Wraps OpenGL/GLEW and uses stb headers. Links `MikanCoreApp`, `MikanUtility`. Linked by `MikanWindow`, `MikanGUI`, `MikanSteamVR`, `MikanEditor`, `MikanClientTestCPP`, `MikanARKitVideo`.

### MikanGL
Not a library: one header, `Public/MkGL.h`, which is how every source reaches OpenGL. It includes the loader (GLEW on Windows, the vendored glad on Linux) and declares `mkLoadGL`, the one call that loads the entry points for the current context. A target that calls OpenGL adds `MIKAN_GL_INCLUDE_DIRS` and `MIKAN_GL_LIBRARIES` from `cmake/ThirdParty.cmake` in place of naming the loader. `MikanClientTestCPP` is the exception, since it stands in for an external client with a GL stack of its own.

### MikanWindow
SDL window/context management (`IMkWindowContext`, `IMkWindowContextManager`, `IMkFontManager`, window events). The windows get their OpenGL context through `ISdlGlBinding` (`Private/SdlGlBinding.h`), so no window class calls `SDL_GL_*` itself. It has one implementation per platform, chosen in the library's `CMakeLists.txt`. `SdlGlBinding_Sdl.cpp` asks SDL for the contexts. `SdlGlBinding_Egl.cpp`, on Linux, has SDL make plain X11 windows and owns the EGL display, one GL 4.1 core context, and a window surface per window, because SDL 2.30's own EGL path cannot make a window on the NVIDIA driver. Code that renders into windows the manager did not make, the GUI's torn-out panels, saves and restores the current context through `IMkWindowContextManager::getCurrentGlState` and `restoreGlState`. Where `getBindsForeignNativeWindows` is true, which is the EGL binding, the GUI backend makes those windows without a context and `MkGuiContext` binds each to the current one through `makeCurrentOnNativeWindow`, `swapNativeWindow`, and `releaseNativeWindow`. On macOS a window's drawable is larger than the window on a Retina display, and `IMkWindowContext::getPixelScale` is the ratio ([conventions.md](./conventions.md)). Wraps SDL2, SDL2_image, SDL2_ttf. Its window manager hands `MkGpuProfiler` the query for the current GL context. Links `MikanCoreApp`, `MikanRenderer`, `MikanUtility`. Linked by `MikanGUI`, `MikanSteamVR`, `MikanEditor`.

### MikanGUI
Immediate-mode UI DLL. Compiles Dear ImGui (docking branch), imgui-node-editor, and ImGuizmo sources directly into the DLL (re-exported via `IMGUI_API`/`IMGUI_NODE_EDITOR_API` dllexport defines, which ImGuizmo's header shares) rather than linking them as libraries. ImGuizmo keeps one global context, so `MkGuiScopedUpdate` calls its `BeginFrame` after every context's `NewFrame`, which resets its per-frame hover flags and binds its fallback draw list in the context that is current. The editor calls `ImGuizmo::` directly for the transform gizmo and the view cube. The submodule's `ImVectorEditor` (the Bezier path editor the surface panel draws its profile in) declares no export macro, so the editor compiles its source into `MikanEditor` instead (`IMVECTOREDITOR_SOURCE` in `cmake/ThirdParty.cmake`). Owns the whole ImGui surface the editor sees: `MkGuiContext` (one ImGui context per window, each with its own ini file), the `MkGuiScoped*` RAII wrappers, the `MkCanvas*` facade over imgui-node-editor (scoped editor/node/pin brackets, pin icon drawing, the graph-id to canvas-id offset, and the zoom-tied font density that keeps canvas text crisp), `MkGuiDrawUtils` (the `MkGui::drawXProperty` widget vocabulary, including the node-editor widgets and colors), `MkGuiStyleManager` (named scoped styles loaded from `resources/gui_styles/*.json`), `MkGuiTheme` (the base palette, metrics, and the UI font with the icon font merged in), and `MkGuiDockspace` (the dockspace host and the DockBuilder calls, which keeps ImGui's internal API out of the editor). Every `drawXProperty` widget lays out a fixed-width label column followed by a value column that fills the remaining panel width, so a style's `valueWidth` is that column's floor rather than a fixed size. The file path widget is the exception: its field starts just after the label text instead of at the value column, because a path needs the whole row to show a readable tail. Docking and multi-viewports are opt-in per context, and both are enabled only for the main window. Multi-viewports let a panel dragged past the main window's edge become its own OS window, and they make ImGui screen space desktop space for the whole context. Each torn-out window is the stock SDL2 backend's, with its own GL context created sharing objects with the main window's, so the panels' raw GL texture names resolve there. That is the one exception to the editor's single GL context: the ImGui renderer is the only GL work those contexts ever see, so they need no frame buffer, VAO, or `MkStateStack` of the editor's. `MkGuiContext::renderPlatformWindows` creates, moves, and renders those windows, and the main window calls it every frame its GUI ran `NewFrame`, since ImGui asserts otherwise. Links SDL2 family, OpenGL/GLEW, `MikanCoreApp`, `MikanRenderer`, `MikanUtility`, `MikanWindow`. Linked by `MikanEditor` only.

### MikanAudio
`STATIC` library: audio stem recording for the take recorder ([compositor.md](./compositor.md)). `AudioCapture` (`Public/AudioCapture.h`) lists devices and opens a capture stream of a kind, `input` or `loopback`, with one backend per platform: WASAPI on Windows (`Private/AudioCaptureWasapi.cpp`, which renders silence on a loopback device so it keeps delivering), and on Linux and macOS one that lists no devices and opens no stream. `AudioStemRecorder` records one stream into a WAV stem per segment, one segment per shot: the capture thread hands buffers to a writer thread through a lock-free queue, the writer thread keeps the last five seconds so a segment can begin in the past, and for each segment an `AudioStemAligner` cuts or pads the samples to its plate zero and its end, fills device gaps with silence, and records anchors of stem frames against the steady clock. `AudioStemWriter` writes the WAV, switching to RF64 when it outgrows RIFF. `AudioStemKind` names the two kinds and sanitizes stem labels, and `convertAnchorsToPlateTime` carries anchors to plate time. The take recorder's dB meter per source is built from three pieces. `measureAudioPeak` (`Public/AudioPeak.h`) reads a buffer's largest absolute sample as a linear value, and `AudioStemRecorder::takePeak` hands over the largest its writer thread measured since the last take. `AudioLevelMeter` turns those peaks into a level and a held peak in dB, between -60 dB and 0 dB, with a fall of 20 dB a second and a hold of 1.5 s. `AudioLevelMonitor` meters a source the recorder does not hold: it opens the device on its own thread without rendering silence on a loopback, tries a failed open or a lost device again every two seconds, reopens when the default device it was asked for changes, and stops without blocking its owner. `AudioDeviceList` reads the input and loopback device lists on a thread, for the take recorder's panel. Every timestamp is microseconds of the steady clock, the clock `OutputFrame::arrivalTimeUs` uses. No editor/ECS dependencies, only the logger from `MikanCoreApp`, so its worker threads log through the thread safe macros. Links `ole32` and `avrt` on Windows. Linked by `MikanEditor` and `unit_test_suite_cpp`.

### MikanDMX
`STATIC` library: standalone E1.31 (sACN) DMX lighting sender. No editor/ECS dependencies; links only `Ws2_32` on Windows. Linked by `MikanEditor`.

### MikanOnnx
`STATIC` library: a thin ONNX Runtime wrapper (`Public/OnnxSession.h`) that tries the platform's GPU execution provider first, DirectML on the high-performance adapter on Windows, CUDA on Linux, and CoreML on macOS, and falls back to the CPU. The provider selection is MikanCommon's `ONNX` set (`OnnxProviders`), compiled into this library ([build.md](./build.md)). A caller asks for `"gpu"` or `"cpu"` and never names a vendor. `Public/OnnxGraphPolicy.h` says which graphs of which model get the GPU provider when their caller prefers it: every graph under DirectML and CUDA, and under CoreML only the graphs measured to win there, which are Marigold's VAE encoder and decoder and SAM2's encoder. CoreML is not safe to try on an arbitrary graph, since one it cannot build can end the process inside the system's Metal graph compiler, where no fallback runs. `OnnxSession::GpuCompileConfig` carries what CoreML needs to take a graph whole: the sizes of the dimensions the model leaves open, and a folder for the compiled graph (`ModelRepository::getCompiledGraphsRoot`, `MikanXR/compiled_graphs` beside the models folder), with one subfolder per model file and set of dimensions. The other providers ignore it. `release()` drops a session's model and the device memory held for it, and the session can be created again, which is how the lighting estimator holds one model at a time. Deliberately has no editor/ECS dependencies, only the logger from `MikanCoreApp` and the NVIDIA driver version read from `MikanUtility`; links `${ONNXRUNTIME_LIBRARIES}`. Linked by `MikanEditor` and `unit_test_suite_cpp`. The consumers are the scene lighting estimator ([scene-lighting.md](./scene-lighting.md)), the depth proxy mesh capture ([depth-proxy-mesh.md](./depth-proxy-mesh.md)), and the occlusion matte segmenter ([occlusion-matte.md](./occlusion-matte.md)), all of which live in `src/Editor/Calibration`. A session must be created, run, and destroyed on one thread; `requestTerminate()` is the only method safe to call cross-thread, and both capture stages rely on it for cancellation.

### ARKitReceiver, MikanARKitReceiver
Empty directories, not referenced by `src/Libraries/CMakeLists.txt` (leftover scaffolding, no targets).

---

## src/Plugins

Each plugin is a `SHARED` DLL with hidden symbol visibility that links only low-level libraries and exports two C functions, `AllocatePluginModule` and `FreePluginModule` (names fixed by `IMikanModule.h`). The editor never links a plugin; at runtime the ECS device systems ask `IMikanModuleManager` (in `MikanCoreApp`, backed by `dylib`) to load the DLL by module name and cast the result to the expected module interface, e.g. `getMikanModuleManager()->getModule<IUsbVideoDeviceModule>(moduleName)` in `src/Editor/ECS/VideoSource/USBVideoSourceSystem.cpp`. Those systems load and dispose their module from their own worker threads, several at once at project load, so the manager holds one mutex across each of its calls, the plugin load included. Video-source behavior is covered in [videosources.md](./videosources.md).

- `MikanWMFVideo`: USB webcams via Windows Media Foundation (`mfplat`, `mf`, `mfuuid`, `mfreadwrite`, `wmcodecdspuuid`). Module class implements `IUsbVideoDeviceModule`, and the backend behind it is MikanCommon's `WMFVIDEO` set. Links `MikanCoreApp`, `MikanUtility`. Loaded by `USBVideoSourceSystem` on Windows.
- `MikanV4L2Video`: USB webcams via the V4L2 kernel interface, built on Linux only. Motion-JPEG modes are decoded with libjpeg. Module class implements `IUsbVideoDeviceModule`, and the backend behind it is MikanCommon's `V4L2VIDEO` set. Links `MikanCoreApp`, `MikanUtility`. Loaded by `USBVideoSourceSystem` on Linux.
- `MikanAVFVideo`: cameras via AVFoundation, built on macOS only, with a USB camera's exposure, gain, white balance, and focus set through UVC requests over IOKit. Module class implements `IUsbVideoDeviceModule`, and the backend behind it is MikanCommon's `AVFVIDEO` set. Links `MikanCoreApp`, `MikanUtility`, and the AVFoundation, CoreMedia, CoreVideo, IOKit, CoreFoundation, and Foundation frameworks. Loaded by `USBVideoSourceSystem` on macOS.

- `MikanGStreamerVideo`: network video sources via GStreamer (core/app/base/video plus GLib/GObject). Implements `INetworkVideoDeviceModule`. It also provides the `IRtpVideoSender` (`MikanGStreamerRtpVideoSender`, from `createRtpVideoSender()`), which encodes editor RGBA frames to H.264 and sends them as RTP over UDP, so the editor streams video without linking GStreamer. Links `MikanCoreApp`, `MikanUtility`. Loaded by `NetworkVideoSourceSystem`. Only built when GStreamer is enabled: `MIKAN_WITH_GSTREAMER` defaults to `AUTO`, which builds it when GStreamer is installed, and the Windows CI job sets it `OFF`.

- `MikanARKitVideo`: iOS ARKit camera streaming (RTP over GStreamer, with a pose payload in the RTP stream). Uses GStreamer core/app/base/video/rtp/cuda, the CUDA Driver API (`Private/Cuda/CudaGLInterop` for CUDA-GL texture registration and plane copies), and GLEW. Implements `IARKitVideoDeviceModule`. Links `MikanCoreApp`, `MikanRenderer`, `MikanUtility`. Loaded by `ARKitVideoDeviceManagerLoader`. Only built when `MIKAN_WITH_ARKIT_VIDEO` is on, which is GStreamer enabled plus an installed CUDA Toolkit on Windows, and GStreamer enabled on Linux and macOS, where it is built without the CUDA and GLEW parts ([build.md](./build.md)).

- `MikanRemoteClient`: remote clients, which reach the editor from other machines over a peer connection set up through a relay lobby, in place of the websocket and a shared texture. It wraps MikanTap's `mikantap_codec` and `mikantap_transport` static libraries, which sit over libdatachannel (`datachannel.dll` copied beside the executables on Windows, a static library inside the plugin on macOS and Linux). `RemoteClientHost` holds one `mikantap::TapReceiver` per invitation, each on a `mikantap::RelaySignaling` lobby of its own. The receivers' callbacks only record into state under a mutex, which the editor's main thread reads through `pollEvents` and `getStatus`. A closed receiver is destroyed on a thread the host owns, since its destructor waits for the relay connection and the link's threads. The module's `shutdown` waits for libdatachannel's own threads to stop, so the DLL can be unloaded. Implements `IRemoteClientModule` (`IRemoteClientHost.h` in `MikanCoreApp`). Links `MikanCoreApp`, `MikanUtility`, and `mikantap_codec`. `RemoteClientService` in the editor loads it the first time a remote client is needed, and unloads it at shutdown after letting go of its host. Built when `MIKAN_WITH_REMOTE_CLIENT` resolves on ([build.md](./build.md)).

- `MikanSteamVR`: VR tracker/HMD poses via OpenVR (`${OPENVR_LIBRARY}`). Implements `IVRDeviceModule`. Links `MikanCoreApp`, `MikanRenderer`, `MikanWindow`, `MikanUtility`. Loaded by `VRObjectSystem`. It connects to SteamVR as an overlay application, which starts SteamVR and needs its compositor, and falls back to a plain application when that is refused. The fallback is what runs on Linux with the null driver standing in for a headset, where the compositor cannot start for want of a display to drive. Each connection attempt runs on a thread of its own, and the manager's `update` only polls it, so the editor's tick never waits on SteamVR. The first attempt starts SteamVR. After that the manager only attaches to a SteamVR that is already running, so one that was quit stays quit, and `SteamVRReconnectSchedule` spaces the attempts from one second up to a steady five with no limit. A quit event is acknowledged, the devices are dropped, and the next attempt waits ten seconds for SteamVR to finish exiting. A device's render model is asked for once per tick until it arrives, so a device shows without its mesh at first. Three more pieces handle SteamVR's own configuration, which tracking with no headset needs changed:

- `SteamVRSettingsProfile`: finds SteamVR's settings file through OpenVR's path registry, and backs it up and merges the four settings in. File logic only, covered by `steamvr_settings_profile` in the unit tests
- `SteamVRRuntimeControl`: whether SteamVR is running, and asking it to quit by sending the quit event through SteamVR's `vrcmd` tool. SteamVR reads the file when it starts and writes it when it exits, so a change happens with SteamVR down
- `IVRDeviceManager::getRuntimeSetupRequest` and `applyRuntimeSetup`: the runtime-neutral form the editor sees. A request is made when the settings are not applied and SteamVR refuses to start for want of a headset, which is the one reliable sign there is none

`VRObjectSystem` puts a request to the person in a confirm dialog before it starts the runtime. Only a refusal is remembered, in `AppSettingsConfig` (`trackingRuntimeSetupMode`: ask or leave), which the Tracking section of the settings panel changes. Nothing is undone at exit, and SteamVR is left running: the editor is the authority on SteamVR's tracking setup once a project tracks through it.

The same holds for SteamVR's tracking origin. `IVRDeviceManager::setTrackingOrigin` makes a pose the origin of the runtime's own tracking space with a play area around it, and returns the transform that remains. The SteamVR manager commits it as a room setup through `IVRChaperoneSetup` and reads back what SteamVR kept, which is a position and a heading, with `SteamVRTrackingOrigin` holding the arithmetic. `isTrackingOriginSet` is false while SteamVR has no room setup for its current base stations.

Before connecting on Linux it marks the process's sockets close-on-exec, since the SteamVR processes a connection starts are children of the editor and would otherwise hold its listening ports after it exits.

---

## src/Programs

- `ClientCodeGen` (target `MikanClientCodeGen`): console app that walks the Refureku reflection metadata of `MikanClientAPI`/`MikanClientCore`/`MikanSerialization` and emits the C# and TypeScript client bindings under `bindings/`. Links those three DLLs plus `MikanCoreApp`, `MikanUtility`, `${RFK_LIBRARIES}`. One file per concern, with each target language behind the `MikanClientLanguageGen` seam:
	- `ClientCodeGen.cpp`: the app, which parses the config, walks the database once, and maps the configured language to its generator
	- `CodeGenDatabase.h`: the reflected entities bucketed by output module, and the sort that gives them a canonical order
	- `MikanClientLanguageGen.h`/`.cpp`: the generator base class and the reflection helpers every language needs
	- `MikanClientCSharpGen.cpp` and `MikanClientTypeScriptGen.cpp`: one target language each, reached only through the factory the seam declares

- `Tests/UnitTests` (target `unit_test_suite_cpp`): C++ unit test executable. Links the client libraries plus `MikanMath` and `MikanOnnx` (the latter for the spherical harmonic fit and ONNX session modules). Has its own Refureku pre-build target. It additionally compiles `ARKitVideoDeviceManagerLoader` from the editor tree and, when `MIKAN_WITH_ARKIT_VIDEO` is on, the plugin's `CudaGLInterop` sources directly; its CMakeLists documents why `ARKitRTPHeaderExtension` must not be dual-compiled (GObject type registration is process-global).

- `Tests/MikanClientTestCPP`: interactive client test app exercising the client API end to end, with DirectX 11, OpenGL, and Vulkan render paths (`-dx`, `-gl`, `-vk`; SDL2 window, `d3d11`/`d3dcompiler`, and volk over a Vulkan 1.3 device whose cube shader dxc compiles to SPIR-V at build time). On macOS the paths are OpenGL and Metal (`-gl`, `-metal`), the Metal one compiling its shaders from source at run time.

- `Tests/SpoutTestSender` (target `MikanSpoutTestSender`, Windows only): a Spout sender of a fixed premultiplied test card over its own Direct3D 11 device, compiling the in-tree `spoutDX` sources of `MikanSharedTexture` over the Spout library as `MikanClientTestCPP` does. It links no Mikan library.

- `Tests/MikanClientTestCSharp`: the same interactive client test over the C# bindings, with a Direct3D 11 path on Windows (WinForms and SharpDX on .NET Framework 4.7.2) and an OpenGL path everywhere (a GLFW window and OpenGL through Silk.NET). Its window sits behind `ITestWindow`, which each backend implements.

The editor unit tests are not a Program: they live in `src/Editor/Server/Test`, `src/Editor/Calibration/Test`, `src/Editor/Capture/Test`, `src/Editor/Export/Test`, `src/Editor/Reconstruction/Test`, and `src/Editor/Asset/Test` and run via `MikanCmd.exe -runTests` (see [commands.md](./commands.md)). They need the editor's own types, which is why they cannot move into `unit_test_suite_cpp`.

---

## src/Editor

All editor sources compile once into `add_library(MikanEditor OBJECT ...)`; `Mikan` (WIN32 GUI app, `AppCore/EntryPoint.cpp`, embeds `Mikan.exe.manifest` for CEF) and `MikanCmd` (console app, `AppCore/CmdEntryPoint.cpp`) each add only their entry-point file and link `MikanEditor`. `MikanEditor` links every `src/Libraries` target plus: OpenCV (`${OpenCV_LIBS}`), OpenVR, CEF (`libcef_dll_wrapper` + `libcef`), Lua (+ LuaBridge3 and `lrdb` debugger headers), libharu (PDF), fast_obj, ixwebsocket, dylib, GLEW, Spout2; header-only deps include Configuru, nlohmann json, glm, stb, FastCSV, tinyfiledialogs.

Subdirectories (each is a source group, not a separate target):

- `AppCore`: `App` (GUI app object, state machine over `AppStages`), `CmdApp` (headless commands and `-runTests`), entry points, settings config. The main loop's `FrameTimer` is MikanCommon's `APP` set, compiled into the editor ([build.md](./build.md)), as are `AutomationSocket` and `AutomationProtocol`, which the automation server and the ARKit debug channel sit on.

- `AppStages` holds the modal UI screens, one folder per stage: calibration flows (`MonoLensCalibration`, `AlignmentCalibration`, `AnchorTriangulation`, `PointCloudAlignment`, `StencilAlignment`, `AlignCameraByOriginMarker`, `AlignCameraByUtilityMarker`, `VRTrackingRecenter`), the ML capture tools (`SceneLightingCapture`, `DepthMeshCapture`), the occlusion mesh build (`OcclusionMeshBuild`), `MainMenu`, `Project`, settings and modal dialogs.

- `Asset`: asset references (models, materials, textures, node graphs) with `Import/` and `Export/` subfolders.

- `Capture` holds the capture archive library: `CaptureArchiveReader` and `CaptureArchiveWriter` over the accepted ustar subset, `CaptureManifest` with its kind and member validation, `Capture`, the opened archive that loads member pose tracks, decodes member images, and builds the ffmpeg `subfile` URL a movie member plays through, `CaptureFlow`, the step machine of a guided capture, and `CapturePacker`, which packs a recording's working directory into an archive, plus `Test/`. No editor object access, so the file video source, the recorder, the migration, and the tests share it. See [videosources.md](./videosources.md).

- `Reconstruction` holds the occlusion mesh fusion: the dense TSDF volume, marching cubes, mesh cleanup, the reader of a capture's depth members, and the builder that strings them together, plus `Test/`. Pure data in and out with no editor object access, so the build stage, the headless command, and the tests share one entry point; see [occlusion-mesh.md](./occlusion-mesh.md).
- `Calibration` holds the OpenCV-based calibration algorithms: `VideoFramePatternFinder` (a calibration pattern finder at work on a video view, with the editor's drawing and project lookups), `AnchorTriangulator`, `ArucoMarkerPoseSampler`, `FrameCoupledAlignment` and `ARKitMarkerAutoAligner` (the frame-coupled marker solve and its automatic form behind the phone's stream prompt), `CVVideoFrameProcessor`, plus `Test/`. `CalibrationPatternFinder` with its chessboard, charuco and aruco variants, and `MonoLensDistortionCalibrator`, are MikanCommon's `CALIBRATION` set, compiled into the editor ([build.md](./build.md)). See [calibration.md](./calibration.md). The ONNX-backed estimators live here too (`SceneLightingEstimator`, `MarigoldInference`, `MoGeInference`, `DepthMeshGenerator`), since they all start from an undistorted frame plus its calibrated intrinsics; see [scene-lighting.md](./scene-lighting.md) and [depth-proxy-mesh.md](./depth-proxy-mesh.md).

- `Config`: `CommonConfig`, the Configuru-backed config base used by project/device configs.

- `Delegates`: header-only `SinglecastDelegate`/`MulticastDelegate`.

- `ECS` holds the entity/component scene representation, one folder per object system: `Anchor`, `Camera`, `Collision`, `Compositor`, `Editor`, `Light`, `Marker`, `Output`, `Scene`, `Script`, `Shape`, `Stage`, `Stencil`, `TextureSource`, `TrackingMount`, `TrackingVolume`, `VideoSource`, `VRObject`. Device-backed systems here load the plugins. See [objects.md](./objects.md) and [compositor.md](./compositor.md).

- `Events`: `EventBus`.

- `Interprocess` is the server-side transport: `InterprocessMessageServerMux` (the client message server the handlers register with) over its `IClientMessageTransport`s, and what sits beside it:
	- `WebsocketClientMessageTransport` (ixwebsocket)
	- `RemoteClientService`, the `MikanRemoteClient` plugin's host and its invitations
	- `RemoteClientInvitation`, one invitation held for its owner, which a Remote Shared texture source is
	- `RemoteClientMessageTransport`, the connections of remote Mikan clients
	- `RemoteVideoTextureReceiver`, a remote Mikan client's pictures as its color buffer
	- `HttpInterprocessMessageServer`
	- `SharedTextureReader`
	- `ClientTextureFrameQueue`

- `Localization`: `LocalizationManager` (JSON string tables under `resources/localization`, one file per language, generated from the gettext catalogs in `localization/`), the `LocText.h` call-site helpers, the remote fetcher that overlays community translations from the CDN, and `LocDebugUI` (the show-keys mode and the ID Stack Tool item every View menu carries). See [localization.md](./localization.md).

- `Math`: editor-side math helpers (`HandEyeMath`, `TemporalAlignmentMath`, `VRDeviceTypeConversion` from VR device poses to glm). `CameraMath` and `MathTypeConversion`, between glm, OpenCV and Mikan types, are MikanCommon's `OPENCV` set, compiled into the editor ([build.md](./build.md)).

- `Models`: where the ML models come from. `ModelCatalog` is the table of what exists (required files, size, license, download source), `ModelRepository` answers where one is installed and whether it is complete, and `ModelDownloadTask` installs one on a worker thread. Nothing here knows about inference; the capture stages and `MikanCmd -fetchModels` are the callers. See [commands.md](./commands.md).

- `NodeEditors` holds the node graph visual scripting: `Graphs`, `Nodes`, `Pins`, `Properties`, `DataSources`, `Windows`. See [scripting.md](./scripting.md).

- `OpenCV`: `OpenCVManager`, `DeepNeuralNetwork` (OpenCV DNN). The OpenCV math glue (`OpenCVFwd.h`, `MathOpenCV`) is MikanCommon's `OPENCV` set.

- `Project`: `ProjectManager`, `ProjectConfig` (persisted project state), and the on-load migrations `LegacyContentMigration` (graph and material layout) and `LegacyTakeMigration` (loose takes into captures, see [videosources.md](./videosources.md)), plus `Test/`.

- `Renderer` builds editor viewport rendering on top of `MikanRenderer`: `MikanCamera`, line renderer, model resource manager, shader cache.

- `Scripting`: the project script context (LuaBridge3 bindings, `LuaDebugServer` via lrdb).

- `Server` is the RPC surface: `MikanServer` plus per-domain `IServerRequestHandler` implementations (`CameraRequestHandler`, `StageRequestHandler`, `VideoSourceRequestHandler`, `MarkerRequestHandler`, `LightRequestHandler`, `PropertyRequestHandler`, `ScriptRequestHandler`, `TextureSourceRequestHandler`, `FunctionRequestHandler`, and three that serve HTTP routes rather than websocket requests: `AssetUploadRequestHandler` for the upload route, `ModelGeometryRequestHandler` for the model geometry GLBs, and `RecordingRequestHandler` for the avatar upload routes, which also publishes the recording events), `RemoteControlManager`/`IRemoteControllable`, and `Test/` (unit tests run by `MikanCmd -runTests`).

---

## DLL boundary notes

- Every library is a DLL, so `Mikan.exe`/`MikanCmd.exe` and every test executable need the DLLs beside them. `copy_mikan_runtime_deps` in `src/Editor/CMakeLists.txt` copies all Mikan DLLs plus third-party runtime DLLs post-build; `Mikan` and `MikanCmd` share an output directory and only `Mikan` runs the copier (with `MikanCmd` depending on `Mikan` to avoid a copy race). A DLL missing from these copy lists can pass locally but fail in CI with `0xC0000135`.

- `MikanClientCore`, `MikanClientAPI`, `MikanSerialization`, and `MikanSharedTexture` are shipped to external client applications, which may be built with a different compiler/CRT. That is why they use hidden symbol visibility and why `Serialization::String` stays `const char*`-only across that interface.

- The reflected libraries (`MikanSerialization`, `MikanClientCore`, `MikanClientAPI`, `UnitTests`) each have a `*Reflection` custom target that runs `RefurekuGenerator` over a local `RefurekuSettings.toml` before every build; generated headers land under `${RFK_GENERATED_ROOT_DIR}/<module>`.
