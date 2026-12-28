<!--
SPDX-AI-Disclosure: ai-generated
SPDX-AI-Provider: Anthropic
-->

# Occlusion mesh

The occlusion mesh is a static room mesh fused from the LiDAR depth a phone records beside a take, registered as a model stencil so a composited character is hidden by the real furniture it walks behind. This doc covers the fusion pipeline, the editor stage and the headless command that drive it, the files they write, and the spaces everything lives in. The decision behind the design and the measurements that led to it are in [the proposal](../proposals/occlusion-mesh.md); the take format it consumes is in [videosources.md](./videosources.md) ("Pose tracks" and "Depth tracks"); the single-frame depth proxy it supersedes for occlusion is in [depth-proxy-mesh.md](./depth-proxy-mesh.md); the per-frame matte that corrects its silhouettes in the compositor is in [occlusion-matte.md](./occlusion-matte.md).

## Input

A `trackcamera` capture recorded by MikanARStreamer on a LiDAR phone, in the project's `captures` folder: its `movie_pose` member (version 2, declaring `depth_width`, `depth_height`, `depth_unit_mm`) and its `depth` and `confidence` members ([videosources.md](./videosources.md), "Capture archives"). Record `i` of the two members belongs to frame `i` of the pose track's file order. `PoseTrack` sorts frames by time on load and keeps that position as `PoseTrackFrame::fileIndex`, which is the only key the fusion reads records by. The depth members are read from the capture whatever track the source plays, so a source with a pose track override still finds them.

The take must be aligned: `FileVideoSourceDefinition::hasPoseOffset()` must hold, since the mesh is placed in the stage through that offset and an unaligned take has nowhere to go.

## Pipeline (`src/Editor/Reconstruction`)

`OcclusionMeshBuilder::build` is pure data in and data out: a `PoseTrack`, an open `DepthTrackReader`, settings, an optional progress and cancel observer, and a result. Every other entry point calls it the same way.

1. Keyframes: every `keyframeStride`th frame in time order (default 3).
2. Bounds: every fourth keyframe's confidence-2 pixels, back-projected and transformed to world, trimmed to the 0.5 and 99.5 percentile per axis, padded by `boundsMargin` (0.3 m). With `bBoundsOverride` set, the operator's box (`boundsOverrideLo`, `boundsOverrideHi`, in the take's ARKit world) replaces them, so a long walk around a small subject does not widen the grid.
3. Volume: `TsdfVolume`, a dense truncated signed distance grid over that box. Default 1.5 cm voxels with a 6 cm truncation (the room preset); 8 mm and 3.2 cm for a tabletop. The voxel grows by ten percent until the grid fits `maxVoxels` (60 million), and `OcclusionMeshBuildStats::bVoxelGrown` records when it did.
4. Integration, per keyframe: confidence 0, 1, 2 becomes weight 0, 0.5, 1; at a depth jump of more than 8 percent the near pixel is kept and every pixel farther than the nearest depth within 2 pixels is culled (the silhouette cull, below); every voxel in the frame's frustum takes the truncated signed distance into its running weighted average.
5. Trim: with `cameraPathRadius` set (default 2 m, 0 for off), `CameraPathClip` masks out every voxel farther than the radius from every fused camera position, so a sweep of a corner does not carry the rest of the room into the mesh. The test runs per block of four voxels against the block's centre, so the cut is quantised to about 6 cm at the room preset.
6. Extraction: unobserved voxels take the sign of their nearest observed voxel (without this every surface grows a back shell two voxels behind it), then marching cubes under the observed region dilated by one voxel and under the trim mask. A masked voxel is left out of the region, so no cube touching it is emitted and the surface ends there with a bare edge. Vertices on shared edges are welded.
7. Cleanup (`MeshCleanup`): degenerate and duplicate triangles, connected components under `minComponentTriangles` (500 for a room, 1500 for a tabletop), unreferenced vertices, area-weighted vertex normals.
8. Coverage (`MeshCoverage`), on every build: how well the fused keyframes observed each vertex of the clean mesh (below).
9. Texturing (`MeshTexturing`), when the caller hands `build` a `MovieDecoder` open on the take's movie: a rough colour so the mesh reads, not photogrammetry. `collectTextureViews` treats every fused keyframe (thinned to 256 on a long take) as a candidate, scores each by the triangles it sees from its pose and its depth record alone, and picks up to `textureViews` (16) greedily by how many triangles each adds to the coverage, so the costly colour decode is paid only for the chosen frames. Each chosen frame is decoded by presentation time (a frame the decoder cannot land on within half a frame period is skipped) and shrunk to a `textureTileWidth` (640 px) tile. The tiles form one atlas with a flat grey tile last. Each triangle takes the view that sees it best: every vertex projects onto a measured depth pixel no more than 5 cm in front of it (the farthest of the 3x3 around the pixel, since at the LiDAR's resolution a vertex on a concave edge rounds onto the nearer wall beside it), the face normal turns toward the camera by a cosine of at least 0.2, and among those the most frontal per metre wins. A triangle no view clears that floor for is tried again at a cosine of 0.05, since a stretched glancing view reads better than grey. Its vertices' texcoords are their projections into that tile, and a vertex shared by triangles of different views is split, so the textured mesh has more vertices than the fused one. `textureMesh` reports the source vertex of each split vertex, and the coverage record follows the split through it. Triangles no view sees land on the grey tile. Seams between views are visible and intended. On the measured desk take about a quarter of the triangles stay grey, and most of those face away from every camera position: the closed far sides the extraction gives an object whose back was never observed, which no frame can colour.

The silhouette cull decides how wide a thin object comes out. A LiDAR pixel spans about 4.5 mm at a metre, so a voxel just inside an object's edge often projects onto a background pixel and is marked free space, and with views from every side each side of a thin object erodes. The cull used to drop both pixels of a bad pair, which took the object's own edge pixel and left the background pixels one step further out to carve, so a can on a tabletop came out millimetres thin per side, scored against hand-marked silhouettes on the recording's own frames. Keeping the near pixel and culling the far side within 2 pixels (`TsdfVolumeConfig::gradientCullKeepsNear`, `gradientCullRadius`) brings it back to the marked width. A 3 pixel band overshoots to too wide, and no cull at all erodes more, since the mixed pixels at the edge then carve as well. On a room loop the change holds every accuracy measure against held-out LiDAR or improves it slightly at the cost of slightly more floaters, since the culled pixels no longer carve the junk in front of the background near edges either. The numbers are in the experiments repo's notes, against recordings that are not checked in.

Threads: integration splits the frustum's voxel box over z slabs, the trim mask over cell slabs, the coverage over vertices, and the view choice over triangles, through `parallelFor`; marching cubes, cleanup, and the vertex split are single-threaded. Cancellation is cooperative between frames, views, and phases.

## Coverage

An occlusion mesh is only as good as the take it is fused from, and a side the operator never faced comes out lumpy. The coverage pass measures that per vertex so the preview can show it ([the proposal](../proposals/occlusion-coverage-feedback.md) carries the evidence and the phone half). Every vertex of the clean mesh is projected into every fused keyframe's depth at the pose the frame was fused at, through `DepthProjection`, the projection `MeshTexturing` shares. The frame's pixel is usable when the fusion would have used it: kept by the fusion's silhouette cull (`gradientCull`, `gradientCullKeepsNear`, `gradientCullRadius`), confidence at least 1, and inside the depth range. A frame whose camera lies behind the vertex's surface counts nothing. A usable pixel then:

- supports the vertex when its depth agrees within the band, `max(supportBand, bandVoxels * voxel)`, which is 1.5 cm or two voxels
- carves it when it lies farther than the band (the frame says the space is empty)
- is hidden from it when it lies nearer, and counts nowhere

`MeshCoverageResult` keeps one record per vertex:

- `support` and `supportHigh` (the same at confidence 2)
- `carve`
- `directions`, the distinct bins the supporting cameras sat in: one frontal bin within 30 degrees of the normal and eight azimuth bins around it
- `bestCos`, the largest cosine between the normal and a supporting camera
- `nearest`, the distance to the nearest supporting camera
- the class

A vertex is good when `support >= 8`, `directions >= 3`, `bestCos >= 0.7`, and carve is at most a third of `support + carve`. It is weak when it is supported but fails any of those, and unseen when nothing supports it. The thresholds are first values fitted to one take and live in `MeshCoverageSettings`. The stats carry the share of the mesh's area in each class, apportioned a third of each triangle to each corner.

The pass reads the depth records in turn on one thread, since `DepthTrackReader` is one stream, and splits each frame's vertices over the threads. It scores every fused keyframe.

## Recorded poses

The fusion uses each frame's recorded ARKit pose as it is, so the mesh shares the world of the poses the camera plays. A frame-to-model registration once refined the poses against the model as it was fused, and it was removed on measurement. It moved each mesh rigidly off the recorded world by more than the depth error it was meant to remove, so against its own recorded track a refined mesh scored worse than a raw one on two tabletop recordings. Seen from another recording's ARKit session through the marker alignments alone, the way live use sees a mesh, refined did not beat raw either, and with the alignment error fitted out raw was equal or slightly better. The cross-session error was dominated by the marker alignment. The numbers are in the experiments repo's notes. Drift along a long sweep stays in the mesh as ARKit recorded it, and a pose graph with loop closures is the candidate if room-scale takes need more ([plan.md](../plan.md)).

## Spaces

| step | in | out | where |
|---|---|---|---|
| pose track load | row-major camera-to-world, ARKit world, ARKit camera axes (+Y up, -Z forward) | glm column-major, same spaces | `PoseTrack::readFrame` |
| a frame enters the fusion | ARKit camera axes | OpenCV camera axes (+Y down, +Z forward), ARKit world | `OcclusionMeshBuilder::toOpenCvCameraToWorld`, a half turn about the camera's X, once per frame |
| integrate | OpenCV camera, ARKit world | ARKit world | no flips |
| mesh | ARKit world | ARKit world, in the `.glb` | none |
| texturing | ARKit world | a view's OpenCV camera, then its tile's pixels | the view's pose through `toOpenCvCameraToWorld`, then the colour intrinsics scaled to the tile |
| coverage | ARKit world | a fused frame's OpenCV camera, then its depth pixel | the frame's fused pose through `toOpenCvCameraToWorld`, then `DepthProjection::projectToPixel` |
| stencil | ARKit world | editor world | `FileVideoSourceSystem::computeTakeToWorldTransform`, `stageWorld * poseOffset`, the composition `FileVideoSourceComponent::getLatestFrameCoupledPose` applies to a camera, lifted to the mesh |

Depth intrinsics are the frame's colour intrinsics scaled by `depth_width / image_width` and `depth_height / image_height` (`scaleIntrinsics`), and rays go through integer pixel positions. ARKit world and the editor's world share handedness and up axis, so the mesh needs no axis conversion anywhere. Triangles are wound counter-clockwise about their outward normal, which the Unreal client depends on. Texcoords are V-up in `TriangleMesh`, as `GlbMeshWriter` takes them, and the atlas image's rows run down, so the texturing flips V once when it writes a texcoord.

## The stage

`AppStage_OcclusionMeshBuild` (`src/Editor/AppStages/OcclusionMeshBuild`) is entered from a file video source's "Build Occlusion Mesh" function (`build_occlusion_mesh`). `tryEnterBuild` refuses, with a message box, media that is not a `trackcamera` capture, a pose track override that does not load, a capture without depth or movie members, an unaligned take, a take whose alignment is still settling from its height snap, a source no camera on a stage uses, or no project. The track is the override when the source has one from the capture's own session and the capture's `movie_pose` otherwise: an override recorded in another session indexes nothing in this capture's depth members, so it is skipped with a log line, as playback skips it. The stage then runs the depth proxy capture's worker pattern: the UI thread hands a copy of the pose track, the capture path with its depth and movie members, and the settings to a worker thread under a mutex, the worker opens the reader and a `MovieDecoder` on the movie member (through `Capture::makeSubfileUrl`, with no GL in sight) and calls the builder, and `update` polls the phase and frame counts into the panel each frame. A movie that will not open costs the texture, not the mesh. Cancel is a flag the builder checks between frames and views.

The panel offers the grid preset, the keyframe stride, the trim radius, and the texture toggle. After a build it shows the triangle count, grid, frames fused, voxels trimmed, the views used with the atlas size, the coverage shares, and a warning when the voxel grew past the preset.

The preview (`OcclusionMeshPreview`) draws the mesh solid where the stencil will land, lit through `Internal_PNT_TexturedLitColored`, and the viewport camera orbits it. On arrival and from "Frame Mesh", the orbit centres on the mesh's bounds at a distance that fits them, looking the way the fused cameras looked on average. A "View" combo picks what the mesh shows, from the views the build can show:

- Textured: the atlas, uploaded with its rows flipped since this shader samples V as given
- Shaded: plain grey
- Coverage: the class, green good, yellow weak, red unseen, the default after a build
- Observations, Directions, Viewing angle, Contradiction, Distance: one measure on a red to green ramp, grey where the measure has no value

Every view is the same geometry and material. An overlay writes its measure into the texcoord and samples a small colour table, so a switch rebuilds the vertex buffer only. A class boundary interpolates through yellow across one triangle, which is accepted. "Show the camera path" draws the fused camera positions as a polyline, which ties a weak side to where the operator walked.

The bounds box is drawn over the preview from the bounds the build used. Dragging one of its six face handles with the left mouse button moves that face along its axis (the right button orbits). "Rebuild In Box" carries the box into the next build's settings as the bounds override, and the settings page shows it with a "Use Automatic Bounds" reset. The box lasts for the stage session.

Create Stencil writes `<project>/models/OcclusionMesh_<timestamp>.glb` (`GlbMeshWriter`) and, when the mesh was textured, `OcclusionMesh_<timestamp>.png` beside it first, referenced from the glb's material as the base colour texture. Clients receive the png embedded in the model's GLB from the geometry route ([wire-protocol.md](./wire-protocol.md)), so they never read it from disk. It then creates a `ModelStencilComponent` under the active scene with that model path and the world transform above, and refreshes the asset catalog. The capture itself is never rewritten. A take without an active scene cannot be applied: stencils accept only a scene as their parent. The definition is tagged `capture_kind` occlusion mesh inside the creation, so the tag rides the create transaction. It is an editor-only property (UI and client hidden) that the Pipeline panel's Depth Mesh box lists by ([pipeline.md](./pipeline.md)). The headless `-occlusionMesh` command writes the mesh file only and creates no stencil.

The stencil records the take it was fused from on its definition, as `aligned_video_source_id` and `aligned_session_id`, with no property descriptor. When that source is aligned again for that session, by its marker shot or by Align Camera, `FileVideoSourceSystem::placeAlignedStencils` moves the stencil to the new placement. A hand-moved stencil is overwritten, since a re-alignment starts placement over. A stencil from another session stays where it is, and one already in place records no change, so opening a project moves nothing. The offset itself is not a recorded transaction, so undoing the stencil's move leaves the stencil off its take until the next alignment.

Drive scripts reach it with `function invoke FileVideoSourceSystem <componentId> build_occlusion_mesh`, then the stage commands in [automation.md](./automation.md): the build options and `set_option bounds` before a build, and `set_option view` and `frame_mesh` on the preview after one.

## The headless command

`MikanCmd.exe -occlusionMesh -take=<take.trackcamera> [-glb=<path>] [-voxel=<metres>] [-stride=<n>] [-pathRadius=<metres>] [-noTexture] [-textureViews=<n>] [-bounds=<lo.x,lo.y,lo.z,hi.x,hi.y,hi.z>] [-coverage=<dir>] [-gradientCull=<relative>] [-cullSymmetric] [-cullRadius=<pixels>]` runs the same builder on a capture outside the editor, reading the capture's own track, depth members, and movie, and writes the mesh and its atlas as `<glb stem>.png` beside the glb. The cull flags exist for comparing variants: `-gradientCull=0` turns the cull off, and `-cullSymmetric` restores the old cull that drops both pixels of a pair. It is the parity check against the Python harness in the experiments repo, which fuses the same take with `recon/fusion.py` and scores both.

`-bounds` fuses inside that box. `-coverage` writes the coverage record as one `.npy` per measure into the folder, indexed by the glb's vertices, so `numpy.load` reads each directly (`NpyWriter`, little-endian, version 1.0 header):

- `support.npy`, `support_high.npy`, `carve.npy` (`uint16`)
- `directions.npy`, `class.npy` (`uint8`, class 0 unseen, 1 weak, 2 good)
- `best_cos.npy`, `nearest.npy` (`float32`)

## glTF models

The mesh is written as a glTF binary rather than OBJ because a room is about a million triangles, which a text parser loads slowly and a binary buffer loads as a copy. `GltfModelImporter` (`src/Editor/Asset/Import`) reads `.glb` and `.gltf` through cgltf (`thirdparty/cgltf`): every triangle primitive in the scene becomes one triangulated mesh plus one wireframe mesh, node transforms are applied, and the base colour texture is loaded from the embedded image or its URI. glTF stores texture V down and the renderer samples V up, so the importer flips V at one point and `GlbMeshWriter` flips it back on the way out. `GlbMeshWriter::writeToBytes` also builds the GLB the geometry route serves to clients, from any model's loaded meshes. `ModelAssetReference` lists all three extensions, and the model resource manager matches extensions case-insensitively.

## Tests

`MikanCmd -runTests` carries five modules for this: `tsdf_volume` (marching cubes on an analytic sphere with its winding, the gradient cull in both its modes, a plane and a sphere fused from several poses, the absent back shell, the rim rule of `sample`, island removal, the camera path trim), `occlusion_mesh` (the file index through the sort, the camera axis conversion, a synthetic take with a scrambled file order packed as a capture and fused end to end, a coverage record per output vertex, a capped grid growing its voxel and a bounds box keeping it, the depth member reader), `mesh_coverage` (support, carve, and hidden against a synthetic plane, unusable pixels and a camera behind the surface counting nothing, direction bins from three azimuths, the class rule, area shares, the band following the voxel, the remap, an `.npy` round trip), `mesh_texturing` (a wall and a panel seen by two synthetic views, each triangle taking the view that faces and sees it, a quad behind every camera on the grey tile, the vertex split between views and its source vertex remap, texcoords through the vertex compaction), and `glb_mesh_writer` (a round trip through cgltf).

## Known limits

- Thin structures and anything that moves are absent. An open laptop lid on a desk is the measured example: the LiDAR sees it at high confidence from the front, and the views past its edge carve it away at any truncation.
- The texture is a projection from a handful of frames, so a surface seen only at a glance takes a stretched, oblique tile, and anything that moved between the fused frames and the chosen view is painted where the view saw it. The LiDAR depth that gates visibility is coarse, so a thin occluder can leak the view behind it onto a triangle. The far side the extraction closes an object with stays grey, since no frame saw it.
- The end-to-end seam of a long loop stays where ARKit's relocalisation put it, centimetres on a measured room loop. A loop constraint on top is an open question in the proposal.
- Fusion is CPU-only. A compute shader is the obvious later step and is tracked in `plan.md`.
