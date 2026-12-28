<!--
SPDX-AI-Disclosure: ai-generated
SPDX-AI-Provider: Anthropic
-->

# Automation server

How to drive and inspect a running `Mikan.exe` over the automation server: a loopback TCP text channel for test scripts and AI tooling. It is deliberately separate from the websocket client API, which serves shipped client applications ([wire-protocol.md](./wire-protocol.md)), and it complements the headless `MikanCmd.exe` commands ([commands.md](./commands.md)), which cover code paths that need no running editor. The server lives in `src/Editor/Server/AutomationServer`. The line socket under it (`AutomationSocket`) and the text protocol (`AutomationProtocol`) are MikanCommon's `APP` set, shared with MikanTrack and compiled into the editor ([build.md](./build.md)). The server is pumped once per frame on the main thread from `MainWindow::update`, so commands run synchronously against editor state.

---

## Enabling and port

The server is off by default. The channel drives, inspects and scripts the editor, so any local process that reaches it owns the session, and a shipped editor has no reason to be listening. It binds 127.0.0.1 only. The default port is 21120 (clear of the websocket 8080, HTTP 8090, and Lua debugger 21110 ports). Of those, only the HTTP server can be opened to the LAN, by a setting in the HTTP Triggers panel, for the phone's capture upload.

- `automationServerEnabled` in `AppSettingsConfig` turns it on, and the Automation section of the project settings panel is the switch for it. Toggling there opens or closes the listener immediately, with no restart.

- `-automationServer` on the command line turns it on for that launch without touching the setting, which is how a drive script gets a channel on a machine that leaves it off.

- `-automationPort=<n>` overrides the port and implies `-automationServer`, since a port with nothing listening is a trap.

- `-noAutomationServer` holds the listener closed for the whole session, overriding both the setting and the flags. The settings checkbox shows as disabled in that session rather than as a control that does nothing.

- The port persists in `AppSettingsConfig` under `automationServerPort`. Editing it in the settings panel rebinds an open listener, and the edit commits on Enter rather than on each keystroke.

- A failed bind logs an error and the editor runs on without the channel. The settings panel reports the listener state rather than the setting, so a failed bind and a `-automationPort` override are both visible there.

The command namespaces register whether or not the listener opens, so the registry survives the listener being toggled off and on.

## Protocol

One client at a time. Commands are newline-terminated text lines (an optional trailing `\r` is stripped). Tokens split on spaces and tabs; a double-quoted span groups spaces into one token, with `\"` and `\\` escapes inside quotes.

Every command answers with one framed reply: a line holding the reply's content line count, then exactly that many content lines. A single value is `1` then the value. A success with nothing to say is just `0`. An error is `1` then one line `<namespace> <verb>: <message>`. An unknown namespace replies naming the valid namespaces. Nothing falls through silently, so a client awaits each reply and stays in sync.

Stage transitions land on the frame after the command that requested them, so a drive that pushes a stage waits a frame (or polls `app info`) before acting on the new stage.

## Commands

`help` lists every registered command.

### App control (app)

- `app info` replies the current stage name, the parent stage name (`none` at the root), and the loaded project path (`none` when no project is loaded)
- `app push <stageName>` / `app pop` push a registered app stage by name, or pop back to the parent stage
- `app open <projectPath>` / `app new <projectPath>` / `app resume` open, create, or resume a project (routed to the main menu stage's remote control commands, so they answer an error outside the main menu)
- `app quit` requests a clean shutdown, the same path as the window close button
- `app crash <kind>` crashes the editor on purpose to exercise the crash reporter (kinds: `access`, `abort`, `terminate`, `purecall`, `invalidparam`, `stackoverflow`; see [debugging.md](./debugging.md)). No reply ever comes: the client sees the connection close, and `tools/automate.py` exits with its closed-connection error.

### Stage commands (stage)

`stage <command> [parameters...]` passes a command to the current app stage's `IRemoteControllable::handleRemoteControlCommand`, the same channel the websocket `MikanRemoteControlCommand` request uses. The stage's result strings become the reply lines. A command sent before the current stage has been entered, in the first frames after startup, replies with an error. The calibration stages answer commands such as `get_state` and `begin`; a stage that does not recognize the command answers an error naming the stage.

`AlignCameraByOriginMarker` answers four, which is enough to drive a whole alignment headlessly:

- `get_state` replies the menu state (`verifySetup`, `capturing`, `testCalibration`, ...)
- `get_marker_visible` replies whether the origin marker is currently detected
- `begin` starts sampling, failing unless the stage is in `verifySetup` with the marker visible
- `restart` discards the samples and returns to `verifySetup`

Reach the stage with `function invoke CameraObjectSystem <cameraId> align_camera`, which is what the editor's own Align Camera button calls.

`VideoSourceSettings` records captures from the source it was opened on through the guided flow of a kind ([videosources.md](./videosources.md)):

- `get_video_source_component_id` replies the source's component id
- `capture_start <stillphoto|stillcamera|trackcamera>` begins a flow, failing for `trackcamera` when no camera on the source has a tracked pose
- `capture_advance` takes the current step's primary action: the marker image, the plate image, start recording, or stop recording. It fails while a shot is still being written, so poll `get_capture_state` for `state waiting` between steps.
- `capture_cancel` drops the flow and its working directory
- `get_capture_state` replies `kind`, `step` (`idle`, `marker_image`, `plate_image`, `ready_to_record`, `recording`, `packing`), `state` (`idle`, `waiting`, `recording`, `finishing`, `packing`), `frames`, `dropped`, `last` (the stored path of the last capture written), `sidecar`, `sidecar_skip`, `backend`, `error`, and `can_track_camera` lines
- `return` pops the stage

Reach it with `function invoke <VideoSourceSystem> <componentId> show_video_source_settings`, since `app push VideoSourceSettings` gives the stage no source.

`TextureSourceSettings` draws one buffer of the texture source it was opened on ([remote-clients.md](./remote-clients.md) for the remote sources):

- `get_texture_source_component_id` replies the source's component id
- `get_display_buffer` replies the buffer being drawn: `color`, `alpha`, `depth` or `shadow`
- `set_display_buffer <color|alpha|depth|shadow>` chooses it, failing for `depth` or `shadow` on a source that carries neither
- `status` replies `buffer`, `has_texture` and `size` lines for the chosen buffer, and for a remote source a `standing` line: `not_invited`, `waiting_for_client`, `client_waiting`, `connecting`, `no_picture`, `link_too_slow`, `receiving` or `ended`
- `return` pops the stage

Reach it with `function invoke <TextureSourceSystem> <componentId> show_texture_source_settings`, since `app push TextureSourceSettings` gives the stage no source. A local client source asks for a camera in a dialog first, which `stage select_camera <cameraId>` answers. The remote sources and the Spout source ask nothing. `screenshot window` captures what the stage draws.

`OcclusionMeshBuild` fuses a file video source's LiDAR take into a model stencil ([occlusion-mesh.md](./occlusion-mesh.md)):

- `get_state` replies the menu state (`verifyTake`, `building`, `failed`, `verifyMesh`, `buildComplete`)
- `get_take_info` replies `frames`, `depth_width`, `depth_height`, and `session_id` lines
- `set_option <voxel_preset|keyframe_stride|path_radius|texture> <value>` sets a build option while in `verifyTake` (`room`/`tabletop`, an integer, metres with 0 for no trim, `on`/`off`)
- `set_option bounds <lo.x> <lo.y> <lo.z> <hi.x> <hi.y> <hi.z>` fuses the next build inside that box in the take's ARKit world, and `set_option bounds auto` returns to the computed bounds, while in `verifyTake`
- `set_option view <textured|shaded|coverage|observations|directions|angle|contradiction|distance>` switches what the preview shows once a mesh exists, failing for a view the build cannot show
- `frame_mesh` re-centres the orbit camera on the mesh
- `build` starts the worker, `get_progress` replies `phase`, `frames`, `total`, and `elapsed` lines while it runs
- `get_summary` replies the triangle counts, grid, frames fused, `voxels_clipped`, `texture_views <used> <decoded>`, `triangles_untextured`, `atlas <width> <height>`, the `coverage_good`, `coverage_weak`, and `coverage_unseen` area shares, `bounds <lo> <hi>`, `bounds_overridden` and `voxel_grown` as 0 or 1, and the preview `view` once a mesh exists
- `apply` creates the stencil and replies `created` or `failed`
- `cancel` stops a build in progress or discards a result, `return` pops the stage

Reach it with `function invoke FileVideoSourceSystem <componentId> build_occlusion_mesh`, which refuses a source not playing a `trackcamera` capture with depth, or one without a solved alignment, through a message box rather than entering the stage.

`OcclusionMatteBuild` segments a file video source's take against the project's model stencils and writes the matte sidecar beside the capture ([occlusion-matte.md](./occlusion-matte.md)):

- `get_state` replies the menu state (`verifyTake`, `building`, `failed`, `buildComplete`)
- `set_option <model|band|scale|step|crop> <value>` sets a build option while in `verifyTake` (`small`/`tiny`, the band half width in video pixels, `1` or `2` for the matte's fraction of the video size, the frame step, `1` or `0` for whether a small contour is prompted on a crop of its own)
- `build` starts the worker and replies the state it left the stage in: `building`, or `verifyTake` while the model download dialog waits for the operator
- `status` replies `state`, `phase` (`idle`, `decoding`, `complete`), `frames`, `total`, and `elapsed` lines, then after a build `records`, `matte <width> <height>`, `segmented`, `held`, `unmatched`, `runs`, `dropped`, `segment_seconds`, `seconds`, and `sidecar <path>`, or `failure <reason>` after a failed one
- `cancel` stops a build in progress or discards a result, `return` pops the stage

Reach it with `function invoke FileVideoSourceSystem <componentId> build_occlusion_matte`, which refuses a source not playing a `trackcamera` capture with a movie, one without a solved alignment, or a project with no enabled model stencil, through a message box rather than entering the stage. The segmenter's model is fetched through the model download dialog on the first build, so a scripted run installs it beforehand with `MikanCmd.exe -fetchModels -model=sam2_small`. A finished build reopens the source's matte reader, so playback uses it at once.

`StencilAlignment` places a model stencil on the object it was modeled from ([calibration.md](./calibration.md)). Pixels are in the undistorted picture at the camera's calibrated size, from the top-left, and vertices are in the stencil's local space:

- `get_state` replies the menu state (`pendingVideoStart`, `verifyInitialCameraSetup`, `capturePixel`, `captureVertex`, `traceOutline`, `review`, ...)
- `begin` holds the video frame, failing unless the stage is in `verifyInitialCameraSetup` and the camera has a lens calibration and a pose
- `add_pair <pixel.x> <pixel.y> <vertex.x> <vertex.y> <vertex.z>` adds a point pair and solves, and `remove_pair <index>` removes one by its index from 0
- `set_upright <0|1>` chooses whether the stencil's tilt is kept
- `add_outline <x0> <y0> <x1> <y1> [...]` adds one traced line, and `clear_outline` removes them all
- `refine` fits the model's edges to the traced lines
- `get_result` replies `status` (`none`, `solved`, `not_enough_input`, `undetermined`, `no_fit`), `pose_source` (`original`, `points`, `outline`), `upright`, `points`, `point_errors`, `mean_point_error`, `mean_outline_error`, `mm_per_pixel_error`, `position` and `rotation` (w x y z) lines. The commands that solve reply the same.
- `apply` moves the stencil and pops the stage, `restart` returns to live video, `cancel` pops the stage and leaves the stencil where it was

Reach it with `function invoke ModelStencilSystem <componentId> align_stencil`, which asks for a camera in a dialog, then `stage select_camera <cameraId>` to answer it. The project stage's `select_camera` answers that dialog for any function that opens it, and replies an error when none is open.

### Scene introspection (system, component, property, function)

These reach every object system and component through the property and function databases ([objects.md](./objects.md)).

- `system list` replies one object system class name per line
- `component list <system> [componentClass]` replies `<componentId> <componentClass>` per live component
- `component create <system> <componentClass> [parentId]` creates an object and replies the new component id. Without a parent id it is the raw constructor: the system's primary component type with a default definition, under no parent, and a fixture at universe 1, channel 1. Creating a `SceneComponent` also creates the compositor it owns, and `CompositorObjectSystem` refuses a create of its own
- With a parent id the object is made by the same function as the outliner's add button, so it comes out as the button makes it: a spot light or pixel grid on the first DMX channels no other fixture of the project uses, a stencil or shape at the button's size. The class decides the parent it takes:
	- a stage for `RGBSpotLightComponent`, `RGBPixelGridComponent`, `DMXFixtureGroupComponent`, `CameraComponent` and `SceneComponent`
	- a scene, anchor, stencil or shape for `AnchorComponent`, the quad, box and model stencils, and the quad, box, model and surface shapes
	- a light group for `DMXPresetComponent` and `DMXSequenceComponent`
	- a VR or marker tracking volume for `StageComponent`
	- a VR tracking volume for `TrackingMountComponent`
- A parented create fails without creating anything when the class takes no parent, the system does not own the class, the id is not a number or names no component, or the parent is of the wrong kind. The error names what was expected (`parent 12 is a 'CameraComponent', expected a stage (StageComponent)`)
- `component destroy <system> <componentId>` destroys the object owning the component. A system whose objects another object owns refuses (`MikanObjectSystem::allowsObjectDestroyRequests`): a compositor goes only with its scene
- `property list [system] [componentClass]` replies `<system> <componentClass> <name> <type> <ro|rw>` per property
- `property get <system> <componentId> <name>` replies the value as text
- `property set <system> <componentId> <name> <value...>` writes a property, coercing the value tokens to the descriptor's type
- `function list [system] [componentClass]` replies `<system> <componentClass> <functionName> <displayName>` per function
- `function invoke <system> <componentId> <name>` invokes a function (functions take no arguments; the pattern is set properties, then invoke)

A component id of `-1` targets the system itself in `property get`/`set` and `function invoke`.

A take recorder output records the take under the composite as a recording folder of shots ([compositor.md](./compositor.md), [shot-export.md](./shot-export.md)):

- `component create TakeRecorderOutputSystem TakeRecorderOutputComponent` adds an enabled output and replies its id
- `function invoke TakeRecorderOutputSystem <id> start_recording` arms it, and the next composited frame begins the recording, once its audio sources have opened and delivered audio, or 500 ms have passed since the last one opened
- `function invoke TakeRecorderOutputSystem <id> stop_recording` disarms it or finishes the recording
- `property get TakeRecorderOutputSystem <id> take_recorder_status` reads `armed`, `recording N frames (D dropped)` with `, shot K` appended past the first shot, `finishing`, and `idle` once every shot is written, or the error that ended the last recording. While armed or recording it appends the audio stem count, `opening <label>` per source still opening, and any source that failed, lost its device, or is muted (`recording 344 frames (0 dropped), 1 audio stem, desktop muted`)
- `property get|set TakeRecorderOutputSystem <id> output_folder` reads or sets the folder recordings land in, empty for `<project>/recordings`. The set is refused while the output is armed or recording. The property is hidden from the property sheet and from clients
- `property get TakeRecorderOutputSystem <id> last_recording_path` reads the last recording folder, project relative when it is under the project
- `property get|set TakeRecorderOutputSystem <id> audio_sources` reads or replaces the audio source list as JSON text, an array of `{"device_id", "kind", "label"}` objects with an empty device id naming the default device and `kind` either `input` or `loopback`. The set sanitizes the labels and is refused while the output is armed or recording. The property is hidden from the property sheet and from clients
- `property get|set TakeRecorderOutputSystem <id> muted_audio_sources` reads or replaces the muted labels as a JSON array of strings. The set is refused while the output is armed or recording, for text that is not an array of strings, and for a label not in `audio_sources`, changing nothing. Mutes are not saved and make no undo entry
- `property get TakeRecorderOutputSystem <id> audio_levels` reads each source's meter as a JSON array of `{"label", "state", "level_db", "peak_db", "muted"}`, with `"error"` when the state is `failed`. The state is `opening`, `receiving`, `no_audio` or `failed`. A read keeps the meters running for half a second, so a drive polls it and needs no panel, and the first read finds them all `opening`

A drive that records stems from the default devices and checks them in the recording's shot folders (`audio/<label>.wav`, listed in `shot.json`), quoted for a POSIX shell, where the JSON text is one quoted string with each inner quote escaped:

```
python tools/automate.py 'property set TakeRecorderOutputSystem <id> audio_sources "[{\"device_id\":\"\",\"kind\":\"input\",\"label\":\"mic\"},{\"device_id\":\"\",\"kind\":\"loopback\",\"label\":\"desktop\"}]"' "function invoke TakeRecorderOutputSystem <id> start_recording" sleep:10 "function invoke TakeRecorderOutputSystem <id> stop_recording" "until:property get TakeRecorderOutputSystem <id> take_recorder_status:idle" "log tail 10 info"
```

A `property set` mutates the component's definition, and the project autosave persists it to the project file a few seconds later. A drive that mutates project state restores the original value and waits out the autosave cooldown before quitting, or its last write may not be the one on disk.

Value syntax for `property get`/`set`:

- booleans are `true`/`false`
- vectors take one numeric token per component (`property set ... relative_position 0 1.5 0`)
- quaternions order their components w x y z
- matrices take 16 floats in `MikanMatrix4f` field order (x0 x1 x2 x3 y0 ... w3)
- strings with spaces are quoted (`"My Anchor"`); a bare string may span tokens, which rejoin with single spaces
- a backslash is literal in a bare string, and inside quotes only `\"` and `\\` are escapes, so a Windows device path is either bare (`\\?\usb#vid_046d...`) or quoted with each backslash doubled. A shell of its own may eat a backslash run before the client sees it, so check the command the client echoes rather than the one that was typed
- int arrays take one integer token per element and accept a set (`property set ... fixture_ids 1052 1118`)
- other array, map, and object typed properties read back as formatted text but refuse a set

### Screenshots (screenshot)

- `screenshot compositor [componentId] [path]` writes the composited frame to a PNG and replies the absolute path. Without a component id it captures the current scene's compositor. Without a path it writes `mikan_compositor.png` in the working directory, overwritten each capture.
- `screenshot video [componentId] [path]` writes the camera picture under that composite instead: the latest undistorted video frame, with no layers drawn over it. It needs the compositor to be running, but no client. Default `mikan_video.png`.
- `screenshot window [windowIndex] [path]` writes a window's back buffer (the editor UI included) at the end of that window's frame render, replying the absolute path once the capture lands. The index comes from `window list`; omitting it means the main window. Default `mikan_window.png`.
- `screenshot viewport <viewportId> [path]` writes a torn-out panel's OS window the same way, read between its render and its swap in the main window's platform window pass. The id comes from `gui viewports`, and the image is that window's client area, so its pixels are the coordinates `input ... viewport` takes. The main viewport's id captures the main window. A viewport that does not render that frame (closed, hidden, minimized) answers with an error. Default `mikan_viewport.png`.

### Windows (window)

- `window list` replies `<index> <width>x<height> <title>` per open window, main window first. The index is the handle the `screenshot` and `input` commands take, and it shifts as windows open and close, so list before driving rather than hard-coding one. The size is in window units, as every `input` position is. On a Retina display a capture has two pixels for each unit in each direction, so a position read off a capture is halved before it is sent.
- `window focus <windowIndex>` raises the window and gives it OS focus

### Torn-out panels (gui)

A panel dragged past the main window's edge becomes its own OS window, which ImGui calls a viewport. These windows belong to the main window's GUI context rather than to the app's window list, so `window list` does not show them. They are addressed by ImGui viewport id instead.

- `gui viewports` replies `<viewportId> <x>,<y> <width>x<height> <windowIds...>` per viewport of the main window, main viewport first. The rect is in desktop pixels, and each window id is the stable part of a panel's ImGui name (the English title after `###`), quoted when it holds a space, so it pastes straight into `gui float`.

- `gui float <windowId> <x> <y> [<width> <height>]` undocks a panel drawn last frame and moves it to a desktop position, which is how a drive reaches the torn-out state a hand drag would produce. A position outside the main window gives the panel its own OS window. The move applies at the start of the next GUI frame, so poll `gui viewports` after it. The ids are the panel titles:
	- `Scene`
	- `"Compositor Output"`
	- `Project`
	- `Settings`
	- `"HTTP Triggers"`
	- `Scenes`
	- `Assets`
	- `Log`
	- `DMX`

A torn-out panel comes back torn out at the same desktop position on the next launch, since ImGui keeps its viewport position in `imgui_main.ini`, and View > Reset Layout docks every panel again.

### Synthetic input (input)

Injected input is posted to the real event queue, so it travels the path a user's input does: the same window routing, the same ImGui capture arbitration (the Scene panel forwards input to the viewport while it is hovered or dragging), the same listener. A driven session is therefore evidence about the shipping input path rather than about a test-only shortcut. Every verb raises the target window first, since input only lands where the OS is delivering it.

Mouse position is warped rather than fabricated, which moves the real cursor. ImGui's backend re-reads the OS cursor every frame whenever the pointer is not over one of our windows, and would overwrite a fabricated position before the widget under it saw the click.

- `input move <windowIndex> <x> <y>` moves the cursor to a window client position
- `input click <windowIndex> <x> <y> [left|middle|right] [clickCount]` moves, then presses and releases. Pass `2` as the click count for a double click.
- `input press|release <windowIndex> <x> <y> [left|middle|right]` are the halves of a click, for drags and for widgets whose popup only survives while the button is held
- `input wheel <windowIndex> <x> <y> <scrollY> [scrollX]` scrolls in notches
- `input key <windowIndex> <keyName> [modifiers...]` presses and releases a key, and `input keydown` / `input keyup` are its halves, so a drive can hold a modifier across a mouse press, move, and release (`input keydown 1 ctrl ctrl`, then `input keyup 1 ctrl`; the modifier key names are `ctrl`, `shift`, `alt`). Names are `return`/`enter`, `tab`, `escape`, `backspace`, `delete`, `space`, the arrows, `home`, `end`, `pageup`, `pagedown`, `insert`, `f1` to `f12`, or a single printable character. Modifiers are `shift`, `ctrl`, `alt`, `gui`.
- `input text <windowIndex> <text...>` commits text the way typing does, taking the raw untokenized rest of the line
- `input <verb> viewport <viewportId> ...` is every verb above aimed at a torn-out panel's OS window, with `viewport <viewportId>` from `gui viewports` in place of the window index and positions in that window's client pixels. The event is stamped with that window's id, so it reaches the main window's listener through the same child-window claim a user's input in it takes.

Two things a warp cannot fake. A warped move often reports a zero relative delta, so anything driven by relative motion rather than by cursor position is unreliable under synthetic input: the viewport camera's right-drag rotate and pan usually see delta 0 and leave the camera where it was. A `input key` press and release land in the same frame, so held-key behavior such as the WASD fly never accumulates. Verify camera manipulation by hand, or seed the state and check that the editor applies it.

After a drive works in one OS window of the main window's GUI (the main window or a torn-out panel), a click into another that follows a single `input move` is lost. Move twice in the new window (`input move`, `sleep:0.5`, `input move` a pixel over, `sleep:0.5`) before the first click there.

One caveat worth knowing when a click seems to vanish: an ImGui window's capture flags are computed at `NewFrame` and so describe the previous frame's cursor position. A click injected in the same command that moved the cursor is judged against where the cursor used to be. Code that owns a non-ImGui region of a window should route the mouse by geometry rather than by asking ImGui, which is what `CEFBrowserEditorWindow` does for its page area.

### Lua scripting (script)

- `script list` replies `<scriptId> <path> <loaded|not_loaded> [trigger,trigger] [http=name,name] [params=name,name]` per project script, in pool order (`-` for a script with no path set): the trigger names, the HTTP trigger method names, and the parameter names of the loaded behavior
- `script eval <lua-code>` runs a statement in the project's script state and replies what it returns (the code is the raw untokenized rest of the line, so Lua quotes pass through verbatim): `script eval return SceneSystem:getSceneByName("MyScene").name`
- `script trigger <triggerName> [script=<scriptName>] [key=value ...]` invokes a script trigger, the same call the client API makes. Without `script=` every script component whose behavior has `Trigger_<triggerName>` fires; with it only the script component of that object name does, and an unknown name is an error. The other trailing tokens become the trigger's argument table, standing in for a route's query string, and a token with no `=` is an error. Quote a value holding spaces: `script trigger NewSub user=bob "message=thanks for the stream"`
- `script reload` rebuilds the project's script state, re-loading every script in pool order
- `script routes` replies `<route> <scriptId> <function> <resolved|unresolved>` per HTTP route in the project's route table

### Client sources (client)

Tracking has no namespace of its own. The generic commands read it:

- `property get VRObjectSystem -1 vr_device_path_list`: the devices the tracking runtime reports, by path
- `component list VRObjectSystem`, then `property get VRObjectSystem <id> relative_position` and `relative_rotation`: a device's live pose
- `property get TrackingMountObjectSystem <id> device_path` and `socket_name`: what a mount is bound to
- `property get VRTrackingVolumeSystem <id> vr_space_to_stage_space`: the volume's alignment

`component create VRTrackingVolumeSystem VRTrackingVolumeComponent` is what starts the runtime in a project with no volume, since the runtime starts with the first VR tracking volume.

`client stats` replies one line per connected client render target, `<clientId> camera=<id> publishes_per_sec=<rate> last_frame=<index> ring_misses=<count> publishes=<total> lag=<frames> lag_worst=<frames> needs_queue=<depth> queue=<depth>`. The rate is measured over the last completed one second window of frames landing in the client's texture ring, so it reads the rate a client actually delivers frames at rather than the rate the composite appears to run at. Ring misses count composites that found no texture for their frame index ([compositor.md](./compositor.md)). `lag` is how many video frames behind the newest queued one the client's last frame landed, `lag_worst` the worst of the last three to six seconds, and `needs_queue` the shortest `video_frame_queue_size` that covers it, beside the `queue` the camera's video source has. A client that runs free reads `lag=-1 lag_worst=-1 needs_queue=0`.

The client frame timing log records, on the editor's steady clock, how long a client takes to answer a frame event. It keeps its rows in memory and writes them only when stopped, so a frame does no file IO.

- `client timing start` begins a recording and drops the rows of any earlier one. It replies `0`.

- `client timing stop <path>` stops the recording and writes it as CSV to the path, resolved against the working directory. It replies the absolute path, then `rows=<count>`. It is an error when no recording was started or the file cannot be written. A recording stops on its own at two million rows and keeps them for this command. One still open when the editor shuts down is written to `ClientFrameTiming.csv` beside `MikanXR.log`.

- `client frame_events <clientId> <on|off>` sets whether the connected client with that id is sent frame events, and replies `<clientId> frame_events=<on|off>`. It is an error when no such client is connected. A remote client is sent none by default, so this is a measurement aid that sends one frame events for a timing run. Pairing a remote client's pictures with the frame they were rendered for is not built.

The CSV's header is `kind,connection,camera_id,index,time_us`, with `time_us` in microseconds. Each row is one of three kinds:

- `event`: the editor published a camera's frame event, once per event and not per client. The connection is empty and the index is the event's frame.

- `publish`: a `PublishCameraRenderTargetTextures` request arrived. The connection is the request's connection id and the index is its `frame_index`.

- `picture`: a remote client's decoded picture was taken from the plugin. The connection is the invitation id, the camera id is -1, and the index is the tap's own frame counter.

### Remote clients (remote)

`remote status` replies whether remote clients are available, the reason when they are not, the relay URL, and how many invitations are open. The `MikanRemoteClient` plugin loads the first time it is needed, so this is what reports a build without it or a plugin that failed to load ([remote-clients.md](./remote-clients.md)).

Invitations belong to Remote Shared and Remote Client texture sources, which the generic commands drive. A Remote Client source takes the same commands under `RemoteClientTextureSourceSystem` and `RemoteClientTextureSourceComponent`. Once its client is connected and has allocated a render target, `client stats` lists it under the client's own id, as it lists a local client.

- `component create RemoteSharedTextureSourceSystem RemoteSharedTextureSourceComponent` adds a source and replies its id
- `function invoke RemoteSharedTextureSourceSystem <id> open_invitation` opens its invitation, and `property get ... <id> lobby_code` reads the code a moment later
- `property get ... <id> invitation_state` replies `none`, `opening`, `waitingForClient`, `clientWaiting`, `connecting`, `connected` or `ended`
- `function invoke ... <id> accept_client` and `reject_client` answer the client that waits, and `close_invitation` ends the invitation and turns `keep_invitation_open` off
- `property set ... <id> max_bitrate_kbps <n>` and `force_relay true` apply to the next invitation the source opens
- `property set ... <id> keep_invitation_open true` has the source open its invitation on its own, at once and again after one ends, so a drive that wants a standing invitation sends no `open_invitation`
- `property get ... <id> held_lobby_code` reads the code the relay holds for the source, which is the code its next invitation has. It is read-only, and the source's secret is not readable at all

The other live values are read the same way: `is_code_held`, `client_name`, `end_reason`, `invitation_error`, `is_relayed`, `is_link_too_slow`, `round_trip_ms`, `target_bitrate_kbps`, `actual_bitrate_kbps`, `picture_width`, `picture_height`, `frames_received`, `frames_unshowable` and `frames_per_second`.

`function invoke ... <id> show_texture_source_settings` opens the stage that previews the source's picture, which the `TextureSourceSettings` stage commands above then drive.

### Pipeline status (pipeline)

The chain that feeds the outputs from the current scene, as the Pipeline panel shows it. `stages` and `status` gather a fresh snapshot from the object systems, so their replies do not depend on the panel being open. `select`, `selected`, and `tool` act on the panel and need the project stage. Every node has a stable untranslated id: a stage's own name, a sub-stage box under it (`camera.video`, `volume.origin`), and a kind box's members with the component id appended (`compositor.stencils.1042`).

- `pipeline stages` replies `scene <sceneId>`, or `scene none` with no current scene, then one line per node in snapshot order, `<id> <state> | <value> | <reason>`. The six stages come first, then each stage's boxes, each kind box ahead of its members. The state is the rolled-up one, where a degraded or missing child marks its parent:
	- `running`
	- `configured`
	- `degraded`
	- `not-configured`
	- `inactive`

- `pipeline status <id>` replies the one line for that node, and an unknown id is an error

- `pipeline select <id>|none` selects that box in the Pipeline panel as a click would, opening the rows that hold it and selecting its component in the outliner on the next frame, and `none` clears the selection. An id the current chain does not hold is an error

- `pipeline selected` replies the selected box's id, or `none`

- `pipeline tool <id>` selects that box and runs its tool as a double-click would, replying `invoked`. The tool runs on the next frame, so a window it opens shows in `window list` after that. An unknown id or a box with no tool is an error

The value and the reason are the panel's display text in the current language, and either is empty when the node has nothing to say.

### Audio devices (audio)

`audio devices input|loopback` lists the devices a take recorder's audio source can name, recording devices for `input` and output devices for `loopback`, one per line as `<default|-> <id> | <name>`. The id is what `audio_sources` stores in `device_id`.

### Log access (log)

`log tail <lineCount> [minLevel]` replies the most recent log lines at or above the level, oldest first, from an in-process ring of the last 2000 lines. Levels are the logger's names:

- trace
- debug
- info
- warning
- error
- fatal

### Transaction history (history)

The editor transaction system's automation face ([transactions.md](./transactions.md)). Every persistent edit records as an undoable transaction, and a JSONL session log persists beside the project for post-session diagnosis.

- `history list [n]` replies the last n transactions as `<seq> <applied|undone> <description>`
- `history info` replies depth, cursor, can_undo/can_redo, the open gesture, and the session log path
- `history undo [n]` / `history redo [n]` step the stack, replying the resulting cursor
- `history clear` drops the in-memory history (the log keeps its record)

A drive that mutates state can restore it exactly with `history undo` instead of hand-reverting property values, and a session that went wrong reads back from the log file even after a crash.

### Transform gizmo (gizmo)

The Scene panel's transform gizmo ([objects.md](./objects.md)). The verbs cover the state the toolbar and the T, R, and Y keys set, so a drive can put the gizmo in a known mode before injecting a handle drag and read the drag's effect back through `property get` on the target.

- `gizmo info` replies `mode <translate|rotate|scale>`, `space <world|local>`, `snap <on|off>`, `target <system> <componentId>` (the owning system's class name and the root component's id, as the property verbs address it) or `target none`, `hovered <true|false>`, and `dragging <true|false>`
- `gizmo mode <translate|rotate|scale>` selects the handles
- `gizmo space <world|local>` selects the axes the translate and rotate handles follow
- `gizmo snap <on|off>` sets the snap flag, which is the ruler's `snap_enabled` setting

A handle drag follows the cursor position, so it drives through `input press`, `input move`, and `input release` over the Scene panel. The gizmo takes the mouse only while a handle is under the cursor, which ImGui judges from the previous frame, so move onto the handle, wait a frame, then press.

### Editor camera (camera)

The Scene panel's editor camera ([objects.md](./objects.md)). The verbs set the projection and the view direction the combo and the view cube set, so a drive can put the camera in a known pose and read a cube click's effect back.

- `camera info` replies `projection <perspective|orthographic>`, `yaw` and `pitch` in degrees, `position`, `forward`, and the orthographic `target` and `extent`
- `camera projection <perspective|orthographic>` switches the projection and carries the view direction across, as the combo does
- `camera look <top|bottom|front|back|left|right>` turns to an axis view, and `camera look <yaw> <pitch>` to a direction in degrees, keeping the fly camera's position and the orthographic target

The view cube drives through the input verbs over the image's top right corner. A click on a face, edge, or corner interpolates over forty frames, so read `camera info` about a second after it. A cube drag orbits under synthetic input too, since ImGuizmo reads the cursor delta ImGui computes from successive positions rather than the OS relative motion the viewport's own right drag depends on.

### Node graph editing (nodegraph)

Drives the node editor window and its snapshot undo history ([transactions.md](./transactions.md)). One node editor window is targeted at a time; the commands answer an error when none is open.

- `nodegraph open [compositorComponentId]` opens the compositor graph editor window (without an id, the current scene's compositor)
- `nodegraph open material <graphPath>` opens the material graph editor window on a `.matgraph` file, reusing and raising the window when one is already open. A relative path resolves against the project (then the app resources) and otherwise against the working directory. The command answers an error when the file does not load or is not a material graph.
- `nodegraph open material new [compositor|shape]` opens the material editor with a fresh graph of that domain (default `compositor`)
- `nodegraph errors [compositorComponentId]` replies the compositor's last evaluation diagnostics, one `<error|warning> <nodeId> <pinId> <message>` line each, empty for a clean frame. Like `open` it needs no editor window, and it is the way to see why a layer draws nothing without opening one.
- `nodegraph close` asks the app to tear the window down at the end of the frame
- `nodegraph info` replies the graph class and path, node/pin/link/property counts, a `page` line with the current page id, a `pages` line with the page count (the implicit root is not counted), `can_undo`/`can_redo`, the history depth and cursor, the session log path ([transactions.md](./transactions.md)), for the compositor editor a `running` line, and for the material editor `domain`, `vertex_preset`, and `compile_errors` (the error count of the last compile) lines
- `nodegraph list nodes|pins|links|properties|pages` replies one object per line: nodes as `<id> <class> <editorTitle> <pageId>` (the title may hold spaces, so the page id is the last token), pins adding owner node id, direction, and name, links as `<id> <startPinId> <endPinId>`, pages as the root first (`0 root Main`) then `<id> <className> <name>` in id order
- `nodegraph page` replies the current page id. `nodegraph page <pageId>` switches the canvas to that page, replying the resulting page id, or an error when the page does not exist.
- `nodegraph createpage <pageClassName>` creates a page of one of the graph's page classes (the Pages panel's add buttons), replying the new page id, or an error naming an unknown class
- `nodegraph deletepage <pageId>` deletes a page with every node on it. The root page cannot be deleted, and a missing page answers an error.
- `nodegraph createnode <nodeClassName> [x y]` creates a node at the grid position on the current page, replying the new node id
- `nodegraph deletenode <nodeId>` deletes a node with its pins and links
- `nodegraph createlink <startPinId> <endPinId>` connects two compatible pins, replying the new link id
- `nodegraph deletelink <linkId>` deletes a link
- `nodegraph setconfig <nodeId> <key> <value>` sets one persisted config field of a node by key. The value is coerced to the type the key already holds: a bool takes `true`, `false`, `1`, or `0`, an int takes a whole integer, a float takes any number, and a string takes the token verbatim (quote it to keep spaces). The editor-owned keys `class_name`, `id`, `pins_in`, `pins_out`, `pos`, and `page` are refused, as are missing keys and container values. The graph is rebuilt from the edited snapshot, the same path undo takes, so the edit lands as one undo step and in the session log. The reply is empty on success.
- `nodegraph getconfig <nodeId> [key]` replies the key's value as text (bools as `true`/`false`), or without a key the node's whole config entry as one JSON line
- `nodegraph undo [n]` / `nodegraph redo [n]` step the window's snapshot history, replying the resulting cursor
- `nodegraph run on|off` pauses or resumes compositor evaluation of the editor graph (the Compositor menu's Run item), replying the resulting state
- `nodegraph compile` compiles the material editor's graph and writes its shaders and material file beside the graph file (the Material menu's Compile item), replying `compiled`, or one `error <nodeId> <message>` line per compile error. An unsaved graph has nowhere to write and answers an error. On any other editor window the command answers an error.
- `nodegraph renamevar <propertyId> <name...>` renames a graph variable (the name is the rest of the line, so spaces survive). A name another variable holds gets a numeric suffix, the same rule every rename surface applies
- `nodegraph reordervar <movedPropertyId> <targetPropertyId>` moves a variable to the target's slot in the list, the headless equivalent of dragging one variable row onto another

`nodegraph list properties` replies in variable-list order, so a reorder is observable there.

### Materials (material)

Loads and compiles material files headlessly, with no editor window involved, so a drive can check a material file or rebuild a graph's outputs without opening the editor. Paths resolve the way `nodegraph open material` resolves them.

- `material info <matPath>` loads a `.compmat` or `.shapemat` config and replies `name`, `domain`, `vertex_preset`, and `source_graph` lines (`none` where a hand-authored material leaves them unset), then one `uniform <name> <semantic>` line per uniform semantic map entry
- `material compile <graphPath>` loads the graph without an owner window, compiles it with the GLSL writer, and writes the `.vert`, `.frag`, and the domain's material file beside the graph file, replying those three paths. Compile errors reply as `error <nodeId> <message>` lines and write nothing.

### Project assets (assets)

Drives the `ProjectAssetCatalog` ([objects.md](./objects.md) covers the property database the component scan reads). All verbs run inline on the main thread, so no reply is deferred.

- `assets folders` replies one line per folder descriptor: `<id> project:<projectSubfolder or -> bundled:<bundledSubfolder or -> <readonly|writable>`
- `assets list [folderId]` replies one line per entry as `<folderId> <className> <storedPath>[ readonly]`, all folders when the id is omitted
- `assets refresh` rescans every folder from disk, replying `refreshed`
- `assets import <folderId> <sourcePath>` copies a file (or a material's folder) into the project and replies the stored path. The source path may contain spaces. Fails with the catalog's own error text, for example a read-only folder or an unsupported file type.
- `assets refs <storedPath>` replies one `<graph|material|component> <name> <detail>` line per referrer, empty when nothing references the path. The path may contain spaces.
- `assets delete <folderId> <storedPath>` deletes an asset after checking `findReferences` itself, replying `deleted`. A referenced asset is refused with `referenced by: <kind> <name>, ...` rather than deleting out from under a live reference.
- `assets select <folderId> <storedPath>` selects an entry in the project Assets panel through the stage's `select_asset` command, replying `selected`, or an error `asset not found`
- `assets open <folderId> <storedPath>` opens the entry in its editor, the same open a double click on it performs (a compositor or shape graph in that editor, bound to the component driving it when one does; a material's source graph in the material editor), replying `opened`, or an error when nothing opens that kind
- `assets selected` reads the panel's selection back through `selected_asset`, replying `<folderId> <storedPath>` or `none`
- `assets folder` replies the panel's current folder id through `current_asset_folder`

The `select`, `selected`, and `folder` verbs answer an error when the current app stage is not the project stage, since that is where the Assets panel lives.

A short drive that imports a texture, wires it into a DMX sequence's content path, and confirms the delete guard:

```
python tools/automate.py "assets import textures ./stripe.png" "assets list textures"
python tools/automate.py "property set DMXSequenceSystem 1 content_path textures/stripe.png"
python tools/automate.py "assets refs textures/stripe.png"
python tools/automate.py "assets delete textures textures/stripe.png"
python tools/automate.py "property set DMXSequenceSystem 1 content_path \"\"" "assets delete textures textures/stripe.png"
```

The first delete answers `referenced by: component <sequenceName>` since the sequence still names the file. Clearing `content_path` first lets the second delete succeed with `deleted`.

### ARKit debug channel (arkit)

Relays debug traffic to and from the MikanARStreamer iPhone app ([videosources.md](./videosources.md)). The phone pushes diagnostics, which are re-emitted through the editor's own logger and so read back through `log tail` interleaved with editor lines on one timeline. Commands travel the other way.

- `arkit status` replies whether the listener is enabled, its port, whether a phone is connected, and that phone's address, device name, and protocol version
- `arkit send <text...>` sends one command line to the phone and replies with the phone's own reply

The channel is off by default, like this server. It binds every interface rather than loopback only, because its peer is a phone on the LAN: `arkitDebugChannelEnabled` in `AppSettingsConfig` (port `arkitDebugChannelPort`, default 21121), or `-arkitDebugChannel` on the command line with `-arkitDebugPort=<n>` to override the port. The `arkit` namespace registers either way, so `arkit status` still answers when the listener is off.

`arkit send` takes the raw rest of the line, so quoting reaches the phone verbatim. Its reply is parked until the phone answers rather than being answered immediately, and a phone that goes quiet fails the command after five seconds instead of leaving the client waiting. Only one command is in flight at a time. The command text is opaque to the editor: the phone owns its own vocabulary, so it can grow without an editor rebuild.

Only one peer is accepted at a time, so a peer that connects and then never sends its hello is dropped after ten seconds rather than holding the slot. Without that, one wedged client locks the channel until the editor restarts.

The commands the MikanARStreamer app answers today:

- `ping` replies `pong`
- `stats` replies the capture, encode, drop, and send counters as `name value` lines
- `verbose on|off` gates the per-frame encode-latency relay, which is off by default because one line per frame fills the 2000-line log ring in about a minute and evicts the editor's own diagnostics
- `screenshot [name]` captures the app's own UI to a PNG in its container and replies with the path, pixel size, and byte count
- `mode [stillphoto|stillcamera|trackcamera|stream]` reads or sets the capture mode the phone's screen is in
- `flow state`, or `flow` alone, reports the guided capture in progress as `kind`, `step`, `busy`, `interrupted`, `depth on|off`, and `lastCapture` lines, plus a `notice` line when the flow restarted or stopped early
- `flow start <stillphoto|stillcamera|trackcamera>` begins a guided capture and replies with its state
- `flow advance` performs the current step's primary action (take the marker image, take the plate, record, stop) and replies once the shot is on disk, or once the archive is when the step was the last, so a script chains the steps without polling
- `flow cancel` drops the capture and its working directory
- `captures list` replies one line per capture archive as `<name> <kind> <bytes> <depth|-> <interrupted|->`, `captures upload <name>` queues one for upload to the project's `captures` folder, and `captures delete <name>` removes it

A capture pulled off the phone drops straight into a project's `captures` folder for a file video source to play ([videosources.md](./videosources.md)), or the phone uploads it itself:

```
python tools/automate.py "arkit send flow start trackcamera" "arkit send flow advance" "arkit send flow advance" "sleep:5" "arkit send flow advance"
python tools/automate.py "arkit send captures upload take_20260915_120000.trackcamera"
xcrun devicectl device copy from --device <deviceId> \
  --domain-type appDataContainer --domain-identifier com.mikanxr.mikanarstreamer \
  --source Documents/take_20260915_120000.trackcamera --destination ./captures/take_20260915_120000.trackcamera
```

The screenshot command exists because nothing else can see that screen. `devicectl` can copy files off a device but cannot capture one, and `simctl io screenshot` is simulator only, so the app takes the picture itself and leaves it where a copy can reach:

```
python tools/automate.py "arkit send screenshot land"
xcrun devicectl device copy from --device <deviceId> \
  --domain-type appDataContainer --domain-identifier com.mikanxr.mikanarstreamer \
  --source Documents/land.png --destination ./land.png
```

The image travels as a file rather than as base64 through the channel, which keeps a line-oriented text protocol from carrying megabytes. Note that `devicectl device orientation set` is not available on every device (an iPhone 12 Pro reports the capability as unsupported), so a layout has to be checked in whichever orientation the phone is physically in.

A real phone session can be driven without touching the device. The app's settings live in `UserDefaults`, so launch arguments override them for that launch only, and `-autostart 1` starts streaming without a tap:

```
xcrun devicectl device process launch --device <deviceId> com.mikanxr.mikanarstreamer \
  -- -settings.host <editorHost> -settings.basePort 27015 -autostart 1
```

The phone must be unlocked for install, and ARKit still needs textured surroundings for the pose to mean anything.

`tools/arkit_debug_stub.py` stands in for the phone, which is how the channel is tested without a device on the bench. It answers `ping`, `stats`, and `empty`, and deliberately ignores `silent` so the timeout path can be exercised.

```
build/src/Editor/Release/Mikan.exe -automationServer -arkitDebugChannel
python tools/arkit_debug_stub.py
python tools/automate.py "arkit status" "arkit send ping" "log tail 20 info"
```

`tools/arkit_rtp_test_sender.py` stands in for the phone's video stream in the same way: H.264 over RTP to an ARKit video source's base port, with a moving pose, intrinsics, and a frame sequence in the header extension. A camera on that source then reports `pose_driven_per_frame` as `true`, and its `relative_position` follows the sender's sideways sweep. It runs on the system Python with the GStreamer bindings, not the repo's `.venv`.

```
python3 tools/arkit_rtp_test_sender.py --port <base_port>
```

Mutations and undo/redo run inside the node editor window's next update (its GL and gui contexts are only current there), so those replies land a frame late, and a mutation's undo snapshot commits on the window's next quiescent frame. A drive polls `nodegraph info` (or rides automate.py's inter-command delay) before asserting `can_undo`.

## Client helper

`tools/automate.py` is the checked-in client: it connects (retrying a refused port until `--wait` seconds, default 20), sends each argument as one command, prints each framed reply, and exits nonzero on a connection failure or timeout. `--port` overrides the default 21120, `--delay` sets the pause between commands (default 0.1 s, enough for a stage transition to land), and `--timeout` bounds each reply and `until` poll (default 60 s).

```
python tools/automate.py "app info"
python tools/automate.py "app resume" sleep:1 "screenshot compositor"
python tools/automate.py "property get SpoutOutputSystem 2230 spout_output_name"
```

Three arguments run client-side instead of being sent:

- `ready` waits until the server answers `app info` (the connect retry already covers a fresh launch)
- `sleep:<seconds>` pauses that long instead of the default delay
- `until:<command>:<expected>` polls the command until a reply line starts with the expected text, so a drive waits for a state edge instead of sleeping out a worst-case budget

## The drive and verify loop

The standard way to verify an editor feature objectively: launch `Mikan.exe` with the channel on, drive it with commands, then read state back rather than assuming behavior.

```
./build/src/Editor/Release/Mikan.exe -automationServer &
python tools/automate.py "app resume" "until:app info:stage Compositor" "screenshot compositor"
python tools/automate.py "property get <system> <id> <name>" "log tail 20 error" "app quit"
```

`app push <stageName>` enters a stage but gives it no target, so a stage that normally acts on a selected object comes up empty. Reach those through the owning component instead: `function invoke ARKitVideoObjectSystem <componentId> show_video_source_settings` is what the editor's own button calls, and it both enters `VideoSourceSettings` and binds the source to it. A bare `app push VideoSourceSettings` reports the expected stage from `app info` while showing no video at all, which reads like a broken device rather than a missing selection. Video sources open on demand from that path too, so nothing binds the receive socket until it runs.

A handler that cannot answer straight away (the ARKit channel's `arkit send` is the one case today) calls `AutomationServer::deferReply`, then answers later through `sendDeferredReply`. Nothing bounds that wait to the current frame, so a handler that defers owns arming its own timeout.

Growth convention: when a feature adds automation commands, register the namespace in `AutomationServer::registerCoreNamespaces` (or from the owning subsystem) and add its section here.
