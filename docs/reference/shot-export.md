<!--
SPDX-AI-Disclosure: ai-generated
SPDX-AI-Provider: Anthropic
-->

# Recordings and their shots

How a take leaves the editor for an offline renderer: a take recorder output writes each recording as a folder that holds one shot folder per scene it passed through, and each shot folder holds the plate, its camera track in world space, the scene's model stencil meshes and its quad and box stencils, the scene's quad, box, model and surface shapes with a movie of each picture they show, the scene's lighting, the spot lights of the scene's stage with a track of their color, the stage's pixel grids with an image of their pixels per frame, a track of each of those meshes, stencils, shapes, lights and grids that moved, the avatars clients recorded in the shot, and the shot's audio stems. The MikanXR_Blender add-on (its own repo) builds a Cycles scene from a shot folder, and Blender renders and composites. The recorder itself is in [compositor.md](./compositor.md), the client side of avatar recording in [wire-protocol.md](./wire-protocol.md#avatar-recording), the mesh in [occlusion-mesh.md](./occlusion-mesh.md), and the lighting in [scene-lighting.md](./scene-lighting.md).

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
    plate.matte.json
    plate.matte.bin
    matte/label_<frame>.png
    camera.json
    frames.json
    tracks.bin
    lighting.json
    environment.hdr
    lights.json
    lights/<grid>.png
    avatars.json
    avatars.bin
    avatars/<client>_<recording id>_<shot index>.mkavtrk
    audio/<label>.wav
    textures/<source>.mp4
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
| `tracks.bin` | the world transform per plate frame of each mesh, stencil, shape, spot light and pixel grid that moved |
| `lighting.json` | the spherical harmonic coefficients and the key light |
| `environment.hdr` | the lighting as a lat-long image |
| `lights.json` | the spot lights and pixel grids of the scene's stage and the track of the spot lights' channel bytes |
| `lights/<grid>.png` | one per pixel grid, its pixels' channel bytes with a row per plate frame |
| `avatars.json` | the avatar table |
| `avatars.bin` | every avatar's pose records |
| `avatars/*.mkavtrk` | the avatar tracks clients uploaded for this shot |
| `audio/<label>.wav` | one per audio stem the recording held |
| `textures/<source>.<ext>` | one movie per texture source the shot's shapes show, frame for frame with the plate |
| `matte/label_<frame>.png` | the occlusion matte's labels, one image per plate frame |
| `plate.matte.json`, `plate.matte.bin` | the occlusion matte's sidecar, for the editor |

`lighting.json` and `environment.hdr` are written only when the scene has a captured light probe, and the manifest then names them. `lights.json` is written only when the scene's stage has at least one enabled spot light or pixel grid, and the manifest then names it as `lights`. `tracks.bin` is written only when at least one mesh, stencil, shape, spot light or pixel grid moved during the shot, and the manifest then names it in its `tracks` block. The lens's `keys` are written only when its focus or aperture changed during the shot. The avatar members are written only when at least one avatar has a record on a frame the shot holds, and the manifest then names `avatars.json` as `avatars`. The audio members are written only when at least one stem finished whole, and the manifest then carries the `audio` block. The `shapes` block is written only when the compositor draws at least one quad, box, model or surface shape of the scene, the `stencils` block only when the scene has at least one enabled quad or box stencil, and the `textures` block only when at least one texture movie was written whole. The recorder writes no matte member: `MikanCmd -occlusionMatte` builds them from a finished shot and adds the `matte` block to its manifest ([occlusion-matte.md](./occlusion-matte.md)).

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
  "lens": {"focus_distance": 1.5, "aperture_diameter_mm": 4.0,
           "keys": [[0, 1.5, 4.0], [312, 2.25, 4.0]]},
  "camera_setup": {"id": 7, "stage_to_world": [16 floats, row-major, stage to world]},
  "meshes": [
    {"name": "OcclusionMesh", "file": "../shared/meshes/<sha256>.glb",
     "transform": [16 floats, row-major, mesh local to world], "client_holdout": true,
     "cull_mode": "none"}
  ],
  "tracks": {"file": "tracks.bin", "frame_count": 900},
  "stencils": [
    {"name": "STN_Window", "kind": "quad", "width": 1.2, "height": 0.8, "double_sided": false,
     "transform": [16 floats, row-major, stencil local to world], "cull_mode": "zAxis"},
    {"name": "STN_Desk", "kind": "box", "size_x": 1.5, "size_y": 0.75, "size_z": 0.6,
     "transform": [16 floats, row-major, stencil local to world], "cull_mode": "none"}
  ],
  "lighting": "lighting.json",
  "environment": {"file": "environment.hdr", "projection": "equirectangular",
                  "width": 128, "height": 64, "center": "-Z", "right": "+X", "top": "+Y"},
  "lights": "lights.json",
  "avatars": "avatars.json",
  "audio": {"stems": [
    {"label": "mic", "kind": "input", "file": "audio/mic.wav",
     "sample_rate": 96000, "channel_count": 2, "sample_format": "f32",
     "frame_count": 2879680, "anchors": [[0, 0], [96000, 1000021], ...]}
  ]},
  "textures": [
    {"name": "SRC_Browser", "file": "textures/SRC_Browser.mp4",
     "width": 1024, "height": 768, "frame_count": 900},
    {"name": "SRC_Character", "file": "textures/SRC_Character.mp4",
     "width": 640, "height": 360, "frame_count": 900, "layout": "color_alpha"}
  ],
  "shapes": [
    {"name": "SHP_TierList", "kind": "quad", "width": 0.128, "height": 0.072, "double_sided": true,
     "casts_shadow": false, "transform": [16 floats, row-major, shape local to world],
     "material": "shapePT", "sampler": "rgbaTexture", "texture": "SRC_Browser"},
    {"name": "SHP_Crate", "kind": "box", "size_x": 0.2, "size_y": 0.3, "size_z": 0.4,
     "casts_shadow": true, "transform": [16 floats, row-major, shape local to world],
     "material": "shapePT", "sampler": "rgbaTexture", "texture": "SRC_Browser",
     "track": {"offset": 0}},
    {"name": "SHP_Statue", "kind": "model", "mesh": "../shared/meshes/<sha256>.glb",
     "transform": [16 floats, row-major, shape local to world], "casts_shadow": false},
    {"name": "SHP_Character", "kind": "surface", "mesh": "../shared/meshes/<sha256>.glb",
     "transform": [16 floats, row-major, shape local to world],
     "alpha_cutoff": 0.5, "casts_shadow": true, "double_sided": true,
     "material": "surfaceCutout", "sampler": "rgbaTexture", "texture": "SRC_Character"}
  ],
  "matte": {"folder": "matte", "pattern": "label_%06d.png", "width": 1920, "height": 1080,
            "frame_count": 900, "band_px": 64}
}
```

Version 2 differs from version 1 in four places:

- `recording`, `shot_index` and `scene` are new
- `source.capture` is gone, since a shot is not packed into a capture, and `source.session_id` is the recording id
- a mesh `file` and an avatar `model` name the recording's shared folder, `../shared/meshes/<sha256>.glb` and `../shared/avatars/<sha256>.vrm`, where version 1 named `meshes/<name>.glb` and `avatars/<sha256>.vrm` in the shot folder
- the plate is the encoder's own movie, not a capture member

The `textures`, `shapes` and `stencils` blocks and the `lights` member came later within version 2, and so did a texture's `layout`, a shape's `casts_shadow`, the `surface`, `box` and `model` shape kinds, a mesh's `cull_mode`, and the `pixel_grid` light kind with its `lights/` images. They are optional, so a reader that does not know them reads the rest unchanged. A reader skips a shape of a kind it does not know, a light of a kind it does not know, and a texture of a layout it does not know. The `lens` member also came later within version 2. The editor always writes it, and a reader that finds none takes a focus distance of 1 meter and an aperture of 0. The `camera_setup` member came later still. The editor always writes it, and the avatar join refuses a shot with avatar tracks and without it. The `matte` member came after it, written only by the matte command. The `tracks` member, the `track` of a mesh, stencil, shape, spot light or pixel grid, and the lens's `keys` came last. A reader that does not know them takes each item where it stood when the shot began and the lens as it was then.

The members read as follows:

- **The camera track is a pose track.** `PoseTrackWriter` writes it with the keys the phone writes, one record per movie frame in time order, with `time_us` the presentation time at the stamped rate, `capture_timestamp_us` the steady clock time the compositor queued the frame at, and the undistorted pinhole values scaled to the frame size. `frame_rate` is the track's rate over its whole span, the periods the span holds counted by the median period (`PoseTrack::getFrameRate`), and 0 when the track is too short to have one. `duration_us` is the last record's `time_us`.

- **A record belongs to the plate frame its `time_us` names, not to the frame at its own index.** The editor's own tracks have a record for every plate frame, since a frame the encoder queue drops and a pause in the frames' arrival are filled with held frames (below), but a consumer that also reads phone takes rounds `time_us * frame_rate` to a frame, as the editor's own playback matches a decoded frame to its pose by time ([videosources.md](./videosources.md)). A phone take can write a movie frame without a pose record, which leaves a gap in the track.

- **A pause holds the frame before it.** The encoder places each frame on the shot's constant-rate timeline (`TakeFrameTimeline`). A gap of over 1.75 frame periods is a pause, and the frame after it skips the positions the pause lasted. Frames often arrive in a burst after a pause, so its length is decided from up to 9 frames after it, ending early at the next pause. For each position a pause or a dropped frame skipped, the encoder writes the frame before it again, into the plate, each texture movie, the camera track, the frame map, the lights, the tracks and the lens keys alike, so the picture, the stems, the avatars, the lights and the camera stay together through it. A held record keeps the `capture_timestamp_us` and the frame indices of the frame it holds, so the files show which frames were held, and its `time_us` is its own plate frame's. A pause with no frame after it ends the shot at its last frame.

- **The start of a shot drops no frame while the open is short enough.** The encoder opens the plate and each texture movie on its first frame, which blocks it for many frame times. Its queue takes `TakeEncoderJob::maxQueuedFramesWhileOpening` frames in place of `maxQueuedFrames` until the first frame is written and the backlog has drained, or until that many frames are written, so the start drops no frame while the open takes fewer than that many frame times. A dropped frame is held over by the frame before it, so the sound stays in step, but the picture loses that frame's motion.

- **`lens` is the shot camera's focus and aperture.** `focus_distance` is the distance in meters from the aperture to the plane the lens is focused on, and `aperture_diameter_mm` is the diameter of the lens's entrance pupil in millimeters, 0 when depth of field is off. Both are the values when the shot began. A key of `keys` is `[plate frame index, focus_distance, aperture_diameter_mm]`, the first on frame 0 and the next on each frame where either value differs from the frame before, and a key holds until the next. The values are sampled with the plate, as a spot light's bytes are. A renderer matches the live Depth of Field node's blur in pixels with an entrance pupil of this diameter, whatever sensor size it assumes: the blur diameter in pixels is the focal length in pixels times the aperture in meters times `|1/focus - 1/depth|`.

- **`tracks` names the tracks of the items that moved.** `tracks.bin` is little endian with no header. A track is `frame_count` records of `float32[16]`, row-major, in the same space and with the same meaning as its item's `transform`, and record N belongs to plate frame N. An entry of `meshes`, `stencils` or `shapes`, or a spot light or pixel grid of `lights.json`, carries `"track": {"offset": <byte offset into tracks.bin>}` when its item moved, and its `transform` stays the one when the shot began. An item moved when its world transform on any plate frame differs from its own on frame 0, so an item that held still has no track. The transforms are sampled with the plate, as a spot light's bytes are, so a frame the encoder queue drops takes its sample with it, and an item removed during the shot holds its last sampled transform from then on.

- **`camera_setup` is the shot camera's id and its stage's `stage_to_world`** when the shot began, the transform the camera track was carried into world by. It is named `camera_setup` because `camera` already names the camera track. The avatar join reads it to carry the avatar roots into the world.

- **`matte` names the occlusion matte's label images.** Plate frame N's labels are `<folder>/<pattern>` with N put into the printf `pattern`, `matte/label_000000.png` for the first frame, one per plate frame up to `frame_count`. Each is an 8-bit single channel PNG of `width` by `height`, the plate's size or a fraction of it, holding 0 where the matte removes a pixel the meshes cover, 128 where it keeps the meshes' answer and 255 where it adds a pixel they miss. `band_px` is the half width in plate pixels of the band around each occluding contour the labels may change. A second run of the command replaces the images and the member whole. The labels correct the model stencils in `meshes` that held still through the shot, and nothing else: a mesh with a `track` and the quad and box stencils stand for virtual objects, whose edges match nothing in the plate ([occlusion-matte.md](./occlusion-matte.md)).

- **Every matrix on disk is row-major**, as the pose track's is.

- **A mesh is the bytes the geometry route serves** ([wire-protocol.md](./wire-protocol.md)): positions in the model's own space with no axis conversion, textures embedded. Its `transform` is the stencil's world transform when the shot began, and `cull_mode` is the stencil's cull mode, as the stencils block below states it.

- **`lighting.json`** carries the 27 coefficients (coefficient times 3 plus channel) with the probe's exposure scale applied, the directionality, and the key light direction, all in stage space as the probe stores them, plus `stage_to_world` and the key light direction rotated into world as `key_light_direction_world`.

- **`environment.hdr`** is 128 by 64, linear float RGB, Radiance encoded. The centre of the image looks along world -Z, right of centre is +X, and the top row is +Y: a pixel centre `(u, v)` in [0,1) looks along `(sin(theta) sin(phi), cos(theta), -sin(theta) cos(phi))` with `phi = (u - 0.5) 2 pi` and `theta = v pi`. Each pixel is `SHLightingEnvironment::evalRadianceClamped` of that direction rotated into stage space. The coefficients are never rotated: spherical harmonics do not transform like vectors ([conventions.md](./conventions.md)), so the image is evaluated in the space the probe lives in. The clamp is why the image exists beside the coefficients, since a consumer that evaluated them unclamped would emit negative light.

---

## Shapes and their texture movies

A shot lists the quad, box, model and surface shapes of its scene that the compositor's graph draws, in that order, and records a movie of each texture source those shapes show, so a renderer can build a plane per quad, a cube per box and a mesh per model and surface that plays its movie as a picture. Each entry carries `casts_shadow`, the shape's own setting, which means the same for every kind: the Shape Shadow node casts from every mesh the shape draws. A shape is in the shot when its scene owns it and `CompositorNodeGraph::gatherReferencedSceneObjects` names it among the shapes the graph pulls. A quad whose width or height is 0 or less, a box with a size of 0 or less, and a model with no model loaded are left out of the shot with a warning.

- **A quad is a rectangle in its own XY plane.** It is `width` by `height`, centred on the origin, facing local +Z, with the picture's top row at local +Y. `transform` is the shape's world transform without its size, so the size is carried apart in `width` and `height`. A scale set on the component itself stays in `transform`, and a reader applies both.

- **A box is a cube of ±0.5 scaled by its sizes.** It is `size_x` by `size_y` by `size_z` meters along its local axes, centred on the origin, and `transform` is the shape's world transform without its size, as a quad's is. Each of the six faces carries the whole picture, laid on as `BoxShapeComponent` builds it. The table gives each face as it is seen from outside the box:

	| face | the picture's top edge | the picture's left edge |
	|---|---|---|
	| +X | +Z | -Y |
	| -X | -Z | -Y |
	| +Y | +X | -Z |
	| -Y | +X | +Z |
	| +Z | +Y | -X |
	| -Z | +Y | +X |

	The box draws unculled, so it carries no `double_sided`.

- **A model is its model's GLB.** `mesh` names the model's bytes as the geometry route serves them, written into the recording's shared folder through `ShotExport::writeSharedMesh` as a stencil's mesh is: positions in the model's own space with no axis conversion, its materials and textures embedded. `transform` is the shape's world transform. The compositor draws every mesh of the model with the one material its shape graph's draw node picks, so in the live composite the model's embedded materials never show, and a bound picture covers every mesh through that mesh's own UVs. A model entry with no `mesh`, left so when its mesh could not be written, is skipped by a reader with a warning, as a surface's is.

- **A box's or a model's binding is a quad's.** Both read `material`, `sampler` and `texture` from their saved graph by the one pattern below, and carry the three keys together or not at all.

- **A surface is its bent mesh.** `mesh` names a GLB in the recording's shared folder, written through `ShotExport::writeSharedMesh` as a stencil's is, holding one mesh: the strip the surface draws as the shot began, or while its picture is away the strip its last known picture size and its current crop and profile build, in the surface's local frame with no axis conversion, so the picture faces +Z, +Y is up and the picture's left edge is at -X, in meters with the surface's origin at the bottom centre of its flat strip. It carries positions, normals and indices, and UVs in picture coordinates with v= 0 at the picture's top, glTF's own convention: 0 to 1 across the whole picture, so a cropped surface's UVs cover only the crop's sub-range, as the live mesh samples the picture. `transform` is the surface's world transform, built as a quad's, and the size is in the vertices. `alpha_cutoff`, `casts_shadow` and `double_sided` are written on every surface entry, `double_sided` always true since the surface draws unculled. A surface whose picture was never seen has no size to build a mesh at, so it is listed without `mesh`, and the log says so. A reader skips a surface entry with no `mesh`, or whose `mesh` names a missing file, with a warning.

- **A texture movie holds the source's picture frame for frame with the plate.** It has exactly the plate's frame count and stamped rate, and its frame N is the source's picture when plate frame N was composited. The pictures ride the plate's packets to the encoder, so a frame the encoder queue drops is dropped from every movie together, and a held frame is held in every movie together. The movie's top row is the picture's top row as the quad shows it.

- **A frame with no picture is black.** A source whose texture is missing or empty on a frame records a black frame for it, so the count never drifts. A source that has no picture when the shot begins takes the size it is set up for, such as a browser source's page size, and a source with neither is left out with a warning.

- **A movie is the source's picture at its size when the shot began**, each dimension rounded down to even. A picture that changes size during the shot is scaled into the movie, as is a picture whose size was odd, so `width` and `height` are always the size of the picture in the movie. A movie no surface draws is opaque: its alpha is not recorded.

- **A source a surface draws keeps its alpha, as the `color_alpha` layout.** Its movie is exactly `2 * width` wide and `height` tall. The left half is the picture's straight color, the sender's premultiplied color divided by its alpha and black where the alpha is 0, still in the picture's own encoding (sRGB for a Spout sender) with no decode. The right half is the alpha byte itself as grey, so alpha 0.5 is byte 128, written through the same conversion and range as the color half with no transfer of its own. A source gets the layout when any shape drawing it in the shot is a surface. A quad drawing a `color_alpha` texture shows the color half uncut in the add-on. `TakeRecorderOutputComponent` reads such a source back through an `OutputFrameReadback` that keeps the texture's alpha, and `ShotExport::packColorAlphaPicture` packs each frame where the plate's frame is converted, so the encoder's pictures stay 3-channel BGR.

- **A source with no picture and no size of its own as the shot begins takes the surface's last known picture size.** A Spout source whose sender is gone is one. That is the size the surface last built its mesh at, the same size its exported mesh is built at. With no last known size either, the source and its movie are left out with a log line, and the surface entry is still written without its binding. A frame on which the source has no picture is black with alpha 0.

- **Only one shape graph pattern is understood.** A surface reads its binding through `SurfaceShapeComponent::resolveTextureBinding` over its saved graph, so its own texture source wins over the one its graph's node picks ([objects.md](./objects.md)). A shape's saved graph that reaches exactly one `DrawShapeMeshNode` from `OnRenderShape`, with exactly one connected texture pin fed by a texture source, gives the shape its `material` (the material asset's file stem), its `sampler` (the texture uniform the pin feeds) and its `texture` (the source's name, the `name` of a `textures` entry). A shape with no graph or a graph of another pattern, a source of no known size, or a movie not written whole, is listed without the three keys, and the log carries a warning naming the shape and why.

- **A movie's name is the source's component name, unique within the shot.** Component names are not unique, so a source whose name another source of the shot already took gets `_2`, `_3` appended, and each shape's `texture` names its own source's entry. Its file stem is that name made file safe as a shot folder's scene name is, with `_2`, `_3` appended when another source of the shot took the stem, ignoring case. The extension is the one its movie writer chose, named in `file`. Each movie's writer picks its backend on its own, so it can differ from the plate's.

---

## Stencils

A shot lists the quad and box stencils its scene owns and has enabled in its `stencils` block, quads first, whether or not the compositor's graph uses them, by the rule the model stencils in `meshes` follow. Model stencils stay in `meshes`, since they carry a mesh file.

- **A stencil is a unit shape scaled by its size.** A quad stencil is the square of ±0.5 in its local XY plane scaled to `width` by `height`, and a box stencil the cube of ±0.5 scaled to `size_x` by `size_y` by `size_z`, both centred on the origin, in meters. `transform` is the stencil's world transform without its size, when the shot began.

- **`double_sided` is a quad stencil's own flag.** A one sided quad stencil draws only while the camera sees its local +Z side.

- **`cull_mode` is the stencil's cull mode by its project name**, one of `none`, `zAxis`, `yAxis` and `xAxis`, on every stencil and on every `meshes` entry. With an axis named, the stencil draws only while the camera is on the positive side of that local axis, through the stencil's origin. With `none` it always draws.

---

## Spot lights and pixel grids

A shot lists the enabled spot lights (`RGBSpotLightComponent`) of its scene's stage, the stage whose id is the light's `stage_id`, with a track of their DMX channel bytes, so a renderer can build one spot light per fixture and key its color and power on the frames they change. After them it lists the stage's enabled pixel grids (`RGBPixelGridComponent`), by the same rule (`RGBPixelGridSystem::getEnabledStageGrids`), each with an image of its pixels over the shot.

```
{
  "format": "mikan-shot-lights", "version": 1,
  "frame_count": 217,
  "lights": [
    {"name": "LIGHT_gen_0", "kind": "spot",
     "transform": [16 floats, row-major, light local to world],
     "cone_angle_degrees": 90.0, "cone_range_meters": 0.3,
     "max_wattage": 0.3, "lumens_per_watt": 83.0,
     "keys": [[0, 255, 180, 120], [95, 0, 0, 0]],
     "track": {"offset": 57600}},
    {"name": "GRID_Panel", "kind": "pixel_grid",
     "transform": [16 floats, row-major, grid local to world],
     "columns": 8, "rows": 8, "pixel_size_mm": [30.0, 30.0, 10.0], "pixel_separation_mm": [40.0, 40.0],
     "max_wattage": 0.3, "lumens_per_watt": 83.0,
     "pixels": "lights/GRID_Panel.png"}
  ]
}
```

- **A spot light shines along its local -Z**, the axis the editor's cone is drawn along. `transform` is the light's world transform when the shot began, and `track` names its track in `tracks.bin` when it moved during the shot. `cone_angle_degrees` is the full angle of the cone, and `cone_range_meters` its length.

- **A key is `[plate frame index, red, green, blue]`.** The values are the raw DMX channel bytes, a fraction of the fixture's full output per channel, with no color transform applied. Each light's first key is on frame 0, and a key holds until the next one, which is written only on a frame whose bytes differ. `frame_count` is the plate's frame count.

- **The bytes are sampled with the plate.** They are read from each light as a frame is composited and ride that frame's encoder packet, so a key falls on the plate frame composited in the tick the bytes changed, and a frame the encoder queue drops takes its sample with it. A light removed during the shot reads as zeros from then on.

- **A light at full output emits `max_wattage * lumens_per_watt` lumens.** A consumer scales that by the bytes. The emitter spec is the fixture's own, set on the light in the project.

- **A light's name is its component name, unique within the file**, with `_2`, `_3` appended to a name an earlier light took, spot lights and pixel grids together.

- **A key can lead the change seen in the plate.** The bytes are read when the frame is composited, while the plate picture was captured a frame queue earlier, and a physical fixture and a client each add their own latency, so a key can fall a few frames before the change shows in the plate.

- **A light disabled during a shot stays in it** with its component's bytes, since the disabled flag is read when the shot begins.

- **A shape disabled when its shot begins is left out of it**, as a disabled stencil is. The flag is read once, so a shape enabled later in the shot is still absent, and one disabled later is still present for the whole shot.

The pixel grids read as follows:

- **A grid is a panel of pixel boxes facing its local +Z.** Columns run along local +X and rows along local -Y, the whole grid centred on the origin, so the pixel at `(column, row)` is centred at `((column - (columns - 1) / 2) * separation_x, -(row - (rows - 1) / 2) * separation_y, 0)`, as `RGBPixelGridDefinition::getPixelLocalCenter` places it. Row 0 is the top row and column 0 the left column as the panel is seen from its front. Each pixel is a box of `pixel_size_mm` centred on that point on all three axes, its Z the panel's depth, and `pixel_separation_mm` is the centre to centre spacing of neighbouring pixels, both in millimeters. `transform` is the grid's world transform when the shot began, and `track` names its track in `tracks.bin` when it moved during the shot.

- **`max_wattage` and `lumens_per_watt` are the fixture's one emitter spec**, the pair every DMX fixture carries on its definition, written as the project holds it. The editor gives a grid's pair no rule of its own: nothing in it reads them per pixel or for the whole panel. Their defaults, 0.3 W at 83 lm/W, are one RGB LED's.

- **`pixels` names the grid's image**, `lights/<stem>.png` in the shot folder, the stem the grid's name made file safe as a texture movie's is, with `_2`, `_3` appended when another grid of the shot took it, ignoring case. A grid entry carries no `keys`.

- **The image is 8-bit RGB with a column per pixel and a row per plate frame.** It is `columns * rows` wide and `frame_count` tall, row 0 the plate's first frame. Pixel `x` of a row is the grid's pixel at `x = row * columns + column`, so each image row holds the panel's rows top to bottom, each left to right. The values are the raw DMX channel bytes, as a spot light's keys are. The fixture's own buffer is in its wire order, which `origin_pixel` and `zig_zag` set, and each sample is carried into grid order through `getPixelWireIndex` as it is taken, so the bytes a frame carries are already its image row.

- **The grid's bytes are sampled with the plate**, as a spot light's are: they ride each frame's packet after the spot lights' bytes, a frame the encoder queue drops takes its row with it, and a grid removed during the shot reads as zeros from then on.

---

## The audio stems

A take recorder with audio sources ([compositor.md](./compositor.md)) records one stem per source per shot. A stem is a WAV file at the device's rate, channel count and sample format, whose frame 0 is the sample at the shot's plate zero, the time the arrivals of the shot's first frames agree its frame 0 belongs at. Its header is `WAVE_FORMAT_EXTENSIBLE` when the device names a speaker layout or has more than two channels, and RF64 once the file outgrows a RIFF size.

- **A shot change loses no frame.** The frame that ends a shot is the first frame of the next: the shot ends on the old compositor's last frame and the next begins with the new compositor's first, so every frame recorded belongs to a shot. A shot's stem runs to one period past its last frame on the shot's fitted arrival line, and the next shot's stem starts at its own plate zero, both cut from the one device stream, so the two can overlap by a few milliseconds. What lies between is only the real time during which the new scene's compositor had not composited a frame yet, which has no picture and no sound in either shot.

- **An audio stem is placed by its anchors.** Each anchor is `[stem frame index, plate time_us]`, both strictly increasing, and the first is `[0, 0]`. Between anchors and past the last, a consumer interpolates, since the device clock drifts against the movie's constant rate by a few parts per thousand. The anchors are taken against the steady clock and carried to plate time through the shot's fitted frame arrivals (`convertAnchorsToPlateTime`), and any anchor that does not move both forward is dropped.

- `kind` is `input` (a recording device) or `loopback` (what an output device played), and `sample_format` is `s16`, `s24`, `s32` or `f32`. A stem whose source failed or lost its device is still written, padded with silence to its end, and the log says so. A source that failed to open at arming, or was still opening after 5 s, records no stem in any shot.

---

## The avatars

A client that records avatars during a recording uploads one avatar track per client per shot into the shot folder's `avatars/`, and each avatar's model into the shared folder's `avatars/` ([videosources.md](./videosources.md#avatar-tracks) holds the file layout). A record names the client frame index of the picture it goes with, and the shot's `frames.json` names, for each camera record, the client frame its composite took from each client. `ShotAvatarJoiner` joins the two:

- Each camera record takes the pose of the client frame the frame map names for it under the track's `client_id`, and that record's `time_us` is the avatar record's time. A client frame that served two camera records, as a client slower than the plate gives, joins both. A held camera record keeps the client frames of the frame it holds, so it joins that frame's pose. A client frame no composite took, as a client faster than the plate gives, is dropped, and so is a camera record whose entry is -1.

- A frame map with no array for the track's client, a version 1 map among them, joins by `frame_indices` instead: a record's index goes to the camera record holding that frame index. That is the join for a track recorded before clients sent their own frame index, whose records carry the editor's frame index. A held record shares its frame index with the frame it holds and the first record takes the pose, so this join leaves held records without one.

- When two records of one avatar name the same client frame, the later one in the track file wins.

- A frame map whose record count differs from the camera track's joins no avatars, and the log carries a warning. So does a track that does not load, which leaves out that track alone.

The uploads arrive after the recording stops, so usually after the shot is written. Once an upload's file is in place, `TakeRecorderOutputSystem` joins the written shots it concerns again: a track upload names its shot, and a model upload concerns every shot of the recording that has a track. A shot still being written is joined when the output reports it written (`notifyShotWritten`), if a track has landed by then. The joins run one at a time on the system's `ShotAvatarJoiner` worker, which needs nothing but the shot folder: the tracks, `frames.json`, the times in `camera.json`, and `camera_setup.stage_to_world` in `shot.json`. So a shot joins an upload after its output is deleted, and after another project is loaded, for as long as the editor runs. A project unload finishes the joins already asked for. A join writes `avatars.bin` and `avatars.json`, then sets the `avatars` member of `shot.json` and keeps every other member's value, digits and place, or leaves `shot.json` alone when the member is already right. Each file goes through a hidden temporary file and a rename. `avatars.bin` and `avatars.json` are replaced one after the other, not together, so a reader that sees `shot.json` change re-reads both.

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
| quad and box stencil | stencil local, scaled by its size | stencil local to world, without the size | `QuadStencilComponent`'s or `BoxStencilComponent`'s world transform |
| quad shape | shape local, scaled by its size | shape local to world, without the size | `QuadShapeComponent`'s world transform |
| box shape | shape local, scaled by its size | shape local to world, without the size | `BoxShapeComponent`'s world transform |
| model shape | the model's own space | the model's own space, with its world transform in the manifest | `ModelShapeComponent`'s world transform |
| surface shape | surface local, the size in the vertices | the mesh in surface local, with its world transform in the manifest | `SurfaceShapeComponent`'s world transform |
| lighting | stage space | stage space in `lighting.json`, world in `environment.hdr` | the rotation of the probe's stage |
| spot light | light local, shining along -Z | light local to world | `RGBSpotLightComponent`'s world transform |
| pixel grid | grid local, facing +Z | grid local to world | `RGBPixelGridComponent`'s world transform |

A track in `tracks.bin` is in the space its item's row gives for the folder, one transform per plate frame.

A consumer applies one axis conversion of its own. Blender's is in the add-on's `convert.py`, and it needs none for the camera's own axes, since a Blender camera also looks down -Z with +Y up.

---

## The code

- `TakeRecorderOutputComponent` (`src/Editor/ECS/Output`) owns a recording: the recording folder, the shot sequencing on a change of compositor, the audio segments, and `recording.json`. It holds a shot only until it is written, and keeps its counts and its `recording.json` entry. Its default `resolveShotSetup` gathers a shot's setup on the main thread when the shot begins: the camera and its undistorted intrinsics, its stage-to-world transform, its focus distance and aperture, the scene's name and id, the enabled model stencils of the scene with a loaded model and the GLB bytes of each, its enabled quad and box stencils, the scene's light probe, the quad, box, model and surface shapes the compositor draws with the texture sources they show and each model's and surface's mesh as GLB bytes, and the enabled spot lights and pixel grids of the scene's stage (`gatherStageLights`), each grid with its table of wire indices in grid order (`makePixelGridWireIndices`). Per frame it reads each texture source's picture back beside the video frame, each through an `OutputFrameReadback` of its own, samples each spot light's channel bytes and each grid's pixels in grid order, samples each item's world transform (`sampleItemTransforms`, in the order of `TakeShotSetup::getItems`: meshes, stencils, shapes, spot lights, pixel grids) and the shot camera's focus and aperture, and hands them all to the shot in the frame's packet. Tests replace the setup, the pixels, the light bytes, the grid bytes, the item transforms and the lens through `setShotSetupResolver`, `setFramePixelReader`, `setSourcePixelReader`, `setLightByteReader`, `setPixelGridByteReader`, `setItemTransformReader` and `setLensReader`.

- `ShapeNodeGraph::gatherDrawBindings` (`src/Editor/NodeEditors/Graphs/ShapeNodeGraph.h`) names what each draw node of a shape graph draws with, by walking the graph, and `findSingleTextureSourceBinding` picks the one pattern the shot understands ([scripting.md](./scripting.md)).

- `TakeShotWriter` (`src/Editor/ECS/Output/TakeShotWriter.h`) is one shot: it creates the shot folder, runs a `TakeEncoder` into `.working/` with one extra movie per texture source, and once the encoder and the shot's audio segment are done writes every member on a worker thread of its own, in the order plate, texture movies, model and surface meshes, camera, frame map, meshes, tracks, lighting, lights and grid images, audio, `shot.json`. The tracks come before `lights.json` and `shot.json`, which name their offsets. The encoder writes each packet's pictures into the extra movies beside the plate frame, closes them with the plate, and stamps them with the plate's rate, and a movie that does not hold every plate frame is left out. It hands back each written frame's light bytes, item transforms and lens in its `TakeWrittenFrame`, which marks a held frame. Its states run recording, encoding, writing, then finished, empty (no frame, folder removed) or failed. It writes `shot.json` once, and two members are added to the file later: `avatars` by the join and `matte` by `MikanCmd`. The editor and `MikanCmd` each read and then replace `shot.json`, so when both do so within the same few milliseconds the later write wins and the other's change is lost.

- `TakeAudioStems` (`src/Editor/ECS/Output/TakeAudioStems.h`) opens one `AudioStemRecorder` per source at arming, each on a thread of its own, and per shot begins a segment at the shot's plate zero into `.working/audio/` and ends it at the shot's audio end on a thread of its own. `placeInShot` moves a finished segment's stems to `audio/` and carries their anchors to plate time.

- `ShotExport` (`src/Editor/Export/ShotExport.h`) holds the member writers, which name no ECS, GL, or window type: `writeCameraTrack`, `writeTracks`, `makeLensKeys`, `writeSharedMesh`, `writeLighting`, `writeEnvironmentMap`, `writeLights` with `makePixelGridImage` and `makePixelGridFiles`, `packColorAlphaPicture`, `makeSurfaceMeshGlb`, `makeShotConfig`, `makeRecordingConfig`, `makeShotFolderName`, and the atomic file writes every member goes through.

- `ShotReader` (`src/Editor/Export/ShotReader.h`) reads a shot folder's `shot.json`. `parseShotManifest` parses it whole and refuses a manifest of another format or version. `readCameraSetup` reads the camera id and the stage from a parsed manifest, for the avatar join. `readShotMatteManifest` reads what the occlusion matte needs, the plate, the camera track and each mesh that held still with its transform, through the same parse. A mesh with a `track` is left out by name before its file is checked, and a shot whose meshes all moved is refused.

- `ShotMatteExport` (`src/Editor/Export/ShotMatteExport.h`) gathers a shot's matte inputs, writes the label images from the matte sidecar, and adds the `matte` member to `shot.json` ([occlusion-matte.md](./occlusion-matte.md)).

- `ShotAvatarExport` (`src/Editor/Export/ShotAvatarExport.h`) finds a shot's avatar tracks, joins their records through the frame map, and writes the avatar members. It reads the track bytes itself rather than through `AvatarTrack::loadFromFile`, which resolves the path through the project.

- `ShotAvatarJoiner` (`src/Editor/Export/ShotAvatarJoiner.h`) runs that join for one shot folder from its files alone (`joinShot`), and holds the worker that runs the joins in order. Its thread starts with the first request. A request for a shot already waiting is folded into it, one for the shot being joined runs once more, and a join that fails is logged and does not stop the next.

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

The `shot_export` module of `MikanCmd -runTests` (`src/Editor/Export/Test/ShotExportTests.cpp`) checks the member writers: the camera track against the stage-to-world transform, the manifest's version 2 keys and `recording.json`, the `lens` member at the defaults and at a set focus and aperture, the shot reader's round trip of `camera_setup` and its refusals, the lens a `TakeShotWriter` carries from its setup, the `textures` and `shapes` blocks with a shape's transform round trip and a shape without a texture, a surface entry and its `color_alpha` texture, a surface with no mesh, a surface's GLB written to the shared folder by a `TakeShotWriter` and named by its entry with v= 0 at the picture's top, the `color_alpha` packing of half alpha, transparent, opaque and over-alpha pixels and of every byte under every alpha, the texture movie stems of sources whose names sanitize alike, the unique manifest names of sources that share a name, `lights.json` with its transforms, its keys on frame 0 and on each change, a frame short of bytes read as zeros, and the manifest's `lights` entry present only with lights, a box and a model shape, a quad and a box stencil and a model stencil's `cull_mode` in the manifest, the pixel grid entries after the spot lights with their images read back pixel by pixel, a frame short of a grid's bytes black in its image, and two grids whose names sanitize alike in images of their own, `tracks.bin` with a moved and a still item, the records read back, the offsets the manifest and `lights.json` name and no `track` for the still item, no `tracks.bin` and no `tracks` member when nothing moved, the lens keys on frame 0 and on each change and none for a lens that held still, a shared mesh written once for two shots, the environment's orientation, the audio block and its anchors, and the shot folder names. Its avatar cases write an avatar track through the client SDK's C API and check the table, the shared model present and absent, the record times from the camera track, the roots carried into the world, the dropped and the duplicate records, the join by client frame for a client free running at twice the plate rate, one slower than the plate, and client frames never composited, the fallback on `frame_indices` for a version 1 map and for a map with no array for the client, that a mismatched frame map joins no avatars, and that a track and then a model that arrive after the shot is written are joined from the shot folder alone, the same as from the stage track, keeping a `matte` member written between and every number's digits. The joiner's worker is checked with a track that lands during its shot's join and with a join that fails before another.

The `take_recorder` module drives a recorder through scripted frames of two compositors and a scripted audio stream, and checks the two shot folders, their entries in `recording.json`, the recording events in order, the per-shot stems split at the second shot's plate zero with no gap, that a shot with no frame leaves nothing, that a texture source's movie lands in each shot's `textures/` under the source's name with the plate's frame count, that a source with no picture records that many black frames, and that a source whose movie cannot be written leaves the shot whole, out of `textures` and its shape without a binding, with the other source's movie intact. It checks the movie size rule (the picture's size, the source's own, then the surface's last known), that a source a surface draws keeps its alpha whether a quad or the surface adds it first, and that a source a surface draws records a movie twice as wide with its straight color and alpha while one with no picture records black with alpha 0. The GL readback that keeps a source's alpha is checked by a live drive only. With scripted light bytes it checks that a spot light whose color changes mid-shot is keyed on the plate frame it changed on, that the next shot keys it again on its own frame 0, that a light whose bytes never read is keyed dark on frame 0 only, and that a shot without lights has no `lights.json`. With a scripted scene it checks that a shot carries its box shape's binding, its model shape's mesh in the shared folder, its quad and box stencils and its model stencil's `cull_mode`, and that a grid wired from its lower right corner in a zig-zag lands in its image in grid order, with the frame its color changed on in the matching row. It checks that each shot's `lens` carries the focus and aperture its own setup read, and the defaults for a setup that sets none. With a stall after each shot's first frame it checks that the first frame is held through the stall, that a click in the audio lands on the plate frame of the arrival it rode in with, that the stem lasts as long as the plate, and that an avatar posed on every frame its client published joins every plate frame, the held ones included. With scripted item transforms and lens it checks that a shape and a spot light that move mid-shot get tracks whose records change on the plate frames they moved on, that the items that stood still get none, and that a focus pull keys the lens on its plate frame.

The `shot_matte` module (`src/Editor/Export/Test/ShotMatteTests.cpp`) gathers a synthetic shot's matte inputs by its folder and by its `shot.json` and checks the camera track, the mesh, its transform and the sidecar path, and the refusal of a path that is no shot, a missing mesh file and a shot with no meshes. It checks that of a moved and a still mesh the still one is gathered and the moved one is named, its missing file not read, and that a shot whose only mesh moved is refused. It writes label images from a matte track and checks their values, their names and that a second, shorter run replaces the first, and it checks that adding the `matte` member leaves every other member of a writer's `shot.json` as it was, a member it does not know included, and that a second write replaces the member in place. The segmenter is not run.

The `video_recording` module checks that a frame the encoder queue drops leaves the plate and its extra movie with equal frame counts and each extra frame and each written frame's light bytes, item transforms and lens paired with its plate frame, closed up in a take that keeps its nominal rate and held over in one that stamps its measured rate, that a packet missing its picture writes a black frame, that an extra movie is stamped with the plate's measured rate, that a burst of frames pushed while the movies open is all taken, and that the deeper queue ends once the burst has drained or once that many frames are written. It checks the timeline alone: a steady jittered run, one pause, a pause followed by a burst, two pauses close together, a pause after the first frame and one just before the finish, a take that ends a few frames after a burst, and a 15 fps source under a nominal 30 and a 24 fps source on 60 Hz ticks, which must hold no frame, the last two fed one arrival at a time. On the arrival spacing of three real takes with pauses, every frame after the first 10 must land within 40 ms of its arrival. Through the encoder it checks that after a pause the plate, the extra movie, the pose track, the frame map and the written frames hold the frame before the pause for each period it lasted, with the rate of the same frames without the pause, that the frames after a pause wait outside the queue and enter it together without making the next frame drop, and that a take too short to measure spreads its held frames evenly between the arrivals around them. The `shape_graph_bindings` module checks the draw binding walk on shape graphs built in memory: one draw node sampling one texture source, two draw nodes and their two materials, and a texture asset in place of a source. Without a window a material loads no uniforms, so those tests add the draw node's texture pin themselves.

The add-on's own checks import a folder into headless Blender and compare each mesh vertex's projection through Blender's camera against the pinhole projection from `camera.json`.

---

## Known limits

- A surface's mesh is taken when the shot begins, so a surface edited during the shot is written as it began.
- A shape's size is taken when the shot begins, so a shape resized during the shot is written at the size it began with.
- A texture movie that no surface draws has no alpha, so a picture with transparent parts a quad shows is recorded opaque.
- The `color_alpha` movie's alpha half is compressed like its color, by whichever codec the movie writer chose, so a cutout from it is only as clean as the encode.
- A shape graph of any other pattern than one draw node sampling one texture source carries no material, sampler or texture.
- A spot light's cone and emitter spec are taken when the shot begins, and so is a pixel grid's layout.
- A pixel grid's image is written once the shot ends, so its frames' bytes are held in memory until then, as are every item's transforms until `tracks.bin` is written.
- The light probe was captured from the real set, which the physical fixtures already light, so a renderer that adds the environment and the spot lights can count that light twice. The add-on's `LIGHT_STRENGTH_SCALE` and the world strength are the knobs that balance them.
- The occlusion matte is built per shot by hand after recording, so a shot without a `matte` member gives a consumer the mesh's silhouettes uncorrected ([occlusion-matte.md](./occlusion-matte.md)).
- The meshes' geometry, the stencils' sizes, the lighting and the stage-to-world transform are taken when the shot begins, so an edit to them during the shot is not in it.
- The lighting is order-2 spherical harmonics, which lights a matte surface and gives a glossy one nothing to reflect.
- The composited output is not recorded.
