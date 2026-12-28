<!--
SPDX-AI-Disclosure: ai-generated
SPDX-AI-Provider: Anthropic
-->

# Repository Layout

Annotated map of the MikanXR directory hierarchy: where source, generated code, dependencies, and build output live. See [build.md](./build.md) for how these pieces are compiled and [commands.md](./commands.md) for the commands that drive them. The architectural view of the same code is in [modules.md](./modules.md).

---

## Root

```
MikanXR/
├── CMakeLists.txt                      # top-level CMake: includes cmake/*.cmake, adds src/, bindings/, thirdparty/
├── InitialSetup_x64.bat                # first-time setup: wipes build/ and deps/, downloads prebuilt deps into deps/
├── InitialSetup.sh                     # the same on Linux: installs distro packages with --apt, fetches and builds the rest into deps/
├── InitialSetup_macOS.sh               # the same on macOS: installs build tools with --brew, fetches and builds the rest into deps/
├── GenerateProjectFiles_X64_VS2022.bat # configures build/ with the "Visual Studio 17 2022" generator (via tools/GenerateProjectFiles_X64.bat)
├── GenerateProjectFiles_X64_VS2026.bat # configures build/ with the "Visual Studio 18 2026" generator (via tools/GenerateProjectFiles_X64.bat)
├── CLAUDE.md / README.md / CONTRIBUTING.md / LICENSE
├── .github/workflows/build-and-test.yml # CI: Linux format-check and localization-check jobs + Windows Ninja build/test job
├── .github/workflows/retry-macos.yml   # reruns the CI macOS job when GitHub had no runner for it
├── .github/workflows/release.yml       # tag-triggered release: Release build with GStreamer, tests, app zip + symbols zip + client SDK zip as a draft release
├── .gitmodules                         # submodule list (all under thirdparty/)
├── .claude/agents/                     # the delegated agents, one file per role, each binding its model, its tools, and its standing rules
├── cmake/                              # CMake modules: Environment, Version, ThirdParty, Branding, ClientSdk, Symbols, LinuxRuntimeBundle, LinuxPackage, MacBundle, ClangFormat, Localization, DotNet, Find*.cmake, toolchains/
├── src/                                # all first-party C++ source (the only tree clang-format touches)
├── bindings/                           # generated client bindings for C# and TypeScript
├── thirdparty/                         # git submodules + a few vendored libs, built from source or used header-only
├── deps/                               # prebuilt binary dependencies downloaded by InitialSetup_x64.bat (not in git)
├── build/                              # CMake binary dir (build/Mikan.sln, object files, built exes; not in git)
├── dist/                               # install prefix (dist/Win64, PDBs under dist/symbols, the client SDK under dist/ClientSDK) written by the INSTALL target; version.txt; the packaging zips
├── branding/                           # app icon and splash image: generic/ is committed, official/ is a gitignored checkout of the private MikanXR/MikanBranding
├── resources/                          # runtime assets: calibration patterns, config, dnn models, fonts, icons, gui_styles, localization, lua-definitions
├── localization/                       # gettext catalogs translators own; resources/localization is generated from them
├── models/                             # ONNX checkpoints for the ML capture tools (gitignored, produced by tools/*.py)
├── .venv/                              # repo-local Python environment created by tools/SetupDevEnvironment.bat (gitignored)
├── templates/                          # linux/ (the mikan.sh, mikancmd.sh and mikan-env.sh launch scripts the Linux install copies)
├── tools/                              # checked-in helper tools: 7zip/7za.exe (used by InitialSetup), Spout2, and the Python model tools
└── docs/                               # documentation, including this reference set
```

- `deps/` holds prebuilt downloads (SDL2, OpenCV, GLEW, Spout2, libdatachannel under `libdatachannel/libdatachannel-v0.25.0-windows-x64/`, the Tracy viewer under `tracy/`, libharu, CEF, nuget.exe, the DirectX Shader Compiler under `dxc/`, the pinned clang-format under `clang-format/`). It is recreated from scratch by `InitialSetup_x64.bat`; never edit it by hand. GStreamer is the exception: its MSIs install system-wide rather than into `deps/`.

- `thirdparty/` holds git submodules (see `.gitmodules`: `openvr`, `glm`, `Configuru`, `stb`, `fast-cpp-csv-parser`, `LuaBridge3`, `imgui`, `imgui-node-editor`, `ImGuizmo`, `fast_obj`, `IXWebSocket`, `readerwriterqueue`, `nlohmann_json`, `Vulkan-Headers`, `volk`, `Refureku`, `cgltf`, `tracy`) plus vendored non-submodule dirs (`lua` prebuilt binaries, `lrdb`, `tinyfiledialogs`, and `glad`, the generated OpenGL loader Linux uses). `thirdparty/CMakeLists.txt` builds `fast_obj_lib`, `ixwebsocket`, `glad` on Linux, and CEF's `libcef_dll_wrapper`; the rest are consumed header-only or as source lists from `cmake/ThirdParty.cmake`. `Refureku` is the exception on both counts: it carries a nested `Kodgen` submodule of its own, and `cmake/ThirdParty.cmake` builds it rather than `thirdparty/CMakeLists.txt` ([build.md](./build.md)).

- `build/` layout depends on the generator: the VS generator puts executables in per-target per-config folders (e.g. `build\src\Editor\Release\Mikan.exe`), while CI flattens everything to `build\bin` via `CMAKE_RUNTIME_OUTPUT_DIRECTORY`. Refureku reflection codegen output lands in `build/RfkGenerated/<Library>`.

- `tools/` mixes two unrelated things. `7zip/` and `Spout2/` are checked-in binaries the build depends on, and `GenerateProjectFiles_X64.bat` is the shared body of the root generate scripts. `GenerateProjectFiles_Linux.sh` and `GenerateProjectFiles_macOS.sh` are the Linux and macOS configure scripts, `symbolize_minidump.sh` reads a Linux or macOS crash dump against the installed symbol files, and `patches/` holds the patches a setup script applies to a dependency's source before building it. `steamrt/` is the `MikanXR/MikanSteamRT` submodule, the Steam Linux Runtime container tooling the Linux release builds through, and `steamrt-project/` holds what this repository adds to that container ([build.md](./build.md#the-release-build)). `macos_extract_gstreamer.py` trims the GStreamer package the macOS setup script unpacks down to what goes in `deps/gstreamer`. `macos_assemble_bundle.sh`, `macos_sign_bundle.sh`, and `macos_check_bundle.py` assemble, sign, and check the installed macOS application bundle ([build.md](./build.md#macos)). `SetupDevEnvironment.bat` installs the machine-level development tools and the `.venv`, whose packages `requirements.txt` pins. The `*.py` scripts are developer-only: they export or fetch the ONNX checkpoints into `models/`, and they are the reference implementations the C++ ports are validated against. Neither ships with Mikan nor runs at runtime. See [scene-lighting.md](./scene-lighting.md) and [depth-proxy-mesh.md](./depth-proxy-mesh.md).

- `docs/api/` holds the inputs of the client API reference build, not documentation: the docs config for `MikanClientCodeGen` and the two Doxygen config templates. `tools/api_docs.py` renders the pages and `tools/tests/` holds its tests. See [wire-protocol.md](./wire-protocol.md#api-reference-pages).

- `models/` holds the ONNX checkpoints (`marigold/`, `moge2/`, roughly 8GB together). It is gitignored and `InitialSetup_x64.bat` does not create it; the tools above do.

- `localization/` is a source tree, not a resource tree. It holds the language registry and one gettext catalog per translation, and nothing in it is installed. `resources/localization/` is the generated counterpart that ships and that the CDN serves: only `en.json` there is hand-authored. See [localization.md](./localization.md).

---

## src/

`src/CMakeLists.txt` steps into `Libraries`, `Plugins`, `Programs`, `Editor` in that order.

### src/Editor

The editor/server application itself. All editor code compiles once into the `MikanEditor` OBJECT library; the `Mikan` (GUI, `AppCore/EntryPoint.cpp`) and `MikanCmd` (console, `AppCore/CmdEntryPoint.cpp`) executables both link it.

- `AppCore`: entry points, top-level app object, `Version.h` (source of the project version string). On macOS it also holds `MacApplication.mm`, the application object CEF requires, and `HelperEntryPoint.cpp`, the entry point of each CEF helper app. The bundle's `Info.plist` templates are in `mac/`. The frame timer compiles in from MikanCommon, as do the automation socket and protocol.
- `AppStages`: top-level app state machine (menus, calibration flows, compositor stage)
- `Asset`, `Project`, `Config`: persisted project/scene/asset state (Configuru-backed config files); `Asset` also holds the `ProjectAssetCatalog` behind the Assets panels, the shared tile and property-row widgets, and `Asset/Test` for the catalog test module (see [objects.md](./objects.md)); `Project` also holds the two on-load migrations (legacy graph and material layout, loose takes into captures) and `Project/Test`
- `Capture`: the capture archive library (the ustar reader and writer, the manifest, the opened `Capture` with its member accessors, the guided flow's step machine, and the working directory packer) and its `Test/`, see [videosources.md](./videosources.md)
- `Export`: the recording's shot member writers and the avatar join, and its `Test/`, see [shot-export.md](./shot-export.md)
- `Reconstruction`: the occlusion mesh fusion (TSDF volume, marching cubes, depth member reader, builder) and its `Test/`, see [occlusion-mesh.md](./occlusion-mesh.md)
- `Calibration`: camera/mixed-reality calibration algorithms (OpenCV-based), see [calibration.md](./calibration.md). The calibration pattern finders compile in from MikanCommon; also the ONNX-backed frame estimators behind [scene-lighting.md](./scene-lighting.md) and [depth-proxy-mesh.md](./depth-proxy-mesh.md)
- `ECS`: entity/component scene representation (see [objects.md](./objects.md)), with `ECS/Shape/Test` for the surface shape's profile mesh and component test modules
- `Delegates`, `Events`: callback/event plumbing
- `Interprocess`: client message server and its websocket transport, http message server, shared-texture reader
- `Server`: `MikanServer` and per-domain RPC request handlers (see [wire-protocol.md](./wire-protocol.md))
- `Localization`, `Math`, `OpenCV`: support code. The OpenCV forward declarations, averages, type converters and camera math compile in from MikanCommon.
- `Models`: the catalog, install locations and downloader for the ML capture models, which no build ships (see [commands.md](./commands.md))
- `NodeEditors`, `Scripting`: node graph editors and Lua scripting (see [scripting.md](./scripting.md))
- `Renderer`: editor viewport and compositor rendering (see [compositor.md](./compositor.md))

### src/Libraries

Each is a target of the same name, shared unless noted:

- `MikanClientAPI`: public request/response/event structs of the client API; Refureku-annotated wire contract
- `MikanClientCore`: the low-level client core (C API, connection/transport types, the avatar data buffer and its upload worker)
- `MikanCoreApp`: module/device interfaces shared between the editor and plugins (`IMikanModule`, video/VR device interfaces). The logger, the thread helpers, the profiler macros and the USB video device interfaces compile in from MikanCommon.
- `MikanAudio`: audio stem recording for the take recorder (`AudioCapture`, `AudioStemRecorder`, `AudioStemKind`); static
- `MikanDMX`: DMX lighting control (`IDMXManager`, E1.31); static
- `MikanGUI`: ImGui wrapper layer (`MkGui*` scoped helpers, styles)
- `MikanMath`: math utilities and transforms (GLM-based). The scalar and GLM helpers and `Transform.h` compile in from MikanCommon.
- `MikanOnnx`: ONNX Runtime wrapper that tries the platform's GPU provider first (`OnnxSession`); static
- `MikanRenderer`: OpenGL rendering abstraction, the `IMk*` interfaces over shaders, meshes, framebuffers, and scenes
- `MikanSerialization`: reflection-driven JSON/binary (de)serialization used by the wire protocol and configs
- `MikanSharedTexture`: shared texture memory for out-of-band video frame delivery to clients
- `MikanUtility`: general utilities (strings, paths, JSON, logging helpers). The string, path, OS and USB id helpers compile in from MikanCommon.
- `MikanGL`: the one header, `MkGL.h`, through which sources include OpenGL
- `MikanWindow`: SDL window / GL context / font management layer
- `TracyDbgHelpLock`: the lock the Tracy client and the crash reporter share around DbgHelp. It has no target of its own: in a Windows build with `MIKAN_TRACY`, `cmake/ThirdParty.cmake` compiles it into `TracyClient`.

`ARKitReceiver` and `MikanARKitReceiver` directories exist but are empty and not referenced by any `CMakeLists.txt`.

### src/Plugins

Optional backends, each built as a separate `SHARED` DLL and copied next to the executables post-build:

- `MikanWMFVideo`: USB webcam video source via Windows Media Foundation (Windows only). The folder holds the module entry points, and the capture backend compiles in from MikanCommon.
- `MikanV4L2Video`: USB webcam video source via V4L2 (Linux only), split the same way
- `MikanAVFVideo`: camera video source via AVFoundation (macOS only), split the same way
- `MikanGStreamerVideo`: GStreamer-based network video source (built only when GStreamer is enabled, see `MIKAN_WITH_GSTREAMER`)
- `MikanRemoteClient`: remote clients over the MikanTap libraries and libdatachannel (gated behind `MIKAN_WITH_REMOTE_CLIENT`)
- `MikanSteamVR`: SteamVR/OpenVR tracking device integration

- `MikanARKitVideo`: iOS ARKit network video source (RTP video + pose, CUDA-GL interop), gated behind `MIKAN_WITH_ARKIT_VIDEO`, which needs a CUDA Toolkit on top of GStreamer on Windows and GStreamer alone on Linux

File video sources are not a plugin: they decode in-process through OpenCV's ffmpeg videoio backend, and takes are recorded through OpenCV's Media Foundation videoio backend, two plugin DLLs the Editor's CMake copies beside the executables.

### src/Programs

- `ClientCodeGen`: the `MikanClientCodeGen` executable; walks Refureku reflection metadata and emits C#/TypeScript bindings, and the JSON model the API reference is rendered from
- `Tests/UnitTests`: `unit_test_suite_cpp` C++ unit test executable
- `Tests/SharedTextureTest`: `MikanSharedTextureTest`, a headless sender and receiver on the shared texture library for checking the PipeWire transport on Linux and the Syphon transport on macOS
- `Tests/SpoutTestSender`: `MikanSpoutTestSender`, a Spout sender of a fixed premultiplied test card for checking Spout texture sources and surfaces (Windows only)
- `Tests/MikanClientTestCPP`: C++ client API test app (`DirectX/`, `OpenGL/`, `Vulkan/`, and `Metal/` render backends, the Vulkan one with its HLSL under `Vulkan/Shaders/` and the Metal one built on macOS alone)
- `Tests/MikanClientTestCSharp`: C# client test app, an SDK-style project built by `dotnet` (`Shared/`, the `DirectX/` backend built on Windows only, and the `OpenGL/` backend)
- `Tests/ClientSdkConsumer`: standalone project that builds against the installed client SDK, outside the main build

---

## bindings/

Client-side binding packages consumed by external applications. Generated portions are emitted by `MikanClientCodeGen`; do not hand-edit them, regenerate instead (see [wire-protocol.md](./wire-protocol.md)).

- `bindings/csharp`: C# client library. Hand-written core (`MikanAPI.cs`, `MikanRequestManager.cs`, the `IMikanTransport` and `IMikanRenderTargetWriter` seams with their websocket implementation, ...), `Serialization/` (the JSON rules and the type registry the generated classes use), `Native/` (the P/Invoke transport and writer, which a host that forbids P/Invoke leaves out), plus `Generated/` (generated, driven by `CSharpCodeGenConfig.json`). The assembly only builds under a Visual Studio generator; the sources also install into the client SDK as `bindings/csharp/src` for hosts that compile them.

- `bindings/typescript`: TypeScript client package (`package.json`, `tsconfig.json`). Hand-written core at the root and `Serialization/`; `types/` is generated (driven by `TypeScriptCodeGenConfig.json`); `dist/` is compiled JS output.

---

## Build outputs and generated trees (never hand-edit)

- `build/`: everything under it, including `build/RfkGenerated` (Refureku reflection output) and `build/_deps/mikancommon-src` and `build/_deps/mikantap-src` (the fetched MikanCommon and MikanTap sources, changed in their own repos and never here)
- `deps/`: recreated by `InitialSetup_x64.bat`
- `dist/`: populated by the `INSTALL` target and the packaging targets
- `bindings/csharp/Generated`, `bindings/typescript/types`, `bindings/typescript/dist`
