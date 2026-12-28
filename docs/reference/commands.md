<!--
SPDX-AI-Disclosure: ai-generated
SPDX-AI-Provider: Anthropic
-->

# Command Cheat Sheet

Handy commands for working in the MikanXR repo, all run from the repo root unless noted. Background on the build system is in [build.md](./build.md); directory context is in [layout.md](./layout.md).

---

## One-time setup

```
tools\SetupDevEnvironment.bat
```

Makes every machine-wide install, skipping anything already present:

- Git, CMake, Node.js LTS, and Python 3.12 through winget
- the C++ and .NET desktop components, added to any Visual Studio 2022 or newer that lacks them (it stops if no such Visual Studio is installed)
- GStreamer's runtime and devel MSIs, unless `-nogstreamer`
- the CUDA Toolkit's cudart package for `MikanARKitVideo`, unless `-nocuda` (`-nogstreamer` implies it)
- a repo-local Python environment at `.venv` with `tools/requirements.txt` installed

GStreamer and CUDA each ask for elevation from an unelevated shell. CUDA writes `CUDA_PATH` machine-wide, so open a new terminal afterwards, which also puts the other installed tools on PATH. Run the Python commands on this page with `.venv\Scripts\python`, or after `.venv\Scripts\activate`. `tools\InstallGStreamer.bat` runs the GStreamer step on its own.

```
InitialSetup_x64.bat
```

Downloads prebuilt dependencies into `deps/` (large download) and installs nothing system-wide. Warning: it deletes any existing `build/` and `deps/` first.

On Linux (Ubuntu 24.04), one script does both halves:

```
./InitialSetup.sh --apt
./InitialSetup.sh
```

The first form installs the distro packages through sudo and then fills `deps/`. The second fills `deps/` only. Adding `--cuda` to either also downloads the NVIDIA libraries ONNX Runtime's CUDA provider loads, about 1.8 GB, without which inference runs on the CPU. A release needs none of them, since its archive leaves them out and ships the script that fetches them. Either skips a dependency already there, and `--clean` removes `build/` and `deps/` first. The first run builds OpenCV and Breakpad from source.

On macOS (arm64, Xcode installed):

```
./InitialSetup_macOS.sh --brew
./InitialSetup_macOS.sh
```

The first form installs the build tools with Homebrew and then fills `deps/`. The second fills `deps/` only. Either skips a dependency already there, and `--clean` removes `build/` and `deps/` first. The first run builds FFmpeg, OpenCV, the SDL libraries, and Breakpad from source, and downloads the GStreamer packages, about 580 MB, of which 37 MB is kept.

```
git submodule update --init --recursive
git config blame.ignoreRevsFile .git-blame-ignore-revs
```

`--recursive` is required rather than optional: `thirdparty/Refureku` builds from source and carries a nested `Kodgen` submodule, and configure stops with a message naming this command when it is missing.

The second command (once per clone) makes `git blame` skip the repo-wide clang-format commit listed in `.git-blame-ignore-revs`.

---

## Generate project files

```
GenerateProjectFiles_X64_VS2022.bat
GenerateProjectFiles_X64_VS2026.bat
```

Run the one matching the installed Visual Studio. Each configures `build/` with its `Visual Studio 17 2022` or `Visual Studio 18 2026` generator and produces `build/Mikan.sln`. Both need `cmake` on PATH, and the 2026 generator needs CMake 4.2 or newer: install CMake, or run from a Visual Studio Developer Command Prompt, which puts the bundled copy on PATH. Rerun after `InitialSetup_x64.bat` (which wipes `build/`). The GStreamer video plugins build when GStreamer is installed and drop out otherwise (`MIKAN_WITH_GSTREAMER=AUTO`). Pass `-DMIKAN_WITH_GSTREAMER=ON` to make a missing GStreamer an error, or `OFF` to skip the plugins.

On Linux:

```
./tools/GenerateProjectFiles_Linux.sh
./tools/GenerateProjectFiles_Linux.sh -DCMAKE_BUILD_TYPE=Debug
```

On macOS:

```
./tools/GenerateProjectFiles_macOS.sh
```

To build against a local MikanCommon checkout in place of the pinned commit, set `MIKAN_COMMON_DIR` to its folder before running any of these scripts. The build tree remembers the override ([build.md](./build.md)). Clear it with:

```
cmake -UFETCHCONTENT_SOURCE_DIR_MIKANCOMMON build
```

`MIKAN_TAP_DIR` does the same for MikanTap, which the remote client plugin builds against. Clear it with:

```
cmake -UFETCHCONTENT_SOURCE_DIR_MIKANTAP build
```

The Linux release build, inside the Steam Linux Runtime SDK container (needs podman):

```
git submodule update --init tools/steamrt                          # the container tooling, MikanXR/MikanSteamRT
tools/steamrt/run.sh ./InitialSetup.sh                             # the container's own deps, under build-steamrt/
tools/steamrt/run.sh tools/GenerateProjectFiles_Linux.sh -DMIKAN_WITH_GSTREAMER=ON -DMIKAN_TRACY=OFF -DMIKAN_BUNDLE_RUNTIME=ON
tools/steamrt/run.sh cmake --build build
tools/steamrt/run.sh cmake --install build                         # build-steamrt/dist/Linux64
MIKAN_STEAMRT_IMAGE=platform tools/steamrt/run.sh tools/steamrt/check_platform.sh
MIKAN_STEAMRT_IMAGE=platform tools/steamrt/run.sh dist/Linux64/mikancmd.sh -runTests
tools/steamrt/run.sh cmake --build build --target PACKAGE_APP PACKAGE_SYMBOLS PACKAGE_CLIENT_SDK
tools/steamrt/run.sh bash                                          # a shell in the container
```

Configures `build/` with Ninja and puts every executable and shared library in `build/bin`. Extra arguments pass through to cmake. Rerun it after `InitialSetup.sh` rebuilds a dependency: a build that reconfigures itself while a dependency is missing loses that dependency's paths.

---

## Build

Via CMake (works for any generator; add `--config Release` under the VS generator):

```
cmake --build build --target Mikan --config Release --parallel
cmake --build build --target MikanCmd --config Release --parallel
cmake --build build --target unit_test_suite_cpp --config Release --parallel
```

Or open `build\Mikan.sln` in Visual Studio and build there.

Building `MikanCmd` also builds `Mikan` (dependency) and copies all runtime DLLs and plugin DLLs into the shared output folder.

On Linux and macOS the same targets build without `--config`, since Ninja is a single configuration generator:

```
cmake --build build --target MikanCmd --parallel
cmake --build build --target unit_test_suite_cpp --parallel
```

On macOS the editor in the build tree is an application bundle, started from the repo root, where it finds `resources/`:

```
build/bin/Mikan.app/Contents/MacOS/Mikan -automationServer
```

An install needs every target built, then writes `dist/Linux64`, or the application bundle `dist/MacArm64/Mikan.app` on macOS:

```
cmake --build build --parallel
cmake --install build
```

A macOS install signs the bundle ad hoc. Signing it as the release job does takes the Developer ID identity from the keychain, in a desktop session, since the keychain refuses its key to one that came in over ssh. Notarizing takes an App Store Connect API key:

```
export MIKAN_CODESIGN_IDENTITY="Developer ID Application: <team name> (<team id>)"
export MIKAN_CODESIGN_RELEASE=1
tools/macos_sign_bundle.sh dist/MacArm64/Mikan.app
python3 tools/macos_check_bundle.py --release dist/MacArm64/Mikan.app
tools/macos_check_editor_start.sh dist/MacArm64/Mikan.app            # starts the editor, waits for its video plugins, quits

export MIKAN_NOTARY_KEY=<path of the .p8 file> MIKAN_NOTARY_KEY_ID=<key id> MIKAN_NOTARY_ISSUER_ID=<issuer id>
tools/macos_notarize.sh dist/MacArm64/Mikan.app                      # submit, staple, and ask Gatekeeper
cmake --build build --target PACKAGE_APP                             # zip the stapled bundle
```

---

## Run tests

Under the local VS generator, executables land in per-config folders:

```
build\src\Editor\Release\MikanCmd.exe -runTests
build\src\Programs\Tests\UnitTests\Release\unit_test_suite_cpp.exe
```

In CI (and any configure with `-DCMAKE_RUNTIME_OUTPUT_DIRECTORY=...\build\bin`) both live in `build\bin\`:

```
build\bin\MikanCmd.exe -runTests
build\bin\unit_test_suite_cpp.exe
```

- `MikanCmd.exe -runTests` runs the editor unit test modules and writes details to `MikanCmd.log` in the working directory in addition to stdout. Check that file if the run fails with no console output (e.g. a crash exit code like `0xC0000005`).

- `MikanCmd.exe -runTests -listModules` prints the module names, one per line, and runs no tests.

- `MikanCmd.exe -runTests -module=shot_export,camera_frame_pose` runs only the named modules, by exact name. A name no module carries is printed and fails the run, also when the other names matched. An empty name and `-module` without `=` are errors. `unit_test_suite_cpp` takes no module arguments.

- Both suites must pass in CI (`.github/workflows/build-and-test.yml`), on Windows, Linux, and macOS.

- On Linux and macOS both run from the repo root, where the tests find `resources/`: `build/bin/MikanCmd -runTests` and `build/bin/unit_test_suite_cpp`.

- The C# bindings have their own suite, built by `dotnet` and run in every CI job: `cmake --build build --target unit_test_suite_csharp`, then `build/dotnet/bin/unit_test_suite_csharp/release/unit_test_suite_csharp` (`.exe` on Windows, and with `DOTNET_ROOT=/opt/homebrew/opt/dotnet@10/libexec` on macOS, where Homebrew's .NET is off the `PATH`). Run it after a change to `bindings/csharp` or the C# generator.

The crash reporter is exercised by crashing on purpose (see [debugging.md](./debugging.md)):

```
build\bin\MikanCmd.exe -crash=access -crashReportDir=build\crash   # kinds: access abort terminate stackoverflow, and on Windows purecall invalidparam
build/bin/MikanCmd -crash=access -crashReportDir=build/crash          # the same on Linux and macOS
python tools/automate.py "app crash access"                          # same through a running editor
```

CI runs the `MikanCmd` form on every platform and requires a `.dmp` and a `.txt` in the report folder.

A Linux or macOS dump reads back with the symbol files the install step writes to `dist/symbols/Linux64` or `dist/symbols/MacArm64`:

```
cmake --install build
tools/symbolize_minidump.sh build/crash/<report>.dmp
```


---

## Client test harness

`MikanClientTestCPP.exe` (built beside its DLLs under `build/src/Programs/Tests/MikanClientTestCPP/Release/`) connects to a running `Mikan.exe` and renders a spinning cube into every camera the editor reports, over one of three render paths:

```
MikanClientTestCPP.exe -dx
MikanClientTestCPP.exe -gl
MikanClientTestCPP.exe -vk
```

`-dump <png>` writes the connected camera's color target five seconds in, and beside it `<png>.spout.png` and `<png>.depth.spout.png`, the color and packed-depth frames read back from the client's own Spout senders through the editor's receiver path, so a headless drive compares what the client rendered against what the editor receives without depending on a compositor graph. `-cube <x> <y> <z>` places the cube in meters from the camera (x right, y up, z forward) instead of the default 10 m ahead, which is how a drive puts it at a stencil's distance for a depth mask check. `MIKAN_VULKAN_VALIDATION=1` enables the Khronos validation layer on the `-vk` path when one is installed.

`-scene shadow` swaps the cube scene for the shadow scene, which also publishes a shadow buffer, so a compositor graph that reads client shadow can be checked without a game engine. The cube is placed once, 1.5 m in front of the first camera it is sent and level with the world, and then stays in the world. It casts a soft shadow on a floor 0.25 m under it and a wall 0.5 m behind it, neither of which is drawn, from a light fixed above and in front of it. The shadow is faked per pixel in a fragment shader on every render path, and a shadowed pixel keeps 0.35 of the light. `-cube` is then the cube's offset from where the scene was placed. The keys:

- `1`, `2`, `3`, `4` show the color target, the normalized depth, the packed depth, and the shadow target in the window
- `W` `S` `A` `D` `Q` `E` move the cube, ten times as far with shift
- `R` places the shadow scene again in front of the current camera

In the shadow scene the color view draws the cube over a white backdrop that the shadow darkens, on every render path but Vulkan, whose window shows one target at a time.

`-avatar` writes two synthetic avatars into every take the editor records. On each `MikanRecordingShotStartedEvent` it opens an avatar data buffer for that shot and registers `MikanTestChain` (four joints, two morph targets) and `MikanTestPair` (two joints), and on `MikanRecordingShotStoppedEvent` it closes it. Each frame it publishes for the recorded camera writes one pose per avatar under that frame's index, a pure function of the index: the roots circle the stage at 0.5 m, joint 1 swings, and the first morph weight oscillates. On `MikanRecordingStoppedEvent` it uploads the recording's buffers, one per shot, with both models, one from memory and one from a file in the temp directory. The take recorder output's `start_recording` and `stop_recording` drive it ([automation.md](./automation.md)), and the camera has to be video-frame synced, as below. The client's log reports each upload, the editor's log reports each received file with its project relative path, and the files land in the recording's shot and shared folders ([videosources.md](./videosources.md#avatar-tracks)).

`MikanClientTestCPP.exe -probe <sender> <png>` reads any Spout sender by name through the editor's receiver path and writes it as a PNG, then exits without a window or a client connection: how a drive sees what another client (a game engine) is publishing, independent of any compositor graph. A client's color sender is named `<clientName>_camera<cameraId>_color`.

On Linux the harness is `build/bin/MikanClientTestCPP`, built where PipeWire is found and run from `build/bin`. `-gl` makes its context through EGL, which is what sends DMA-BUFs, and `-glx` makes it through SDL, which on X11 is GLX and sends memory buffers. `-vk` picks the discrete GPU, or the integrated one with `MIKAN_VULKAN_INTEGRATED` set, which puts the client on another GPU than an editor on the discrete one. `-dx` and `-probe` are Windows only, and `-dump` writes the client's own target and not the senders.

The harness renders on frame events alone, so it publishes nothing for a camera whose `frame_sync_mode` resolves to free running, which `Auto` does for a static camera. `property set CameraObjectSystem <id> frame_sync_mode 1` makes the camera video-frame synced. The `-gl` path clears its target to opaque black, so its cube shows over the video under `color_key_graph.compgraph` and not under `alpha_channel_graph.compgraph`, where the `-dx` and `-metal` paths, which clear to transparent, do.

On macOS the harness is `build/bin/MikanClientTestCPP`, run from `build/bin`. `-gl` makes a 4.1 core context through SDL and `-metal` renders with Metal, each writing Syphon servers. `-vk`, `-dx`, and `-probe` are not offered. `-dump` writes the client's own target with `-metal` and nothing with `-gl`, whose backend has no readback. `MTL_DEBUG_LAYER=1 MTL_SHADER_VALIDATION=1` turns on Metal's validation for a run.

`MikanClientTestCSharp` is the same harness over the C# bindings, with a Direct3D 11 backend (`-dx`, Windows only and the default there) and an OpenGL backend (`-gl`, the only one on Linux and macOS). `--managed` runs it over the managed websocket transport, which publishes nothing. `-avatar` does what it does in the C++ harness. With `--managed` its avatar requests go to `MikanManagedAvatarDataWriter`, which uploads through an `HttpClient` transport in the test program, and both models upload from files, since the managed writer takes none from memory. Nothing is published under `--managed`, so the poses go under each frame event's index and the shot's `frames.json` lists no frames of the client. On Linux it runs from the build tree with the native libraries on the loader path, and its GLFW window makes its context through EGL, so it sends DMA-BUFs:

```
LD_LIBRARY_PATH=build/bin build/dotnet/bin/MikanClientTestCSharp/release/MikanClientTestCSharp -gl
```

On macOS it runs the same way, with the context GLFW makes itself and a Syphon server per buffer:

```
DOTNET_ROOT=/opt/homebrew/opt/dotnet@10/libexec DYLD_LIBRARY_PATH=$PWD/build/bin build/dotnet/bin/MikanClientTestCSharp/release/MikanClientTestCSharp -gl
```

`MikanSharedTextureTest` is a headless sender and receiver on the shared texture library, built on Linux and macOS. The sender publishes a test pattern that carries the frame index in its pixels, and the receiver asks for each frame by index, as the editor does, and checks pixels, row order, and index together. Each makes its context on a render node, or through GLX with `-glx`:

```
build/bin/MikanSharedTextureTest -recv -node /dev/dri/renderD129 -name Probe
build/bin/MikanSharedTextureTest -node /dev/dri/renderD129 -name Probe
```

The receiver exits 0 when every frame it received verified. An independent consumer has to be linked by hand, since a session manager does not link one stream to another on its own, and the same goes for the editor's output node (`MikanXR_color` by default):

```
gst-launch-1.0 pipewiresrc autoconnect=false client-name=ProbeRecv num-buffers=20 ! video/x-raw,format=RGBA ! filesink location=probe.raw
pw-link Probe_color:output_1 ProbeRecv:input_1
```

On macOS a Syphon server holds only its latest frame and a sender has no word of a receiver, so the sender sends its frames whether or not anything reads them and the receiver verifies whichever frame is current each time it looks. Start the receiver first. `-metal` sends from Metal textures, with the depth as device depth for the writer to pack:

```
build/bin/MikanSharedTextureTest -recv -n 120 &
build/bin/MikanSharedTextureTest -n 600
build/bin/MikanSharedTextureTest -recv -buffer depth -packed -n 120 &
build/bin/MikanSharedTextureTest -metal -streams 2 -n 600
build/bin/MikanSharedTextureTest -recv -encoded -n 120 &
build/bin/MikanSharedTextureTest -metal -f rgba16f -n 600
build/bin/MikanSharedTextureTest -recv -lockstep -n 120 &
build/bin/MikanSharedTextureTest -lockstep -n 120
```

`-lockstep` goes to both ends, under one `-name`, and makes them take turns through a pair of named semaphores: the sender holds each frame until the receiver has read it. Every frame is then read whole, and the receiver checks that a plain pattern carries the index of its turn. CI runs the loopback this way. The semaphores are named from `-name`, which macOS holds to 24 characters here. Without it the receiver can read while the sender draws the next frame, which it reports as a torn frame. On Apple's software renderer, which the CI runner has, every second read gives the surface's previous contents, so there the receiver also takes the frame before.

`-buffer` picks the color, depth, or shadow server. `-packed` checks the depth a Metal sender's device depth packs to in place of the pattern, and `-encoded` checks a half float sender's color, which arrives 8-bit with the sRGB transfer applied.

The receiver also reads a sender that is not this program: `-any` takes frames whatever their index, and `-dump <file>` writes the last one as raw RGBA, first row first. `-recv -any -name MikanXR -dump out.raw` reads the editor's output node that way.

The sender prints the mean time its write and publish calls took per frame. `-streams 3` adds the depth and shadow nodes, `-f rgba16f` sends half float, and `-load <n>` puts GPU work ahead of each write.

`MikanSpoutTestSender` is a Spout sender of a fixed test card, built on Windows only, for checking a Spout texture source and the surfaces drawn from it without VTube Studio. The card is premultiplied RGBA8: eight horizontal bands in the central half of the width, band 0 half alpha white (128, 128, 128, 128) and bands 1 to 7 opaque red, green, blue, yellow, cyan, magenta and white, with transparent sides. `--mark` adds an opaque white block over the top left eighth of the width and height, outside the bands, so a mirrored picture can be told. Stdin drives it: `resize <width> <height>` recreates the sender at a new size, and `exit` or closing stdin releases the sender and ends the process. It prints `ready <name> <width> <height>` after the first send and after each resize's first send:

```
build/src/Programs/Tests/SpoutTestSender/Release/MikanSpoutTestSender.exe SurfaceTest 512 1024 --mark
```

Stop it by closing its stdin rather than killing it, since a sender that dies without releasing leaves its name registered.

---

## MikanStudio surface import

`tools/import_studio_surfaces.py` brings a MikanStudio scene file's surfaces into the project open in a running editor, through the automation server ([automation.md](./automation.md)). Each record becomes a surface shape on the bundled cutout graph, reading a Spout texture source for its sender (one per sender, reused when the project has one), parented under the record's anchor when the project has an anchor of that id and under the scene otherwise. Its position and lengths divide by the studio's world scale, and its yaw gains a half turn, since the studio's surface frame faces -Z where the editor's faces +Z ([conventions.md](./conventions.md)). A profile point with no radius becomes a corner anchor. A rounded bend becomes two anchors at its arc's tangent points, each with the handle facing the arc, `4/3 * tan(turn/4)` times the arc's radius long, the standard cubic for an arc, with the tangent length held to half the shorter run as the studio holds it. The script never saves the project, and it prints how many `history undo` steps remove what it made:

```
python tools/import_studio_surfaces.py <path>/default.studio-scene.json --dry-run
python tools/import_studio_surfaces.py <path>/default.studio-scene.json --scene <name|id> --world-scale 10
```

A record whose name a project surface already holds is refused unless `--replace` is given, which destroys the project's surface first. `--scene` defaults to the current scene, and `--world-scale` to the studio's default of 10.

---

## ML models and headless capture

The scene lighting estimator and the depth proxy mesh capture run ONNX models that no build ships: about 5GB together, past what a release can carry. The editor offers to download them the first time a capture needs one. The same download runs headlessly:

```
MikanCmd.exe -fetchModels [-model=moge2|marigold|sam2_small|sam2_tiny]
```

Models land in `%LOCALAPPDATA%\MikanXR\models\<name>` on Windows, `~/.cache/MikanXR/models/<name>` on Linux, and `~/Library/Caches/MikanXR/models/<name>` on macOS (`$XDG_CACHE_HOME` when it is set, on both), and a copy under `models/<name>` in the working directory is used ahead of that, which is what a developer checkout gets by building one locally. Passing `-fetchModels` accepts the model licenses, which the editor presents in its prompt instead. The license text is saved beside the weights either way. `moge2` comes from Hugging Face, `marigold` from the releases of [MikanXR/MikanMarigoldOnnx](https://github.com/MikanXR/MikanMarigoldOnnx), which is also where the Marigold ONNX export is produced, and `sam2_small` and `sam2_tiny` from the releases of [MikanXR/MikanSam2Onnx](https://github.com/MikanXR/MikanSam2Onnx), one release per checkpoint, exported by the experiments repo. Details in [scene-lighting.md](./scene-lighting.md) and [depth-proxy-mesh.md](./depth-proxy-mesh.md).

Both capture pipelines have a headless entry point that runs the same C++ code the editor stages do, which is how they are validated against the Python references:

```
MikanCmd.exe -estimateLighting -image=<path> [-fov=<degrees>] [-seed=<n>] [-dump=<dir>] [-cpu]
MikanCmd.exe -depthMesh -image=<path> -fov=<degrees> [-obj=<path>] [-stride=<n>] [-maxDepth=<metres>] [-cpu]
MikanCmd.exe -alignTake -take=<take.trackcamera> [-markerId=<n>] [-markerMM=<side>] [-dictionary=<4|5|6|7>]
MikanCmd.exe -occlusionMesh -take=<take.trackcamera> [-glb=<path>] [-voxel=<metres>] [-stride=<n>] [-pathRadius=<metres>] [-noTexture] [-textureViews=<n>] [-bounds=<lo.x,lo.y,lo.z,hi.x,hi.y,hi.z>] [-coverage=<dir>]
MikanCmd.exe -occlusionMatte -take=<take.trackcamera> -glb=<mesh.glb> [-glb2=<mesh.glb>] [-poses=<track.pose.json>] [-model=sam2_small|sam2_tiny] [-sam2Models=<dir>] [-band=<pixels>] [-scale=<1|2>] [-step=<n>] [-first=<n>] [-last=<n>] [-noCrop] [-span=<pixels>] [-minCoverage=<share>] [-out=<path.matte.json>] [-dump=<dir>] [-cpu]
MikanCmd.exe -occlusionMatte -take=<shot folder or its shot.json> [-model=sam2_small|sam2_tiny] [-band=<pixels>] [-scale=<1|2>] [-step=<n>] [the other options above but -glb, -glb2 and -poses]
```

- `-estimateLighting` prints the recovered spherical harmonic environment plus its confidence numbers; `-dump=<dir>` also writes the raw model outputs as float TIFFs and the three reconstruction views the capture panel shows.

- `-depthMesh` prints the mesh statistics and writes the OBJ (plus the source frame as a sibling `.png` for the projected texture).

- `-alignTake` solves a take's world-to-stage offset from its marker shot (marker id 2, 47 mm, the 6x6 dictionary unless given), snaps it onto the table height its depth measures, and prints both offsets column-major with the marker centre in the take's ARKit world. See [videosources.md](./videosources.md).

- `-occlusionMesh` fuses a `trackcamera` capture's LiDAR depth members into an occlusion mesh in the take's ARKit world space, at the take's recorded poses and writes it as a glTF binary with its texture atlas as a sibling `.png`. `-voxel` sets the voxel size with a truncation of four voxels, `-stride` is the keyframe stride (default 3), `-pathRadius` trims the mesh to that many metres of the camera path (default 2, 0 for none), `-noTexture` skips the projected texture, `-textureViews` is how many video frames it projects (default 16), `-bounds` fuses inside that box instead of the computed bounds, and `-coverage` writes the per-vertex coverage measures into that folder as `.npy` files. See [occlusion-mesh.md](./occlusion-mesh.md).
- `-occlusionMatte` builds a take's occlusion matte: per frame the meshes (glTF in the take's ARKit world, as `-occlusionMesh` writes them) are rendered to depth at the recorded pose, SAM2 is prompted along each occluding contour, and the labels are written as the `<stem>.matte.json` and `.bin` sidecar beside the take, or at `-out`. `-poses` renders at another pose track of the same session, `-band` is the band half width in video pixels (default 64), `-scale` builds the matte at the video size divided by 1 or 2, `-step` segments every nth frame (the frames between hold the last labels), `-noCrop` prompts every run on the whole frame instead of a crop around a small one, `-first` and `-last` bound the fileIndex range segmented (the frames outside stay keep, for dumping a stretch of a take), `-span` is the contour span above which a run is split (default 640), `-minCoverage` the share of the run's near side (the mesh within its band) a run's mask must cover to be used (default 0.5), and `-dump` writes each segmented frame's labels, depth, prompts with their runs' contours, and each run's mask into that folder for the parity check and for tracing a label to its run. The model comes from `-fetchModels` or `-sam2Models`. Given a take recorder shot folder or its `shot.json`, it renders the shot's `meshes` at the shot's camera track and writes the sidecar beside `plate.mp4`, a label image per plate frame in the shot's `matte/` folder, and the `matte` member of `shot.json`. See [occlusion-matte.md](./occlusion-matte.md).

- `-cpu` forces the CPU execution provider instead of the GPU one, which is DirectML on Windows, CUDA on Linux, and CoreML on macOS for the graphs it is given ([modules.md](./modules.md)). Both commands take `-models=<dir>` / `-mogeModels=<dir>` to point at a model directory explicitly; an override is used exactly as given rather than searched past, and either command stops with a message naming `-fetchModels` when a model it needs is not installed.

A matte sidecar from before the run-length format (version 1) is refused by the editor. This converts it in place, keeping the labels exactly, with numpy as its one dependency. `--verify` decodes every converted record and compares it with the old labels before replacing anything:

```
python tools/convert_matte_v1.py <take.matte.json> [<take.matte.json> ...] [--verify]
```

---

## Material graphs

Compile a material graph headlessly, writing its `.vert`, `.frag`, and `.compmat` or `.shapemat` beside the `.matgraph` (the same code the material editor runs on save; see [materials.md](./materials.md)):

```
MikanCmd.exe -compileMaterial=resources/compositor_materials/rgbaFrame/rgbaFrame.matgraph
```

Run it after editing a bundled material graph outside the editor, since `MikanCmd.exe -runTests` fails when a checked-in graph and its generated files disagree.

---

## Profiling

```
RunProfiler.bat
deps\tracy\tracy-capture.exe -p 8287 -o <file.tracy>
deps\tracy\tracy-csvexport.exe <file.tracy>
```

`RunProfiler.bat` starts the Tracy viewer and connects it to the editor on this machine, fetching the viewer into `deps/tracy` when it is missing. `tracy-capture` records a run without the viewer, and `tracy-csvexport` lists a capture's zones. All of them need a build configured with `MIKAN_TRACY`, which the project generation scripts pass. The Tracy MCP server that MikanTrack's `RunTracyMcp.bat` starts reads captures from any program, this one included. See [debugging.md](./debugging.md#profiling-tracy).

---

## Formatting

Only `src/` is formatted; `thirdparty/` is never touched. Use clang-format 19.1.x to match CI. `InitialSetup_x64.bat` puts a pinned 19.1.5 in `deps/clang-format`, and the CMake scripts pick the first 19.x among that copy, PATH, the Visual Studio bundled copies, and a standalone LLVM install. VS2022 bundles a compatible 19.x, while VS2026 bundles 22.x, which they use only as a last resort and with a warning.

With a configured build tree:

```
cmake --build build --target FormatFix      # reformat in place
cmake --build build --target FormatCheck    # check only (what CI runs)
```

Standalone, no build tree needed (same script CI runs):

```
cmake -P cmake/RunClangFormat.cmake -- --check
cmake -P cmake/RunClangFormat.cmake -- --fix
```

Point at a specific binary with `cmake -DCLANG_FORMAT_EXE=path\to\clang-format -P cmake/RunClangFormat.cmake -- --check`.

---

## Static analysis

The repo's `.clang-tidy` enables two kinds of check. `cppcoreguidelines-pro-type-member-init` reports a constructor that leaves a member unset and a local of plain struct type with no initializer. `clang-analyzer-optin.cplusplus.VirtualCall` and `clang-analyzer-cplusplus.PureVirtualCall` report a constructor or destructor that calls one of its own class's virtual methods unqualified. They are run on demand and are not a CI gate. clang-tidy reads a compile database, which only the Ninja generator writes, and it needs one entry per source file, so the tree is configured with the unity build off. From a Visual Studio developer command prompt:

```
cmake -B build-tidy -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_UNITY_BUILD=OFF -DCMAKE_EXPORT_COMPILE_COMMANDS=ON ...
python "C:\Program Files\LLVM\bin\run-clang-tidy" -p build-tidy -quiet -extra-arg=-D__PRFCHWINTRIN_H "MikanXR.src.(?!.*Spout(DX|GL)).*\.(cpp|c)$"
```

The configure line takes the same dependency path variables as `tools/GenerateProjectFiles_X64.bat`. Nothing in `build-tidy` is built: the tree only supplies `compile_commands.json`, and the Refureku headers the sources include come from an already built `build/RfkGenerated`. The file pattern is a regular expression over the full source path, written without path separators so it reads the same in every shell, and it skips the vendored Spout sources. `-D__PRFCHWINTRIN_H` is for the analysis only: SDL 2.30.10 defines `_m_prefetch` for clang behind that guard, and recent clang versions reject the definition as a builtin. `run-clang-tidy` ships with a standalone LLVM install.

---

## Localization

Needs `polib`, which lives in the repo's `.venv` (see One-time setup). Background in [localization.md](./localization.md).

```
python tools/localization.py sync                        # regenerate the tables from the catalogs
python tools/localization.py check                       # verify they are current (what CI runs)
python tools/localization.py stats                       # per-language translated and reviewed counts
python tools/localization.py new fr Francais             # bootstrap a new language
```

Run `sync` after adding a key to `resources/localization/en.json`; CI fails on a stale generated table. `new` takes `--from-json <path>` to seed a catalog from an existing table, flagging every seeded string fuzzy.

The same first two are also CMake targets, next to `FormatFix`/`FormatCheck` in the IDE:

```
cmake --build build --target LocalizationSync
cmake --build build --target LocalizationCheck
```

`check` tests glyph coverage against `resources/font/ui_glyph_ranges.txt`. Regenerate that file after changing the UI fonts or their glyph ranges, passing the path in the source tree:

```
build\bin\MikanCmd.exe -writeUiGlyphRanges=resources\font\ui_glyph_ranges.txt
```

---

## Client bindings codegen

Never hand-edit `bindings/csharp/Generated` or `bindings/typescript/types`; regenerate them instead (see [wire-protocol.md](./wire-protocol.md)):

```
cmake --build build --target MikanTypeScriptCodeGen --config Release   # regenerate bindings/typescript/types
cmake --build build --target MikanClientTypeScript --config Release    # codegen + npm install + npm run build
cmake --build build --target MikanCSharpCodeGen --config Release       # regenerate bindings/csharp/Generated
```

All of these build and invoke `MikanClientCodeGen` with the matching `*CodeGenConfig.json`. The TypeScript targets require `npm` on PATH.

---

## Client API reference

The reference pages for the project site are generated, never written by hand (see [wire-protocol.md](./wire-protocol.md#api-reference-pages)). The targets exist only where Doxygen was found at configure time, which `InitialSetup_x64.bat` arranges by putting the pinned release in `deps/doxygen`:

```
cmake --build build --target MikanApiDocs --config Release        # write build/ApiDocs/site/api and print the coverage report
cmake --build build --target MikanApiDocsCheck --config Release   # the same, failing on anything without a description
python -I -m unittest discover -s tools/tests -b                  # the renderer's own tests, no build needed
```

---

## AI usage badges

The badges in `README.md` and the tables in `TOKEN_STATS.md` are rendered from `docs/ai-usage.json`, a committed ledger of per-session token counts:

```
python tools/token_stats.py            # scan local Claude Code transcripts, update the ledger, re-render
python tools/token_stats.py --render   # rewrite the ledger and the docs without scanning
python tools/token_stats.py --check    # verify the rendered files match the ledger (what CI runs)
```

The scan needs the transcripts under `~/.claude/projects/`, so it only works on the machine the sessions ran on. `--check` reads committed files only and writes nothing.

To drop a session the attribution rule wrongly claimed, add its id to the ledger's `excluded` map with `"reason": "manual"` and an optional `note`, then run `--render`. That list is authoritative and permanent: the run deletes the session's counters, and later scans never re-add it. Use `--render` rather than a full scan when the only change is by hand, since a scan of a live session also folds in tokens spent since the last run.

---

## AI disclosure headers

Every hand-maintained file opens with an `SPDX-AI-Disclosure` header (see [standards.md](./standards.md#files-and-headers) and `AI_DISCLOSURE.md`):

```
python tools/ai_disclosure.py            # add a header to every file in scope that lacks one
python tools/ai_disclosure.py --list     # print the label each such file would get, writing nothing
python tools/ai_disclosure.py --check    # verify every file in scope carries a valid header (what CI runs)
```

The script never rewrites a header that is already there. It labels a file without one from git: `ai-generated` when the file did not exist at the last commit of the hand-written era, `ai-assisted` when it existed and has changed, `none` when its text is the same apart from whitespace. A file written by hand today is therefore labeled `ai-generated` by the script, so its `none` header is written by hand. `--check` reads the working tree only.

---

## Install and packaging

```
cmake --build build --target INSTALL --config Release              # exes/DLLs/resources into dist\Win64, PDBs into dist\symbols\Win64, the client SDK into dist\ClientSDK\Win64
cmake --build build --target PACKAGE_APP --config Release          # zip dist\Win64 into dist\Mikan_<version>_Win64.zip
cmake --build build --target PACKAGE_SYMBOLS --config Release      # zip dist\symbols\Win64 into dist\Mikan_<version>_Win64_symbols.zip
cmake --build build --target PACKAGE_CLIENT_SDK --config Release   # zip dist\ClientSDK\Win64 into dist\Mikan_<version>_Win64_ClientSDK.zip
```

The client SDK installs with `INSTALL`, or alone, which is the quick loop while iterating on the client API. On Linux the same targets write `dist/ClientSDK/Linux64` and a `.tar.gz`, and the consumer is worth running as well as building, since running it loads every SDK library. The consumer build then checks the installed tree is complete:

```
cmake --build build --target INSTALL_CLIENT_SDK --config Release   # build and install dist\ClientSDK\Win64 only
cmake -S src/Programs/Tests/ClientSdkConsumer -B build/ClientSdkConsumer
cmake --build build/ClientSdkConsumer --config Release             # fails on a header or import library the SDK lacks
```

The libc++ flavor of the Linux SDK, for a client whose C++ runtime is libc++ (Unreal Engine), builds in its own tree. The consumer takes the same toolchain file:

```
./tools/BuildClientSdk_LinuxLibcxx.sh <toolchain root>             # build-libcxx, then dist/ClientSDK/Linux64_libcxx
./tools/BuildClientSdk_LinuxLibcxx.sh                              # the same with the distro's clang and libc++
cmake -S src/Programs/Tests/ClientSdkConsumer -B build/ClientSdkConsumer_libcxx -G Ninja -DCMAKE_BUILD_TYPE=Release \
	-DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/LinuxClangLibcxx.cmake -DMIKAN_LIBCXX_TOOLCHAIN_ROOT=<toolchain root> \
	-DMIKAN_CLIENT_SDK_DIR=dist/ClientSDK/Linux64_libcxx
```

The packaging targets assume `INSTALL` has run.

---

## Releases

Versions are calendar dates. Set `MIKAN_RELEASE_VERSION_YEAR`, `MONTH`, and `DAY` in `src/Editor/AppCore/Version.h` to the release date, zero padded (they are string literals because `09` is not a valid integer literal), leave `REVISION` empty or set it to `.1`, `.2`, ... for a same-day re-cut, commit, then push a tag `v<YYYY.MM.DD>` (plus the revision when there is one):

```
git tag v2026.09.14 && git push origin v2026.09.14
```

`.github/workflows/release.yml` fails unless the tag matches the header. It builds Release with GStreamer on, runs both suites and the crash check, and drafts a GitHub release carrying the app zip, the symbols zip, and the client SDK zip. Publish the draft after checking the assets. Every published build keeps its symbols zip: a crash dump from that build cannot be read without it.

The same run regenerates the client API reference and opens a pull request against `MikanXR/MikanXR.github.io` that replaces `docs/mikanxr/reference/api`. Merge that pull request when the draft is published: merging deploys the site.

To try the release build without a tag, run it by hand. It builds, tests, and packages the same way, uploads the three files as the `MikanXR-Release` workflow artifact, and skips the tag check and the draft release:

```
gh workflow run release.yml
```

A manual run leaves the site alone unless asked. This one also opens the site pull request, as a draft:

```
gh workflow run release.yml -f site_pull_request=true
```

The test build runs on Visual Studio 2026. To check that Visual Studio 2022 still builds, run it by hand on the 2022 image:

```
gh workflow run build-and-test.yml -f vs=2022
```

Every push and pull request builds with the unity build on. The same workflow builds `main` with it off every Monday, which is what fails on a source that only compiles beside its unity neighbours. To run that build on a branch before merging:

```
gh workflow run build-and-test.yml --ref <branch> -f unity=OFF
```

---

## Reproducing the CI build locally

CI uses Ninja (for sccache) with GStreamer off and a flattened output dir, on Visual Studio 2026 (`windows-2025-vs2026`). From a Visual Studio developer command prompt:

```
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DMIKAN_WITH_GSTREAMER=OFF -DCMAKE_UNITY_BUILD=ON -DCMAKE_RUNTIME_OUTPUT_DIRECTORY=%CD%\build\bin ...
```

plus the same dependency path variables as `tools/GenerateProjectFiles_X64.bat`; see `.github/workflows/build-and-test.yml` for the exact full invocation. The C# bindings, their suite, and the C# client test build under Ninja through `dotnet`.

The Linux job is `./tools/GenerateProjectFiles_Linux.sh -DMIKAN_WITH_GSTREAMER=ON -DMIKAN_TRACY=OFF` followed by the two builds and the two test runs above, then the full build, the install, the relocated install tree check, and the editor start under Xvfb.
