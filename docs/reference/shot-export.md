# Shot export

How a take leaves the editor for an offline renderer: the scene function Export Shot for Blender writes a folder holding the take's movie, its camera track in world space, the scene's model stencil meshes, and the scene's lighting. The MikanXR_Blender add-on (its own repo) builds a Cycles scene from the folder, and Blender renders and composites. The editor's compositor, its frame loop, and the wire protocol take no part. The take format is in [videosources.md](./videosources.md), the mesh in [occlusion-mesh.md](./occlusion-mesh.md), and the lighting in [scene-lighting.md](./scene-lighting.md).

---

## Why a folder and not a client

A renderer that takes seconds or minutes a frame cannot be a compositor client: the compositor composites each frame a fixed queue depth after announcing it ([compositor.md](./compositor.md)). Everything such a renderer needs from the editor is known before the first frame renders, so it is written out once. What the editor contributes is the solve: the alignment of the take to the stage, the mesh, and the lighting estimate.

---

## The folder (`mikan-shot`, version 1)

An export lands in `<project>/exports/<capture stem>_<YYYYMMDD_HHMMSS>/`, in local time, with `_2`, `_3` appended when the name is taken. `exports` is not an asset folder. The exporter writes into a hidden working directory `exports/.export_<name>/` and renames it into place when every member is written, so a visible folder is a complete export. A cancelled or failed export removes the working directory.

| member | what it holds |
|---|---|
| `shot.json` | the manifest, written last |
| `plate.<ext>` | the capture's `movie` member, copied byte for byte |
| `camera.json` | a `mikan-pose-track` whose transforms are world space |
| `meshes/<name>.glb` | one per model stencil |
| `lighting.json` | the spherical harmonic coefficients and the key light |
| `environment.hdr` | the lighting as a lat-long image |

`lighting.json` and `environment.hdr` are written only when the scene has a captured light probe, and the manifest then names them.

```
{
  "format": "mikan-shot", "version": 1,
  "producer": "MikanXR <version>",
  "created_utc": "2026-12-12T12:00:00Z",
  "source": {"capture": "take_20261029_143651.trackcamera", "session_id": "<the capture's>"},
  "space": {"up": "+Y", "forward": "-Z", "handedness": "right", "units": "meters"},
  "image_width": 1920, "image_height": 1440,
  "frame_count": 900, "frame_rate": 30.0, "duration_us": 29966667,
  "plate": "plate.mp4",
  "camera": "camera.json",
  "meshes": [
    {"name": "OcclusionMesh", "file": "meshes/OcclusionMesh.glb",
     "transform": [16 floats, row-major, mesh local to world], "client_holdout": true}
  ],
  "lighting": "lighting.json",
  "environment": {"file": "environment.hdr", "projection": "equirectangular",
                  "width": 128, "height": 64, "center": "-Z", "right": "+X", "top": "+Y"}
}
```

- **The plate is never decoded.** A capture's movie is a pinhole image already, from the phone and from the editor's recorder alike, so the member's bytes are the plate.

- **The camera track is a pose track.** `PoseTrackWriter` writes it with the keys the phone writes, one record per record of the capture's movie track in time order, with `time_us` and the pinhole values passed through. `frame_rate` is the track's median frame period, and 0 when the track is too short to have one.

- **A record belongs to the plate frame its `time_us` names, not to the frame at its own index.** The phone can write a movie frame without a pose record, which leaves a gap in the track, and every record after the gap sits one frame later than its index says. A consumer rounds `time_us * frame_rate` to a frame, as the editor's own playback matches a decoded frame to its pose by time ([videosources.md](./videosources.md)). One measured take has 865 movie frames and 864 records, the gap falling after the first.

- **Every matrix on disk is row-major**, as the pose track's is.

- **A mesh is the bytes the geometry route serves** ([wire-protocol.md](./wire-protocol.md)): positions in the model's own space with no axis conversion, textures embedded. Its `transform` is the stencil's world transform.

- **`lighting.json`** carries the 27 coefficients (coefficient times 3 plus channel) with the probe's exposure scale applied, the directionality, and the key light direction, all in stage space as the probe stores them, plus `stage_to_world` and the key light direction rotated into world as `key_light_direction_world`.

- **`environment.hdr`** is 128 by 64, linear float RGB, Radiance encoded. The centre of the image looks along world -Z, right of centre is +X, and the top row is +Y: a pixel centre `(u, v)` in [0,1) looks along `(sin(theta) sin(phi), cos(theta), -sin(theta) cos(phi))` with `phi = (u - 0.5) 2 pi` and `theta = v pi`. Each pixel is `SHLightingEnvironment::evalRadianceClamped` of that direction rotated into stage space. The coefficients are never rotated: spherical harmonics do not transform like vectors ([conventions.md](./conventions.md)), so the image is evaluated in the space the probe lives in. The clamp is why the image exists beside the coefficients, since a consumer that evaluated them unclamped would emit negative light.

---

## Spaces

Everything in the folder is in the editor's world space: right handed, +Y up, -Z forward, meters ([conventions.md](./conventions.md)). The exporter is the single place a take's poses become world space for a consumer outside the editor.

| member | in the capture or project | in the folder | where |
|---|---|---|---|
| camera | camera-to-world in the take's own world (ARKit world, or stage for an editor recording), camera axes +Y up, -Z forward | camera-to-world in editor world, same camera axes | `takeToWorld * cameraToWorld`, with `FileVideoSourceSystem::computeTakeToWorldTransform` |
| mesh | the model's own space | the model's own space, with its world transform in the manifest | `ModelStencilComponent`'s world transform |
| lighting | stage space | stage space in `lighting.json`, world in `environment.hdr` | the rotation of the probe's stage |

A consumer applies one axis conversion of its own. Blender's is in the add-on's `convert.py`, and it needs none for the camera's own axes, since a Blender camera also looks down -Z with +Y up.

---

## The code (`src/Editor/Export`)

- `ShotExportRequest` is everything an export writes, gathered up front: the capture path, the take-to-world transform, each mesh's bytes and transform, the lighting, and the output folder. It names no ECS, GL, or window type.

- `ShotExporter` writes the folder from a request on a worker thread, with progress, cancel, and a plain-text error. It opens the capture itself and refuses anything but a `trackcamera` with a movie and a movie track.

- `gatherShotExportRequest` fills a request from a `SceneComponent` on the main thread. The scene supplies the camera, the camera its file video source, the scene its model stencils and its light probe. It refuses, with a message, when:
	- no project is loaded
	- the scene has no camera
	- the camera's source is not a file source playing a `trackcamera` capture
	- the take is unaligned (an `arkit_world` capture with no pose offset for its session)
	- the take's alignment is still settling (`isAlignmentSettling`)
	- the camera has no stage

- `SceneComponent::k_exportBlenderShotFunctionId` (`export_blender_shot`) is the function, with the Lua binding `exportBlenderShot`. It gathers, shows a refusal in a message box, and otherwise opens `ModalDialog_ShotExport` (`src/Editor/AppStages/ModalShotExport`), which owns the exporter, shows its progress with Cancel, and ends on the output folder or the error.

- The exporter runs off the main thread, so it logs through the `MIKAN_MT_LOG_*` macros and writes `camera.json` from `PoseTrackWriter::toConfig` itself, since `PoseTrackWriter::writeToFile` logs with the main-thread ones. The environment map is encoded in memory and written as bytes, since `cv::imwrite` takes a narrow path.

Only enabled model stencils of the scene with a loaded model are exported. A scene with none still exports, and the consumer then has nothing to catch shadows or hide the character. The camera track is always the capture's own movie track, so a pose track override set on the source is not what gets exported.

`MikanCmd` loads no project, and the transform, the stencils, and the probe are project state, so there is no headless export.

---

## Driving it

```
python tools/automate.py "function invoke SceneObjectSystem <sceneId> export_blender_shot"
```

The command returns as the export starts, or as the refusal's message box opens, which `screenshot window` shows. The export is finished when the folder exists under `exports`, and the log then carries `ShotExporter - Exported the shot to <path>`.

---

## Tests

The `shot_export` module of `MikanCmd -runTests` (`src/Editor/Export/Test/ShotExportTests.cpp`) exports a synthetic packed take and checks the camera track against the take-to-world transform, the plate's bytes, the manifest, the environment's orientation, and that a refused or cancelled export leaves no folder.

The add-on's own checks import a folder into headless Blender and compare each mesh vertex's projection through Blender's camera against the pinhole projection from `camera.json`.

---

## Known limits

- Still capture kinds are not exported.
- Quad and box stencils are not exported.
- The occlusion matte track is not exported, so a consumer gets the mesh's silhouettes uncorrected ([occlusion-matte.md](./occlusion-matte.md)).
- The lighting is order-2 spherical harmonics, which lights a matte surface and gives a glossy one nothing to reflect.
- A pose track override on the source is ignored.
