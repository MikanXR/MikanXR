<!--
SPDX-AI-Disclosure: ai-generated
SPDX-AI-Provider: Anthropic
-->

# Debugging

Logging, test suites, and diagnostic surfaces for the editor. Build invocations and CI details are in [build.md](./build.md), the executable inventory in [commands.md](./commands.md), and Lua-specific debugging in [scripting.md](./scripting.md).

---

## Logging

The logger is compiled into `MikanCoreApp` from MikanCommon (`Logger.h` in its `src/CoreApp`). Levels are `LogSeverityLevel` trace/debug/info/warning/error/fatal. Log with the `MIKAN_LOG_<LEVEL>("Scope::function") << ...` stream macros; use the `MIKAN_MT_LOG_*` variants only off the main thread (they take a mutex). Each process calls `log_init(LoggerSettings)` once; settings choose the minimum level, an optional log file, an optional callback, and whether a Win32 GUI process allocates a console (`enable_console`).

Every line goes to stdout (stderr for error and above) and, if configured, to the log file:

- `Mikan.exe`: `Documents\MikanXR\MikanXR.log` (the projects root from `PathUtils::getProjectsRootDirectory`, a folder an installed build can write to, since `Program Files` is not), minimum level debug, no console (`App::startup`); the same lines feed the editor's log panel through `AutomationLogBuffer::logCallback`.
- `MikanCmd.exe`: `MikanCmd.log` in the working directory, minimum level debug (`CmdApp::exec`). It is a developer tool run from the repo root, and CI reads the log from there.

Both executables parse `-flag` and `-key=value` command-line arguments (`hasCommandLineFlag` / `getCommandLineStringArg`).

The editor's log names the graphics driver once at startup, in a `GlGraphicsContext::startup` line with the OpenGL version, the GLSL version, the renderer, and the vendor. A shader that fails to compile logs the driver's whole info log under `IMkShader::createProgram`. A built-in shader or a line renderer program that fails also raises the startup error dialog with that log.

On macOS the editor's log is `~/Documents/MikanXR/MikanXR.log`, and Chromium's own processes log to `chrome_debug.log` in `~/Library/Caches/MikanXR/cef`.

macOS gates three things the editor does behind a prompt, and each fails quietly when the answer is missing:

- **Documents.** A `Mikan.app` started from Finder or with `open` waits inside `log_init`, before any window, until the prompt for the Documents folder is answered. An editor started from a shell inherits the shell's access and does not ask.

- **Camera.** With no answer the camera list is empty. A refusal logs "Camera access was not granted" once. An editor started from a remote shell is refused with no prompt, since the prompt is attributed to the process that started it.

- **Local network.** The DNS-SD registration is held until the prompt is answered, so the log shows neither "Advertising" nor a failure. `/usr/bin/log show --info --predicate 'process == "mDNSResponder"'` shows the policy as pending. A refusal logs a line naming the Privacy setting.

An ad hoc signature changes with every build, so macOS treats each rebuild as a new app and asks again. A build signed with a certificate keeps its grants: set `MIKAN_CODESIGN_IDENTITY` to a signing identity before building ([build.md](./build.md)).

The editor's browser never reads the login keychain. Chromium keeps the key for saved cookies and logins in a keychain item named "Chromium Safe Storage", which every application built on Chromium shares, and macOS shows a dialog before an application with another signature reads it. `MikanCefApp` passes `use-mock-keychain` on macOS, since the browsers run with no cache path and save neither. A feature that keeps a browser signed in across restarts has to drop the switch.

GStreamer's plugin registry on macOS is `~/Library/Caches/MikanXR/gstreamer-registry.bin`. Deleting it forces a rescan, and `deps/gstreamer/bin/gst-inspect-1.0` lists what the trimmed runtime carries when run with the four `GST_` variables [videosources.md](./videosources.md) names.

The logger flushes every line, so the file is complete up to a crash, which is what lets the crash handler copy it into the report (see [Crash reports](#crash-reports)).

---

## Test suites

Two suites, both required by CI (see [build.md](./build.md)):

**`build\bin\MikanCmd.exe -runTests`** runs the headless editor tests. `CmdApp::exec` (`src/Editor/AppCore/CmdApp.cpp`) builds the Refureku type registry, then `runTests()` runs `run_all_editor_unit_tests()`:

- `run_tracker_pose_calibrator_unit_tests`: `src/Editor/Calibration/Test/TrackerPoseCalibratorTests.cpp`
- `run_charuco_partial_board_unit_tests`: `src/Editor/Calibration/Test/CharucoPartialBoardTests.cpp` (a partly hidden ChArUco board solved by corner id)
- `run_hand_eye_calibration_unit_tests`: `src/Editor/Calibration/Test/HandEyeCalibrationTests.cpp`
- `run_tracker_delay_unit_tests`: `src/Editor/Calibration/Test/TrackerDelayTests.cpp` (the video-to-tracker delay measurement)
- `run_tracking_delay_tests`: `src/Editor/Project/Test/TrackingDelayTests.cpp` (the timed pose history, pose interpolation, and the camera's stored delay with its legacy conversion)
- `run_client_api_property_schema_tests`: `src/Editor/Server/Test/ClientApiPropertySchemaTests.cpp` (the schema guard that keeps client-API values structs, property descriptors, and `getPropertyValue` consistent; see [wire-protocol.md](./wire-protocol.md))
- `run_depth_mesh_generator_unit_tests`: `src/Editor/Calibration/Test/DepthMeshGeneratorTests.cpp` (the depth shift solver including its negative-z pole case, discontinuity culling, and OBJ winding; see [depth-proxy-mesh.md](./depth-proxy-mesh.md))
- `run_dmx_universe_rle_tests`: `src/Editor/Server/Test/DMXUniverseRLETests.cpp`
- `run_light_environment_persistence_tests`: `src/Editor/Server/Test/LightEnvironmentPersistenceTests.cpp`
- `run_localization_unit_tests`: `src/Editor/Localization/Test/LocalizationTests.cpp` (key parity against English, printf specifier parity, window-title uniqueness, and glyph coverage against the baked font ranges; see [localization.md](./localization.md) and [standards.md](./standards.md))
- `run_material_compiler_tests`: `src/Editor/NodeEditors/Test/MaterialCompilerTests.cpp` (the material graph compiler: stage split, broadcast and type errors, cycles, parameter conflicts, snapshot round trip, and the golden guard that recompiles every shipped `.matgraph` against its checked-in shaders; see [materials.md](./materials.md))
- `run_network_video_source_system_tests`: `src/Editor/Server/Test/NetworkVideoSourceSystemTests.cpp` (the network video manager across a project switch, during its load and after it; without a GStreamer runtime only the failed state is covered)

Exit code is nonzero on any failure. Results also go to `MikanCmd.log` next to the working directory.

`-module=<name>[,<name>]` runs only the named modules and `-listModules` prints every module name without running one (see [commands.md](./commands.md)). The filter lives in `UNIT_TEST_MODULE_BEGIN` in `unit_test.h`: a module whose name is not selected returns a pass at once and prints nothing, and the run records each module it reached, so a requested name that matched none fails the run. Code a module function runs before that macro still runs when the module is filtered out. A module compiled out of a build, such as the remote client module, is not listed there.

The localization module reads `resources/localization` relative to the working directory, and `PathUtils::getResourceDirectory` is the working directory plus `resources` for `Mikan.exe` too. Running from the repo root, as the commands in [commands.md](./commands.md) do, reads the source tree. Running an exe from its own output folder reads the `resources` copy that the `copy_mikan_runtime_deps` post-build step in `src/Editor/CMakeLists.txt` syncs there, which is stale until the next build after a localization key or bundled asset changes. Descriptor labels rendering as raw `section.key` text, or `every descriptor label resolves to a key` failing on keys the source tables do contain, is the symptom, so rebuild before believing a label failure. Only one editor runs at a time: a second `Mikan.exe` fails in `CefInitialize` with `Opening in existing browser session` while the first holds CEF's user data directory, so an automation drive against a fresh build needs any open editor closed first.

`Mikan.exe` no longer allocates a console window: its log is the editor's Log panel (View menu), backed by the same `AutomationLogBuffer` ring the `log tail` automation command reads. `MikanXR.log` still receives every line. A callback passed to `log_init` is an additional sink rather than a replacement, so the standard streams and the log file stay connected alongside it.

**`build\bin\unit_test_suite_cpp.exe`** runs the C++ unit tests, entry point `src/Programs/Tests/UnitTests/unit_test_suite.cpp`. Modules: math utility, crash handler (the report directory and pending-marker plumbing; the crash paths themselves are exercised by `MikanCmd.exe -crash`, below), GLM math, serialization, mikan API, spherical harmonic lighting, and ONNX session. The `unit_test.h` macros print a `PASSED`/`FAILED` line per test and per module. The spherical harmonic module is the round-trip guard on the lighting solve described in [scene-lighting.md](./scene-lighting.md): it validates the fit against synthetic data with known ground truth and asserts the l=2 ridge actually shrinks that band. Neither ML module touches a checkpoint or requires a GPU, which is what lets both suites run unchanged on a CI runner: the ONNX module probes for DirectML and reports the result without failing when it is absent, and otherwise only checks that a missing model file fails cleanly instead of throwing. The suite also carries the ARKit wire-protocol, CUDA-GL-interop, video-device, and video-source-system modules; the CUDA-GL interop module deliberately runs early because it creates its own CUDA context.

A test accumulates its checks into the `success` flag the `unit_test.h` macros report, and no test source uses `assert()`. A check written `success&= UNIT_TEST_CHECK(expr);` prints `failed: <expr> (<file>:<line>)` above its test's `FAILED` line. A failed check does not stop the run: the remaining tests and modules still run, and the exit code is nonzero. A test returns early only where a failed check leaves the code after it nothing safe to act on.

---

## When a run crashes with no output

`CmdApp::exec` sets stdout unbuffered (`setvbuf(stdout, nullptr, _IONBF, 0)`) precisely because a piped stdout (CI) is fully buffered and a hard crash would otherwise discard everything: the last printed line is the crash site. Also check `MikanCmd.log`, since test results are written there in addition to stdout. A hard crash also leaves a minidump in the crash report folder (see [Crash reports](#crash-reports)).

`Mikan.exe` explains a startup failure it can name with a native error dialog instead of exiting silently, since the failure has left no window to draw an ImGui modal in. The failing layer records the cause with `FatalStartupError::report` (`MikanCoreApp`), keeping only the first report. `App::exec` turns it into localized text and shows it through `IMkWindowContextManager::showErrorMessageBox`, and dismissing the dialog closes the app. The one producer today is an internal shader that fails to compile. Every internal shader is required, so the dialog names the shader and carries the driver's compile log. Driver GLSL compilers differ, and a construct one accepts another can reject: the PM5544 test card once failed on an NVIDIA driver because a function-like macro's name was also used as a parameter name, so internal shaders avoid function-like macros.

On a hybrid-GPU laptop (NVIDIA Optimus, AMD switchable graphics), the driver starts an executable on the integrated GPU unless the executable asks otherwise. OpenGL then runs on the integrated GPU while CUDA device 0 is the discrete one, and CUDA can only share textures with an OpenGL context on its own device, so the ARKit plugin's CUDA-GL texture sharing and the `arkit_cuda_gl_interop` unit test fail. Shared textures between the editor and a client on different GPUs fail the same way. Every graphics executable therefore expands `MIKAN_REQUEST_DISCRETE_GPU()` (`MikanCoreApp/Public/DiscreteGpuPreference.h`) once in its entry-point file, which exports the `NvOptimusEnablement` and `AmdPowerXpressRequestHighPerformance` symbols the drivers read. They count only in the executable's export table, never in a DLL. To check whether a GL or CUDA-GL failure is GPU selection, rerun the process with the environment variable `SHIM_MCCOMPAT=0x800000001`, which forces its OpenGL onto the NVIDIA GPU.

If a process dies instantly with exit status `0xC0000135` (`STATUS_DLL_NOT_FOUND`), a runtime DLL is missing next to the executable. Known project gotcha: a locally installed GStreamer on `PATH` can satisfy DLL loads that CI cannot, so a missing post-build DLL copy passes locally and only fails in CI. Verify the DLL copy steps rather than the code. The GStreamer plugins are the exception: they never get their runtime copied, and the editor prepends the located GStreamer `bin` to its own `PATH` instead ([videosources.md](./videosources.md)). A "Could not load library" for `MikanGStreamerVideo` or `MikanARKitVideo` after the "Using GStreamer runtime at" log line means a DLL is missing from that install.

Second known gotcha: with the default `CMAKE_UNITY_BUILD=ON`, a transitively included `windows.h` in a jumbo TU can rewrite a method name that collides with a Win32 macro (`GetObject` → `GetObjectA`, likewise `SendMessage`, `CreateWindow`, ...), producing an `LNK2019` far from the real conflict. Avoid such method names; see [build.md](./build.md).

Third known gotcha, specific to the node editor: ImGui's `IM_ASSERT` is plain `assert()`, so imgui-node-editor's API-contract checks fire only in a Debug build and vanish under `NDEBUG`. Misusing that API therefore looks harmless in Release and stops the app dead in Debug. Its `Begin`/`End` pairs are not uniformly forgiving either, so read the one you are calling: `DeleteItemsAction::End` returns early when inactive and is safe to call unconditionally, while `CreateItemAction::End` asserts, so `ed::EndCreate()` may only run when `ed::BeginCreate()` returned true.

---

## Crash reports

`CrashHandler` (`src/Libraries/MikanCoreApp/Public/CrashHandler.h`) turns an unhandled crash in `Mikan` or `MikanCmd` into a report on disk, on Windows in place of the error dialog and on Linux and macOS ahead of the process dying by its signal. Nothing is uploaded anywhere. Each report is a set of files sharing one base name, `<app>_<version>_<yyyy-mm-dd_hh-mm-ss>`:

- `.dmp`: a minidump. On Windows it carries the crashing thread's context, thread info, handle data, indirectly referenced memory, and the unloaded module list, with data segments left out to keep the file within an issue attachment's size limit. On Linux and macOS it is the one Breakpad writes, which carries every thread's stack and registers and the module list.
- `.txt`: on Windows the exception code and its name, the faulting address, the module it falls in with the offset, and the crashing thread id. On Linux the signal and its name, the fault address, and the crashing thread id. On macOS neither, since Breakpad's handler there tells its callback nothing about the exception, which the minidump records.
- `.log`: a copy of the process log at the moment of the crash
- `pending_report.txt`: a marker naming the newest report. The editor consumes it on the next launch: the main menu shows a notice with a button that opens the folder, then clears the marker.

The editor writes to the `CrashReports` folder of the projects root, which is `Documents\MikanXR` on Windows, `~/MikanXR` on Linux, and `~/Documents/MikanXR` on macOS. `MikanCmd` writes to the same folder unless `-crashReportDir=<dir>` says otherwise.

### On Windows

What is caught: SEH exceptions (access violations, stack overflows, uncaught C++ exceptions), `abort()` and `std::terminate`, pure virtual calls, and CRT invalid-parameter faults. The last three arrive as CRT callbacks rather than exceptions, so the handler synthesizes an exception record for them with codes `0xE0000001` (abort), `0xE0000002` (purecall), and `0xE0000003` (invalid parameter). Not caught: `__fastfail` paths such as `/GS` stack cookie failures, which no user-mode handler can see, and anything that happens while a debugger is attached, since the debugger takes the exception first.

The dump is written by a thread created at install time, which is what lets a stack overflow on the crashing thread still produce one. The other half of that story is `SetThreadStackGuarantee` at install: after an overflow the OS needs stack of its own to dispatch the exception to the filter, and without a guaranteed slice that dispatch fails on some stack layouts and the process dies with no report (the CI runner hit exactly this while the dev machine did not). The guarantee is per thread and only the installing thread gets it, so an overflow on a worker thread is still best effort. Chromium replaces the process crash hooks during `CefInitialize`, so `App::startup` re-asserts them right after and logs a warning when they had been swapped. A CRT fault that shows up in a report as a breakpoint exception means that re-assert was lost.

`MiniDumpWriteDump` is DbgHelp, which is not thread safe, and the dump suspends every other thread while it runs. In a build with `MIKAN_TRACY` the profiler client is a second DbgHelp caller: its symbol thread loads every module's symbols when the client starts, and resolves call stacks while a viewer is connected. The two share one lock, `src/Libraries/TracyDbgHelpLock`, which compiles into the client library and which Tracy takes through its `TRACY_DBGHELP_LOCK` hook. The crash handler finds the exported lock by name in the loaded client at install, so `MikanCoreApp` does not link the client, and the writer holds the lock around the dump. A dump that starts while the symbol thread is inside DbgHelp fails or deadlocks, and a deadlock leaves the crashing thread suspended, so its wait for the writer never times out.

Symbolicating a Windows dump needs the PDBs of the build that crashed. Release builds emit them (see [build.md](./build.md)) and each GitHub release carries `Mikan_<version>_Win64_symbols.zip`. Unpack it beside the dump and open the dump in WinDbg (`.sympath+ <folder>` then `!analyze -v`), in Visual Studio, or in a minidump viewer such as CrashCatch Analyze.

### On Linux

The handler is Breakpad's (`deps/breakpad`, built by `InitialSetup.sh`). A build against libc++, which is the client SDK's libc++ flavor ([build.md](./build.md)), has no handler: `CrashHandler::install` returns false there. It takes `SIGSEGV`, `SIGABRT`, `SIGBUS`, `SIGFPE`, `SIGILL`, and `SIGTRAP`, so `abort()`, `std::terminate`, an uncaught C++ exception, and a pure virtual call all arrive as `SIGABRT`. Breakpad writes the dump from a child process it forks inside the signal handler. The crashing thread then names the dump and writes the other three files, still inside the handler, which is why that code formats text and copies the log with fixed buffers and system calls alone. The process then dies by the original signal, so a shell sees exit status 139 for a segmentation fault and 134 for an abort.

A stack overflow is caught on the thread that called `install` only. A handler for it has to run on an alternate signal stack, and Breakpad gives one to the thread that makes it. An overflow on a worker thread kills the process with no report.

Chromium replaces the signal actions during `CefInitialize` on Linux as it replaces the hooks on Windows. `App::startup` re-asserts them right after by remaking the Breakpad handler, and logs the same warning. CEF's helper processes run no handler of ours.

Symbolicating a Linux dump needs the symbol files of the build that crashed. `cmake --install build` writes one per binary under `dist/symbols/Linux64` and strips the installed binaries ([build.md](./build.md)). `tools/symbolize_minidump.sh <report.dmp> [symbols folder]` prints every thread's stack with function names and source lines, the crashed thread first. A frame from a binary whose symbol file is missing or from another build prints as a module and an offset. A dump from a binary run out of `build/bin` reads against the same symbol files, since the installed binary and the built one share a build id.

### On macOS

The handler is Breakpad's macOS one, which registers a Mach exception port for the task and answers it on a thread of its own. It takes bad accesses, bad instructions, arithmetic faults, and breakpoints as Mach exceptions, and `SIGABRT` through a signal action, so `abort()`, `std::terminate`, and an uncaught C++ exception are reported too. For a Mach exception that thread writes the dump in-process while every other thread is suspended, then names the dump and writes the other three files. A suspended thread may hold the heap's lock. An abort is written by the aborting thread from inside the signal handler. Both are why that code keeps to the fixed buffers and system calls the Linux signal handler uses. Breakpad then passes the exception on and the process dies by its signal, so a shell sees exit status 139 for a bad access and 134 for an abort.

A stack overflow is reported on any thread, since the handler does not run on the stack that overflowed. It depends on the patch the setup script applies to Breakpad ([build.md](./build.md#macos)), and its dump is about 8 MB, the whole of the main thread's stack.

`CrashHandler::ensureInstalled` compares the task's bad access port with the one Breakpad registered and remakes the handler when something replaced it, as it does for the signal actions on Linux.

Symbolicating works as on Linux, against `dist/symbols/MacArm64`. The install tree does not run yet, so the dump comes from a binary in `build/bin`, which shares its UUID with the installed copy.

### Crashing on purpose

```
build\bin\MikanCmd.exe -crash=access -crashReportDir=build\crash
build/bin/MikanCmd -crash=access -crashReportDir=build/crash
python tools/automate.py "app crash access"
```

Kinds: `access`, `abort`, `terminate`, `stackoverflow`, and on Windows `purecall` and `invalidparam`. On Windows the process exits with the exception code, and on Linux and macOS by the signal. The automation client reports the connection closed, since the reply never comes. CI runs the `MikanCmd` form on every platform. The Windows job requires the `.dmp` and `.txt` to appear. The Linux job crashes the installed, stripped `MikanCmd` with `access` and `stackoverflow`, and requires the symbolized stack of the crashed thread to name the function that crashed. The macOS job does the same with the built `MikanCmd`.

### Heap corruption

A heap corruption fault (`0xC0000374`) is a `__fastfail` path, so the crash handler never sees it and the only record is a Windows Error Reporting dump under `%LOCALAPPDATA%\CrashDumps`. It also faults where the allocator notices the damage, usually during teardown, not where the bad write or the stale read happened. Full page heap moves the fault to the offending instruction, where it is an ordinary access violation the crash handler reports:

```
reg add "HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Image File Execution Options\Mikan.exe" /v GlobalFlag /t REG_DWORD /d 0x02000000 /f
reg add "HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Image File Execution Options\Mikan.exe" /v PageHeapFlags /t REG_DWORD /d 0x3 /f
```

Both need an elevated prompt, and the key applies to every `Mikan.exe` on the machine until `reg delete` removes it. The editor runs several times slower while it is set, which also shifts thread timing enough to turn a rare race into a reliable one.

---

## GStreamer lists the NVIDIA plugin with no elements

On Linux a hardware decode that falls back with `no element "nvh264dec"` on a machine that has an NVIDIA GPU usually means a stale plugin registry. GStreamer caches what each plugin offers in `~/.cache/gstreamer-1.0/registry.x86_64.bin`, and a scan made before the NVIDIA driver was installed records `nvcodec` with no elements, which a later start does not rescan. `gst-inspect-1.0 nvcodec` then prints the plugin with `0 features` and a warning that `libcuda.so.1` was not found. Deleting the registry file makes the next start rebuild it.

---

## Stall watchdogs and the delta clamp

`App::tick` clamps the per-frame delta to 0.1 s (`deltaSeconds = fminf(now - m_lastFrameTimestamp, 0.1f)` in `src/Editor/AppCore/App.cpp`), and that clamped value propagates down the entire update chain (`MainWindow` to `ProjectManager` to systems to device managers). A watchdog or timeout that accumulates `deltaSeconds` therefore badly under-counts across a freeze: after a debugger breakpoint resumes, the delta is still at most 0.1 s, so an N-second timeout takes another N real seconds to trip instead of firing immediately. Stall detection must store a `std::chrono::steady_clock::time_point` and compare against `steady_clock::now()` (which keeps advancing while threads are frozen), never `+= deltaSeconds`. `MikanGStreamerVideoDevice`'s frame-stall watchdog is the reference implementation of the correct pattern.

---

## In-process GStreamer decode failures

`Failed to load plugin ... The specified procedure could not be found` when loading `nvh264dec`/`d3d11h264dec` is a PATH problem, not a D3D11/CUDA conflict. That message is `ERROR_PROC_NOT_FOUND`: a dependency did load, but was missing an export the plugin needed.

`libgstnvcodec.dll` links the MinGW runtime (`libstdc++-6.dll`, `libgcc_s_seh-1.dll`, `libwinpthread-1.dll`) alongside the GStreamer libraries. Git for Windows ships its own copies of all three in `C:\Program Files\Git\mingw64\bin`, built from a different GCC. That directory is not on the machine PATH, but Git Bash prepends it to the PATH of anything launched from a Git Bash shell. The loader then resolves the plugin's imports against Git's copies and the load fails. The software decoder `openh264dec` survives it, which is what makes the failure look decoder specific.

So launching `Mikan.exe` from Git Bash silently forces the software decode tier, while the same binary launched from Explorer, Visual Studio, or `cmd` gets hardware decode. Verified both ways: with the machine PATH the ARKit device logs `Decoded CUDA video frame` and never emits the fallback message.

The same cause also presents as `Hardware decode pipeline unavailable ... link has no sink`, logged by `MikanARKitVideoDevice::openOnThread` before it falls back to software. That message reads like a pipeline construction bug rather than a loader problem, because by the time linking is attempted the unloadable element simply does not exist. Do not take the wording as evidence against the PATH explanation.

Filtering the offending directory out of `PATH` needs care from a shell: Git Bash lists it as `/mingw64/bin`, not as anything containing `Program Files/Git`, so a filter written against the Windows-style spelling silently keeps it. Retaining only the `/c/`-prefixed entries is a reliable way to get a Windows-equivalent `PATH`. Note that this also drops `/usr/bin`, so anything invoked through it (`nohup`, `timeout`) must be called by absolute path or avoided.

Before suspecting pipeline code, check how the process was launched, then run the identical pipeline string through a standalone `gst-launch-1.0.exe`. A failed hardware open also produces harmless `GStreamer-CRITICAL`/`GLib-GObject-CRITICAL` assertion spam (GStreamer's own cleanup on this failure mode); it does not crash the process.

## ARKit video silence watchdog

`No video frame received for 10s - reopening video pipeline` from `MikanARKitVideoDevice::update` is the device's silence watchdog, not a decode failure. It fires when the phone stops sending: the stream paused in the app, the app in the background, or no frames captured yet after a launch. The device rebuilds its pipeline and logs `Video stream started` on the next decoded frame, so a log that alternates the two lines is a sender that keeps going quiet. Check the phone first: `arkit send stats` over the automation server reports `framesCaptured` and `packetsSent`, and a count that stands still is the answer. Relaunching the app against a running editor does not trip the watchdog: the stream carries a fixed SSRC and the jitter buffer rides through the sequence restart, verified three times in a row with hardware decode at 30 fps.

---

## Spout logging

Spout keeps its own diagnostics, and Spout 2.007 exposes no log callback: `EnableSpoutLog()` allocates a console window titled "Spout Log" over the host process, and `EnableSpoutLogFile()` appends to a file. Both flags live in module globals, so one call configures every sender and receiver in that module. Spout logging is off by default everywhere.

The editor turns it on through `SpoutLogRelay` (`src/Editor/Interprocess/SpoutLogRelay.cpp`), owned by `App` and gated on the `spoutLogEnabled` setting in `AppSettingsConfig` (the "Relay Spout Logs" checkbox in the project Settings panel, off by default). Enabling it points Spout's file logging at `MikanSpout.log` next to `MikanXR.log` at verbose level, and `App::tick` tails the new bytes each frame into the logger under the `Spout` scope, so Spout's output lands in the log panel and `MikanXR.log` with no extra window. Level tags map `[warning]`/`[error]`/`[fatal]` onto the matching severity; `[notice]` and untagged verbose lines log as info.

Client processes (and the editor's own sender path inside `MikanSharedTexture`) have no settings file to read, so they gate on the `MIKAN_SPOUT_LOG` environment variable instead, applied once per process in `SharedTextureWriter.cpp`:

- unset, `0`, `off`: no Spout logging (default)
- `console`, `1`, `on`, `true`: Spout's own console window
- `file`: `MikanSpoutSender.log` in the Spout log folder (`%APPDATA%\Spout`)

The variable wins over the editor setting. When it is set, `SpoutLogRelay` logs one line saying so and stands down, so the two never fight over Spout's log destination.

`MikanSpoutTestSender` ([commands.md](./commands.md)) is a Spout sender with known content to test a Spout texture source or a surface against.

---

## PipeWire shared textures

On Linux a shared texture is a PipeWire video node, and PipeWire's own tools show what the transport is doing:

- `pw-dump` lists every node with its properties, so a sender that never appears failed before connecting
- `pw-link -o` and `pw-link -i` list output and input ports, and `pw-link <output> <input>` links a sender to a receiver by hand
- `pw-top` shows which nodes are running and their rates

A writer and a receiver each log one line per node when the link is made, naming the size and either the DMA-BUF modifier or "memory buffers". Memory buffers between a sender and a receiver on the same GPU mean the sender's context was not made through EGL, or its display does not name a render node. `MikanSharedTextureTest` ([commands.md](./commands.md)) is a sender with known content to test a receiver against.

Two things to know when the consumer is OBS with obs-pwvideo:

- With WirePlumber 0.4, which Ubuntu 24.04 ships, a source whose target node is missing gets linked to the default video source, which on a laptop is the webcam. It happens when OBS starts before the editor, and when the editor restarts while OBS runs. `pw-link -l` shows the link, and `pw-link -d <output> <input>` removes it. Restarting OBS with the editor already running links it to the right node.
- OBS's websocket `GetSourceScreenshot` returns an empty image for a PipeWire Video Source that is drawing correctly in the preview, so a drive cannot check OBS's picture that way.

## Syphon shared textures

On macOS a shared texture is a Syphon server. Any Syphon client lists the servers, a client's buffers included, as `<name>` under the application that owns them.

- A server that is never listed, or a receiver that never links, in a process with no window: nothing turns its main run loop. Syphon's directory lives on distributed notifications delivered there.
- `SyphonTextureReceiver` logs "linked to the server" when it finds its sender and "is gone" when the server retires. A client that connects and never links has not allocated its render target, which a test client does on its first frame event.
- A receiver that logs "linked to the server" and never shows a picture, on a checkout set up before the OpenGL client's patch: `deps/syphon` is the unpatched library ([build.md](./build.md)).
- The editor's output can be checked with no screen through OBS's websocket server: a `syphon-input` source whose `uuid` setting is the server's, and `SaveSourceScreenshot` of the scene.
- `SyphonMetalTextureWriter` logs once when the client set no command queue. Its copies then have no order against the client's rendering, and a frame can be read before it is drawn.
- The half float line from `SharedTextureWriteAccessor::initialize` means a client asked for `RGBA16F` and is sending 8-bit.

`MikanSharedTextureTest` ([commands.md](./commands.md)) is a sender with known content to test a receiver against.

## SteamVR tracking

The plugin logs under `MikanSteamVRManager::connect` when it connects and when an attempt fails, with SteamVR's own reason. Attempts never stop, so a failure is logged once and again only when the reason changes. "SteamVR is not running. Tracking resumes when it is started." means SteamVR quit or was killed after the editor connected, and the editor is waiting for someone to start it. SteamVR's side of the story is in its log folder, `<Steam>/logs` (`~/.steam/debian-installation/logs` for the Debian Steam package):

- `vrserver.txt`: which drivers loaded and which devices they found
- `vrcompositor.txt`: why the compositor did not start
- `vrclient_Mikan.txt`: the editor's connection as SteamVR's client library saw it

Tracking with trackers and no headset needs SteamVR set up for it: the null driver standing in as the headset, and the lighthouse driver left active beside it. The editor does this itself ([modules.md](./modules.md)), and what it writes into `<Steam>/config/steamvr.vrsettings` is these four values:

```json
{
	"steamvr": { "requireHmd": false, "forcedDriver": "null", "activateMultipleDrivers": true },
	"driver_null": { "enable": true }
}
```

The editor does not put the settings back. When it applies them it leaves a copy of the file as it was at `steamvr.vrsettings.mikanxr-backup`, replacing an older copy. A recenter of a tracking volume replaces SteamVR's room setup the same way, and the first one leaves a copy of an existing `chaperone_info.vrchap` at `chaperone_info.vrchap.mikanxr-backup`. To go back to a headset setup, close SteamVR, copy the backups over their files, and run SteamVR's room setup if there was none to copy back. The next project that tracks asks before applying the settings again.

SteamVR's room setup window opens on every start while SteamVR has no room setup for its current base stations, which the Pipeline panel's SteamVR box reports as "not recentered". A recenter gives it one. SteamVR estimates the tilt of its tracking space again on every start, and logs it as "Setting universe tilt". The estimate moves by a few tenths of a degree between starts, which moves the stage origin by about a centimeter at room scale. A room setup does not prevent that, since it is anchored to the same space.

On Linux the compositor logs "VR requires direct mode" and exits with these settings, which is expected: the null headset has no display. The editor then logs "Connected without SteamVR's compositor" and tracking works.

A SteamVR with no headset and without these settings stays running and refuses every application with "Hmd Not Found", its own `vrcmd` included. The editor counts that refusal as SteamVR running, and asks it to quit with `vrcmd --util --send-vrevent 700`, since a utility connection is the one kind it still accepts.

On Linux SteamVR does not pick up a Watchman dongle that is plugged in, or replugged, while it runs. Its trackers stay gone until SteamVR restarts, and the editor reconnects by itself once it has. A tracker that wakes and goes back to sleep has no dongle bound to it in view: each dongle carries one tracker.

A tracker's mount reads "tracking lost" only when the tracker sees no base station at all. With one base station still in view SteamVR keeps reporting it tracked, with a pose that drifts by centimeters.

SteamVR keeps running after an editor exits that did not change its settings. If a second editor cannot bind port 8080, `ss -ltnp` shows whether a SteamVR process is holding it, which is what an inherited socket looks like.

## DMX output not reaching a controller

`MikanDMX` sends E1.31 multicast (`239.255.<hi>.<lo>` per universe, port 5568) from the interface named by the DMX system's `network_interface_ip`. At the default `0.0.0.0` Windows picks the egress by the lowest-metric route for `224.0.0.0/4`, which on a multi-homed machine (a second Ethernet port, a VPN adapter) is often not the controller's network, and nothing errors: the packets simply leave elsewhere. `route print -4` shows the candidate interfaces and metrics. Set the interface to the address on the controller's subnet; `UdpMulticastSocket::open` sets `IP_MULTICAST_IF` from it, since a bind alone does not choose the multicast egress on Windows. A quick way to separate network from editor faults is a scratch Python sender that builds one E1.31 packet and sends it with `IP_MULTICAST_IF` forced to each candidate interface while watching the fixture. Note that an ESPixelStick in multicast mode binds its socket to the group address and ignores unicast to its own IP, and in unicast mode the reverse, so a unicast test only means something when the controller is configured for it.

## Profiling (Tracy)

A build configured with `MIKAN_TRACY` carries the Tracy 0.15.0 client ([build.md](./build.md#configuring)). It records nothing until a viewer connects, and listens on localhost alone, on port 8287. `RunProfiler.bat` starts the viewer against it, and `tracy-capture` records without one ([commands.md](./commands.md#profiling)). `Mikan.exe` and `MikanCmd.exe` both carry the client, so the tests and the headless commands can be profiled the same way.

What a capture holds:

- The frame set: one frame per `App::tick`.

- CPU zones through the tick, the window update and render, the app stages, the compositor, and node evaluation, plus the `Camera sample` zone the WMF capture backend opens in its plugin.

- GPU zones, timed by OpenGL timer queries: `Stage viewport`, `Stage UI`, `Composite frame`, and the stencil and depth mask passes of the compositor's nodes.

- The `Present` zone, which is the buffer swap and any wait for vsync.

- Named threads: `Main` and the editor's long-lived workers.

Launch with `-waitForProfiler` to block startup until a viewer connects, which is how initialization is profiled. A build without the client logs a warning and continues.

Run the app as administrator for context switches and sampled call stacks.

Application code opens zones through the `MIKAN_PROFILE_*` macros in `MikanProfiler.h` (MikanCommon's `COREAPP` set, reached through `MikanCoreApp`) and `MikanProfilerGpu.h` (`MikanRenderer`), never Tracy's own, and every macro is empty in a build without the client. The CPU macros are shared with MikanTrack, so a change to one is a MikanCommon change. A zone's name is a string literal, because the profiler keeps the pointer. Any target that links `MikanCoreApp` can open CPU zones, the plugins included, because the client is one shared library.

The client is built with Tracy's manual lifetime, so loading it starts nothing. The entry points of `Mikan` and `MikanCmd` start it with `MIKAN_PROFILE_STARTUP()` and stop it after the app is destroyed. The Chromium helper processes run the same executable and leave `main` through `CefExecuteProcess`, so in `Mikan` the start comes after that call. A client in every helper would put its threads in Chromium's Linux zygote, which then cannot fork the GPU process, and the editor exits at startup. Every macro records nothing in a process that never started the client, such as a helper, `unit_test_suite_cpp`, or a client test program.

The client is built without Tracy's crash handler (`TRACY_NO_CRASH_HANDLER`). That handler installs itself when a viewer connects, in place of the crash reporter's and without calling it, so a crash under a viewer would leave no report. The cost is that the viewer shows no crash message of its own: the capture just ends, and the report is in the `CrashReports` folder as usual.

The GPU timer queries belong to one GL context, the main window's, which `MainWindow::startup` registers with `MIKAN_PROFILE_GPU_CONTEXT()`. Every editor window draws through that context. `MkGpuProfiler` compares it with the context that is current, which the window manager reports, so a GPU zone reached under another context or in a run that never opened the main window does nothing.

---

## Other diagnostic surfaces

- **ML capture runs.** `OnnxSession` logs each loaded model with the execution provider it actually got (`Loaded <path> (EP: DirectML|CUDA|CoreML|CPU) in <seconds> s`) plus every input and output shape, so a session that fell back from the GPU provider to the CPU is visible rather than just slow, and so is a provider that spends its time building the session. On macOS most graphs log `EP: CPU` by design ([modules.md](./modules.md)). `MoGeInference::run` additionally logs the inputs the metric recovery depended on (`fov_x=... shift=... metric_scale=...`); a wrong FOV reaching the model is the first suspect when a depth proxy comes out the wrong size, and that line settles it. See [scene-lighting.md](./scene-lighting.md) and [depth-proxy-mesh.md](./depth-proxy-mesh.md).

- **Bad UI strings.** `View > Show String Keys` (F9) replaces every localized string with its own key, so a string that reads wrong names itself where it is drawn, and `View > ID Stack Tool` reports the key of whatever interactive widget is hovered. A key visible with the mode off is one no table defines. See [localization.md](./localization.md).

- **Node graph errors.** Failed compositor/shape graph evaluations accumulate `NodeEvaluationError` values on the owning component (`getLastNodeEvalErrors()`); `CompositorNodeEditorWindow` and `ShapeNodeEditorWindow` read and display them each frame.

- **Automation server.** A loopback TCP text command channel on port 21120 for driving and inspecting a running `Mikan.exe`: stage control, property read/write, function invokes, screenshots, Lua eval, and log tail. Off by default, so launch with `-automationServer` or turn it on in the project settings panel. See [automation.md](./automation.md).

- **Lua debugger.** `LuaDebugServer` listens on TCP 21110 (LRDB protocol, VSCode `vscode-lrdb` extension). It listens on loopback only, so the debugger runs on the same machine as the editor. Open the project folder in VSCode, set breakpoints in any project script file, and run the generated "Attach to MikanXR Lua" launch configuration; the project's script context is already hooked, since it attaches itself when its Lua state is created. `lrdb_break()` forces a programmatic break. Details in [scripting.md](./scripting.md).

- **Lua errors.** Every script failure is logged with its Lua traceback and opens the script error dialog in the editor, where an entry with a resolved file and line opens the code editor there. A load error (a file that fails to run, defines no `ScriptBehavior` class, or throws in `init`) disposes the whole script state; a trigger, HTTP trigger, message, sequence, or coroutine error leaves it running. Details in [scripting.md](./scripting.md).

- **Websocket server.** `WebsocketClientMessageTransport` logs listen errors, and `InterprocessMessageServerMux` logs malformed, unroutable and refused requests, at warning level. There is no full per-message wire log. The `MikanXR/IXWebSocket` fork leaves the server-side send non-blocking: upstream flushes on the caller's thread through the same select interrupt the connection's poll thread waits on, which once wedged a connection sending a fragmented frame. Model geometry, the payload that used to trip it, now travels over HTTP.

- **GL state stack debug.** `App::tickWindows` has a static `bDebugPrintStack` flag that, when flipped in a debugger, makes `MkStateStack` print state push/pop activity for one frame.

- **Uninitialized members.** A value that differs between Debug and Release, or between two runs, is often a member no constructor sets. The repo's `.clang-tidy` reports those on demand ([commands.md](./commands.md), Static analysis).

- **Client-side logging.** Client apps get their own logger (`MikanClientLogger` inside `MikanClientCore`); the `LoggerSettings::log_callback` hook lets an embedding app route editor-side log lines into its own sink.
