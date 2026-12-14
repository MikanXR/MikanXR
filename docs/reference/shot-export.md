# Recordings and their shots

How a take leaves the editor for an offline renderer: a take recorder output writes each recording as a folder that holds one shot folder per scene it passed through, and each shot folder holds the plate, its camera track in world space, the scene's model stencil meshes, the scene's lighting, the avatars clients recorded in the shot, and the shot's audio stems. The MikanXR_Blender add-on (its own repo) builds a Cycles scene from a shot folder, and Blender renders and composites. The recorder itself is in [compositor.md](./compositor.md), the client side of avatar recording in [wire-protocol.md](./wire-protocol.md#avatar-recording), the mesh in [occlusion-mesh.md](./occlusion-mesh.md), and the lighting in [scene-lighting.md](./scene-lighting.md).

---

## Why a folder and not a client

A renderer that takes seconds or minutes a frame cannot be a compositor client: the compositor composites each frame a fixed queue depth after announcing it ([compositor.md](./compositor.md)). Everything such a renderer needs from the editor is known before the first frame renders, so it is written out once. What the editor contributes is the solve: the camera's stage-space pose for each frame, the stage's place in the world, the mesh, and the lighting estimate.

---

## The recording folder (`mikan-recording`, version 1)

A recording lands in `<output folder>/take_YYYYMMDD_HHMMSS/`, in local time, with `_2`, `_3` appended when the name is taken. The output folder is the take recorder's `output_folder`, and `<project>/recordings` when it is empty.

```
take_20261213_143334/
  recording.json
  shared/
    meshes/<sha256>.glb
    avatars/<sha256>.vrm
  shot_01_Living_Room/
    shot.json
    plate.mp4
    camera.json
    frames.json
    lighting.json
    environment.hdr
    avatars.json
    avatars.bin
    avatars/<client>_<recording id>_<shot index>.mkavtrk
    audio/<label>.wav
  shot_02_Garden/
    ...
```

```
{
  "format": "mikan-recording", "version": 1,
  "producer": "MikanXR <version>",
  "created_utc": "2026-12-13T14:33:34Z",
  "recording_id": "<the recording id clients heard>",
  "shots": [
    {"folder": "shot_01_Living_Room", "shot_index": 0,
     "scene": {"name": "Living Room", "id": 3},
     "frame_count": 900, "frame_rate": 29.97, "duration_us": 29996663}
  ]
}
```

- **A shot is one compositor's run of frames.** The recording begins its first shot on the first frame it records, and a frame composited by another compositor than the shot's ends it and begins the next. A shot folder is `shot_<NN>_<scene>`: the shot number counting from 1, two digits at least, and the scene's name with every character outside `[A-Za-z0-9_-]` replaced by `_`, or `scene` when the name is empty.

- **`recording.json` lists only finished shots**, in shot order, and is rewritten as each one finishes. A shot that took no frame leaves no folder and no entry, and a recording of only such shots leaves no recording folder.

- **`shot.json` is written last.** A shot folder exists from the moment its shot begins, so that avatar uploads have somewhere to land, but its other members are written into a hidden `.working/` subfolder while the shot records and moved into place once the shot ends. A shot folder with `shot.json` is complete. One without it is still being written, or failed, and the log names the member that failed.

- **The shared folder holds what shots share by content.** A mesh is written once per distinct set of bytes, under the lowercase hex SHA-256 of those bytes, so two shots of one scene name the same file. An avatar model lands there by the hash its registration carries ([videosources.md](./videosources.md#avatar-tracks)). A shot names either as `../shared/...`, relative to its own folder.

---

## The shot folder (`mikan-shot`, version 2)

| member | what it holds |
|---|---|
| `shot.json` | the manifest, written last |
| `plate.<ext>` | the movie the encoder wrote, at the shot's stamped rate |
| `camera.json` | a `mikan-pose-track` whose transforms are world space |
| `frames.json` | the frame map, the compositor frame index of each camera record and the client frame it took from each client |
| `lighting.json` | the spherical harmonic coefficients and the key light |
| `environment.hdr` | the lighting as a lat-long image |
| `avatars.json` | the avatar table |
| `avatars.bin` | every avatar's pose records |
| `avatars/*.mkavtrk` | the avatar tracks clients uploaded for this shot |
| `audio/<label>.wav` | one per audio stem the recording held |

`lighting.json` and `environment.hdr` are written only when the scene has a captured light probe, and the manifest then names them. The avatar members are written only when at least one avatar has a record on a frame the shot holds, and the manifest then names `avatars.json` as `avatars`. The audio members are written only when at least one stem finished whole, and the manifest then carries the `audio` block.

```
{
  "format": "mikan-shot", "version": 2,
  "producer": "MikanXR <version>",
  "created_utc": "2026-12-13T14:33:34Z",
  "recording": "<the recording id>",
  "shot_index": 0,
  "scene": {"name": "Living Room", "id": 3},
  "source": {"session_id": "<the recording id>"},
  "space": {"up": "+Y", "forward": "-Z", "handedness": "right", "units": "meters"},
  "image_width": 1920, "image_height": 1080,
  "frame_count": 900, "frame_rate": 29.97, "duration_us": 29996663,
  "plate": "plate.mp4",
  "camera": "camera.json",
  "meshes": [
    {"name": "OcclusionMesh", "file": "../shared/meshes/<sha256>.glb",
     "transform": [16 floats, row-major, mesh local to world], "client_holdout": true}
  ],
  "lighting": "lighting.json",
  "environment": {"file": "environment.hdr", "projection": "equirectangular",
                  "width": 128, "height": 64, "center": "-Z", "right": "+X", "top": "+Y"},
  "avatars": "avatars.json",
  "audio": {"stems": [
    {"label": "mic", "kind": "input", "file": "audio/mic.wav",
     "sample_rate": 96000, "channel_count": 2, "sample_format": "f32",
     "frame_count": 2879680, "anchors": [[0, 0], [96000, 1000021], ...]}
  ]}
}
```

Version 2 differs from version 1 in four places:

- `recording`, `shot_index` and `scene` are new
- `source.capture` is gone, since a shot is not packed into a capture, and `source.session_id` is the recording id
- a mesh `file` and an avatar `model` name the recording's shared folder, `../shared/meshes/<sha256>.glb` and `../shared/avatars/<sha256>.vrm`, where version 1 named `meshes/<name>.glb` and `avatars/<sha256>.vrm` in the shot folder
- the plate is the encoder's own movie, not a capture member

The members read as follows:

- **The camera track is a pose track.** `PoseTrackWriter` writes it with the keys the phone writes, one record per movie frame in time order, with `time_us` the presentation time at the stamped rate, `capture_timestamp_us` the steady clock time the compositor queued the frame at, and the undistorted pinhole values scaled to the frame size. `frame_rate` is the track's rate over its whole span, the periods the span holds counted by the median period (`PoseTrack::getFrameRate`), and 0 when the track is too short to have one. `duration_us` is the last record's `time_us`.

- **A record belongs to the plate frame its `time_us` names, not to the frame at its own index.** The encoder drops a frame its queue cannot take together with its pose, so the editor's own tracks have no gaps, but a consumer that also reads phone takes rounds `time_us * frame_rate` to a frame, as the editor's own playback matches a decoded frame to its pose by time ([videosources.md](./videosources.md)). A phone take can write a movie frame without a pose record, which leaves a gap in the track.

- **Every matrix on disk is row-major**, as the pose track's is.

- **A mesh is the bytes the geometry route serves** ([wire-protocol.md](./wire-protocol.md)): positions in the model's own space with no axis conversion, textures embedded. Its `transform` is the stencil's world transform when the shot began.

- **`lighting.json`** carries the 27 coefficients (coefficient times 3 plus channel) with the probe's exposure scale applied, the directionality, and the key light direction, all in stage space as the probe stores them, plus `stage_to_world` and the key light direction rotated into world as `key_light_direction_world`.

- **`environment.hdr`** is 128 by 64, linear float RGB, Radiance encoded. The centre of the image looks along world -Z, right of centre is +X, and the top row is +Y: a pixel centre `(u, v)` in [0,1) looks along `(sin(theta) sin(phi), cos(theta), -sin(theta) cos(phi))` with `phi = (u - 0.5) 2 pi` and `theta = v pi`. Each pixel is `SHLightingEnvironment::evalRadianceClamped` of that direction rotated into stage space. The coefficients are never rotated: spherical harmonics do not transform like vectors ([conventions.md](./conventions.md)), so the image is evaluated in the space the probe lives in. The clamp is why the image exists beside the coefficients, since a consumer that evaluated them unclamped would emit negative light.

---

## The audio stems

A take recorder with audio sources ([compositor.md](./compositor.md)) records one stem per source per shot. A stem is a WAV file at the device's rate, channel count and sample format, whose frame 0 is the sample at the shot's plate zero, the arrival time of the shot's first frame. Its header is `WAVE_FORMAT_EXTENSIBLE` when the device names a speaker layout or has more than two channels, and RF64 once the file outgrows a RIFF size.

- **A shot change loses no frame.** The frame that ends a shot is the first frame of the next: the shot ends on the old compositor's last frame and the next begins with the new compositor's first, so every frame recorded belongs to a shot. A shot's stem runs to one period past its last frame on the shot's fitted arrival line, and the next shot's stem starts at its own first frame's arrival, both cut from the one device stream. What lies between is only the real time during which the new scene's compositor had not composited a frame yet, which has no picture and no sound in either shot.

- **An audio stem is placed by its anchors.** Each anchor is `[stem frame index, plate time_us]`, both strictly increasing, and the first is `[0, 0]`. Between anchors and past the last, a consumer interpolates, since the device clock drifts against the movie's constant rate by a few parts per thousand. The anchors are taken against the steady clock and carried to plate time through the shot's fitted frame arrivals (`convertAnchorsToPlateTime`), and any anchor that does not move both forward is dropped.

- `kind` is `input` (a recording device) or `loopback` (what an output device played), and `sample_format` is `s16`, `s24`, `s32` or `f32`. A stem whose source failed or lost its device is still written, padded with silence to its end, and the log says so. A source that failed to open at arming records no stem in any shot.

---

## The avatars

A client that records avatars during a recording uploads one avatar track per client per shot into the shot folder's `avatars/`, and each avatar's model into the shared folder's `avatars/` ([videosources.md](./videosources.md#avatar-tracks) holds the file layout). A record names the client frame index of the picture it goes with, and the shot's `frames.json` names, for each camera record, the client frame its composite took from each client. The shot writer joins the two:

- Each camera record takes the pose of the client frame the frame map names for it under the track's `client_id`, and that record's `time_us` is the avatar record's time. A client frame that served two camera records, as a client slower than the plate gives, joins both. A client frame no composite took, as a client faster than the plate gives, is dropped, and so is a camera record whose entry is -1.

- A frame map with no array for the track's client, a version 1 map among them, joins by `frame_indices` instead: a record's index goes to the camera record holding that frame index. That is the join for a track recorded before clients sent their own frame index, whose records carry the editor's frame index.

- When two records of one avatar name the same client frame, the later one in the track file wins.

- A frame map whose record count differs from the camera track's joins no avatars, and the log carries a warning. So does a track that does not load, which leaves out that track alone.

The uploads arrive after the recording stops, so usually after the shot is written. Each upload fires `OnAvatarTrackUploaded` or `OnAvatarModelUploaded` on `TakeRecorderOutputSystem`, and the recorder asks every shot of the recording that the upload concerns to join its avatars again: a track upload names its shot, and a model upload concerns every shot. The shot writer rewrites `avatars.bin`, `avatars.json` and `shot.json` on its worker, each through a hidden temporary file and a rename. `avatars.bin` and `avatars.json` are replaced one after the other, not together, so a reader that sees `shot.json` change re-reads both. An upload that arrives while the shot is still being written is joined by the write in progress when its file is already in place, and by one more pass once the write finishes otherwise.

There is one shot avatar per avatar table entry of each track that has at least one joined record, in the order of the track files by name and then of each track's table. Its `name` is the entry's name, made unique across the shot with `_2`, `_3` appended.

```
{
  "format": "mikan-shot-avatars", "version": 1,
  "avatars": [
    {"name": "Alice", "client_id": "<the recording client's name>",
     "model_sha256": "<64 lowercase hex>", "model": "../shared/avatars/<sha256>.vrm",
     "joint_names": ["hips", "spine"], "joint_parents": [-1, 0],
     "rest_pose": [7 floats per joint], "morph_target_names": ["blink"],
     "record_count": 3, "record_offset": 0}
  ]
}
```

- **`model` is absent while the shared folder has no model file** for the hash. A restricted avatar's model is never uploaded, and a model uploaded later adds it.

- **`rest_pose` and each record's joint poses are 7 floats per joint in model space**: the rotation quaternion (x, y, z, w), then the translation (x, y, z). `joint_parents` holds each joint's parent index, -1 for a root.

- **`avatars.bin` is little endian with no header.** Each avatar's records sit in one contiguous block at its `record_offset`, in time order, and each record is laid out as below, so a record of an avatar with J joints and M morph targets is `8 + 4 (16 + 7 J + M)` bytes.
	- `int64` `time_us`, the camera record's time
	- `float[16]` the root transform, row-major, model space to editor world
	- `float[7 J]` the joint poses
	- `float[M]` the morph weights, in the order of `morph_target_names`

---

## Spaces

Everything in a shot folder is in the editor's world space: right handed, +Y up, -Z forward, meters ([conventions.md](./conventions.md)). The shot writer is the single place a recording's stage-space poses become world space for a consumer outside the editor.

| member | as recorded | in the folder | where |
|---|---|---|---|
| camera | camera-to-stage, camera axes +Y up, -Z forward | camera-to-world, same camera axes | `stageToWorld * cameraToStage`, with the camera's stage-to-world transform when the shot began |
| avatar root | model space to stage, as the camera's | model space to editor world | `stageToWorld * rootTransform` |
| avatar joints | model space | model space, untouched | none |
| mesh | the model's own space | the model's own space, with its world transform in the manifest | `ModelStencilComponent`'s world transform |
| lighting | stage space | stage space in `lighting.json`, world in `environment.hdr` | the rotation of the probe's stage |

A consumer applies one axis conversion of its own. Blender's is in the add-on's `convert.py`, and it needs none for the camera's own axes, since a Blender camera also looks down -Z with +Y up.

---

## The code

- `TakeRecorderOutputComponent` (`src/Editor/ECS/Output`) owns a recording: the recording folder, the shot sequencing on a change of compositor, the audio segments, `recording.json`, and the upload refreshes. Its default `resolveShotSetup` gathers a shot's setup on the main thread when the shot begins: the camera and its undistorted intrinsics, its stage-to-world transform, the scene's name and id, the enabled model stencils of the scene with a loaded model and the GLB bytes of each, and the scene's light probe. Tests replace it and the pixel reader through `setShotSetupResolver` and `setFramePixelReader`.

- `TakeShotWriter` (`src/Editor/ECS/Output/TakeShotWriter.h`) is one shot: it creates the shot folder, runs a `TakeEncoder` into `.working/`, and once the encoder and the shot's audio segment are done writes every member on a worker thread of its own, in the order plate, camera, frame map, meshes, lighting, audio, avatars, `shot.json`. Its states run recording, encoding, writing, then finished, empty (no frame, folder removed) or failed. `requestAvatarRefresh` runs the avatar join and `shot.json` again on the worker, from the camera track and frame map it keeps in memory.

- `TakeAudioStems` (`src/Editor/ECS/Output/TakeAudioStems.h`) opens one `AudioStemRecorder` per source at arming, and per shot begins a segment at the shot's plate zero into `.working/audio/` and ends it at the shot's audio end on a thread of its own. `placeInShot` moves a finished segment's stems to `audio/` and carries their anchors to plate time.

- `ShotExport` (`src/Editor/Export/ShotExport.h`) holds the member writers, which name no ECS, GL, or window type: `writeCameraTrack`, `writeSharedMesh`, `writeLighting`, `writeEnvironmentMap`, `makeShotConfig`, `makeRecordingConfig`, `makeShotFolderName`, and the atomic file writes every member goes through.

- `ShotAvatarExport` (`src/Editor/Export/ShotAvatarExport.h`) finds a shot's avatar tracks, joins their records through the frame map, and writes the avatar members. It reads the track bytes itself rather than through `AvatarTrack::loadFromFile`, which resolves the path through the project.

- The shot writers run off the main thread, so they log through the `MIKAN_MT_LOG_*` macros and write `camera.json` from `PoseTrackWriter::toConfig` themselves. The environment map is encoded in memory and written as bytes, since `cv::imwrite` takes a narrow path.

---

## Driving it

```
python tools/automate.py "component create TakeRecorderOutputSystem TakeRecorderOutputComponent"
python tools/automate.py "function invoke TakeRecorderOutputSystem <id> start_recording" sleep:10 "function invoke TakeRecorderOutputSystem <id> stop_recording" "until:property get TakeRecorderOutputSystem <id> take_recorder_status:idle" "property get TakeRecorderOutputSystem <id> last_recording_path"
```

`last_recording_path` names the recording folder, project relative when it is under the project. Switching the current scene while recording begins a second shot.

---

## Tests

The `shot_export` module of `MikanCmd -runTests` (`src/Editor/Export/Test/ShotExportTests.cpp`) checks the member writers: the camera track against the stage-to-world transform, the manifest's version 2 keys and `recording.json`, a shared mesh written once for two shots, the environment's orientation, the audio block and its anchors, and the shot folder names. Its avatar cases write an avatar track through the client SDK's C API and check the table, the shared model present and absent, the record times from the camera track, the roots carried into the world, the dropped and the duplicate records, the join by client frame for a client free running at twice the plate rate, one slower than the plate, and client frames never composited, the fallback on `frame_indices` for a version 1 map and for a map with no array for the client, that a mismatched frame map joins no avatars, and that a `TakeShotWriter` rewrites `shot.json` when a track and then a model arrive after the shot is written.

The `take_recorder` module drives a recorder through scripted frames of two compositors and a scripted audio stream, and checks the two shot folders, their entries in `recording.json`, the recording events in order, the per-shot stems split at the second shot's plate zero with no gap, and that a shot with no frame leaves nothing.

The add-on's own checks import a folder into headless Blender and compare each mesh vertex's projection through Blender's camera against the pinhole projection from `camera.json`.

---

## Known limits

- A recording is not replayed in the editor: a shot folder is not a capture, and no file video source opens one.
- Quad and box stencils are not written.
- The occlusion matte is not built for a recording, so a consumer gets the mesh's silhouettes uncorrected ([occlusion-matte.md](./occlusion-matte.md)).
- The meshes, lighting and stage-to-world transform are taken when the shot begins, so an edit during the shot is not in it.
- The lighting is order-2 spherical harmonics, which lights a matte surface and gives a glossy one nothing to reflect.
- The composited output is not recorded.
- An upload for a recording whose output has since been deleted lands in the shot folder but is not joined into `shot.json`, since the output's shot writers went with it.
