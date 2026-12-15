# Conventions

The math and coordinate conventions every subsystem assumes, in one place: math vocabulary, matrix conventions, world space, camera spaces, tracking spaces, rotations, intrinsics, and image/texture orientation. Mikan bridges OpenCV calibration, OpenGL rendering, and OpenVR tracking, and each disagrees with the others somewhere. This doc names each disagreement and its conversion point in code. See [calibration.md](./calibration.md) for the calibration algorithms themselves, [videosources.md](./videosources.md) for frame delivery, [objects.md](./objects.md) for how transforms attach to scene objects, and [wire-protocol.md](./wire-protocol.md) for the wire math types.

---

## Math vocabulary

- GLM is the working math library everywhere in the editor: `glm::vec3`, `glm::quat`, `glm::mat4` (float), with `glm::dmat4` / `glm::dvec3` / `glm::dquat` doubles in calibration paths.

- `src/Libraries/MikanMath` is a small helper DLL on top of GLM: `MathGLM.h` (axis accessors, ray/triangle/OBB intersection, composition helpers), `MathUtility.h` (scalar helpers, constants like `k_real64_pi`), `Transform.h` (`GlmTransform`, a TRS decomposition wrapper), `MathMikan.h`.

- Wire/config math types live in `src/Libraries/MikanClientAPI/Public/MikanMathTypes.h`: `MikanVector3f/d`, `MikanQuatf/d`, `MikanRotator3f` (Euler), `MikanMatrix4f`, `MikanMatrix3d`, `MikanMatrix4x3d`, `MikanTransform` (scale, rotation quat, position). The matrix structs document their storage as column major in the header.

- All conversions between GLM, OpenCV (`cv::Matx`, `cv::Vec`, `cv::Quatd`) and Mikan wire types are centralized in `MathTypeConversion.h` (plus `MathOpenCV.h`), which compile in from MikanCommon and are shared with MikanTrack. The `VRDevicePose` conversions are in `src/Editor/Math/VRDeviceTypeConversion.h`. `CameraMath`, which the sections below name, compiles in from MikanCommon as well. Do not hand-roll element copies elsewhere.

## Matrix and multiplication conventions

- GLM matrices are column major and indexed column-first (`m[col][row]`); vectors are column vectors, so transforms apply as `M * v` and chained transforms read right to left.

- OpenCV `cv::Matx` is indexed row-first (`m(row, col)`). Every GLM/OpenCV crossing transposes element order; `convertOpenCVCameraRelativePoseToGLMMat` in `CameraMath.cpp` spells this out ("GLM indexed by column first, OpenCV indexed by row first").

- Composition helpers in `MathGLM.h` use apply-order arguments: `glm_composite_xform(first, second)` returns `second * first` (apply `first`, then `second`), likewise `glm_composite_rotation`. `glm_relative_xform(parentWorldXform, childWorldXform)` returns `inverse(parent) * child`. Prefer these over raw `*` when order matters.

- `GlmTransform::rebuildMat()` composes `translation * (rotation * scale)`; `setMat4` decomposes with `glm::decompose` and drops skew/perspective.

## World space and units

- World space is OpenGL-style right handed: +X right, +Y up, +Z toward the viewer (camera forward is -Z). Comments asserting this: `computeCameraRayAtPixel` ("-Z is forward") and `CameraComponent::makeNewCameraFrameEvent` ("Camera up is along the y-axis") in `src/Editor/ECS/Camera/CameraComponent.cpp`.

- Client engines convert at one point each: Unreal's frame is a Y/Z swap away from Mikan's (the Unreal plugin's `MikanMath.cpp`), and a Unity client's is a Z mirror, position `(x, y, -z)` and quaternion `(-x, -y, z, w)`, since Unity is left handed with +Z forward and the same Y up.

- Units are meters. `src/Editor/ECS/Editor/EditorObjectSystem.h` states it twice ("scene is natively meters", "world units are meters"); default clip planes are `DEFAULT_MONO_ZNEAR` 0.1 m / `DEFAULT_MONO_ZFAR` 20 m (`CameraMath.h`).

- Millimeters appear only at physical-measurement boundaries and are suffixed as such: solvePnP object points and translations (`objectPointsMM`, `tvecMM`), marker size (`MarkerDefinition::k_lengthMMPropertyId`), stage bounds (`StageComponentDefinition::getStageBoundsMinMM`), mat-puck offsets. Converters `k_millimeters_to_meters` / `k_meters_to_millimeters` are in `MathTypeConversion.h`.

- A surface shape's mesh lives in a local frame matching a quad shape's: the picture faces +Z with its left edge at -X and UV v=0 at its top, +Y is up, and the origin is the flat strip's bottom center, so a side profile point (x forward, y up) lands at (0, y, x). `surfaceSidePlaneToLocal` in `src/Editor/ECS/Shape/SurfaceProfileMesh.cpp` is the single point where the profile's side plane becomes this frame, for the mesh `buildSurfaceProfileMesh` builds and the line `buildSurfaceProfileLocalLine` draws.

---

## Camera and view conventions

A camera pose is a camera-to-world `glm::mat4` in the GL convention above (column 0 right, column 1 up, column 2 backward, column 3 position).

- View matrix: `computeGLMCameraViewMatrix(poseXform)` in `CameraMath.cpp` builds the inverse rigid transform directly from the pose columns (adapted from `glm::lookAt`). `CameraComponent::getApertureViewMatrix` feeds it `getStageSpaceAperturePose`.

- Projection matrix: `computeOpenGLProjMatFromCameraIntrinsics` (`CameraMath.cpp`) converts a calibrated OpenCV camera matrix into a GL frustum by composing an NDC ortho matrix with the augmented intrinsic matrix (technique credited in-code to Gregson/Tabb/Simek). This is the single point where pixel-unit intrinsics become GL clip space. The principal point changes frame on the way through: OpenCV measures `cy` down from the image top, the NDC mapping puts y=0 at the viewport bottom, so that conversion uses `pixelHeight - cy`. `cx` needs no equivalent. The flip is invisible for a lens-calibrated camera, whose `cy` sits at the exact image center because calibration runs with `CALIB_FIX_PRINCIPAL_POINT`; it only shows up for a source that reports its own off-center principal point, where getting it wrong slides the whole CG overlay vertically.


## OpenCV camera space vs OpenGL camera space

OpenCV camera space is right handed with +Z forward and +Y down; OpenGL camera space is right handed with -Z forward and +Y up. The single conversion point for poses coming out of calibration is `convertOpenCVCameraRelativePoseToGLMMat` in `CameraMath.cpp`: it converts mm to meters, negates the Y and Z rows of the rotation/translation ("(x, y, z) -> (x, -y, -z)"), transposes into column-major GLM, and post-multiplies a 180-degree rotation about X. Its callers are `CalibrationPatternFinder.cpp` and `CalibrationPatternFinder_Aruco.cpp`, which compile in from MikanCommon, and `StencilAligner.cpp` in `src/Editor/Calibration`, which is how every solvePnP result (camera-to-pattern, camera-to-marker, camera-to-stencil) enters GL space.

The ML frame estimators cross the same boundary and have their own single point. Both ONNX models emit geometry in the OpenCV convention, and `MoGeInference::run` negates Y and Z once at its API boundary, so everything `MoGeInference::Result` exposes (points, normals) is already Mikan camera space with visible geometry at negative Z. Do not flip again downstream: the depth mesh generator, the OBJ writer, and the lighting fit all consume the converted values. Details in [depth-proxy-mesh.md](./depth-proxy-mesh.md).

## Spherical harmonic environments do not transform like vectors

A recovered lighting environment is a spherical function stored as 27 coefficients in the stage space of the capturing camera's stage, not a direction. Unreal's frame is a Y/Z swap away from Mikan's, and a swap is a handedness flip rather than a rotation, so the coefficients cannot be moved between the two frames at all. The consumer instead leaves them in Mikan space and evaluates the basis at the swapped direction. This is why `UMikanLightEnvironmentData::GetSHCoefficients` returns Mikan-space values while `GetKeyLightDirection` returns Unreal-space ones: a direction is a vector and converts directly, a spherical function does not. The editor's own probe sphere needs no swap for the same reason, but it must be drawn unrotated, since its shader treats object-space position as the world-space direction to evaluate along. See [scene-lighting.md](./scene-lighting.md).

## Rotation representations

- Runtime: `glm::quat` / `glm::dquat`. Wire/config: `MikanQuatf` / `MikanQuatd`; `MikanRotator3f` holds Euler angles for UI-facing rotation properties, converted via `MikanRotator3f_to_glm_quat` / `glm_quat_to_MikanRotator3f` (`MathTypeConversion.h`) and the Euler helpers in `MathGLM.h`.

- Rodrigues rotation vectors exist only at the OpenCV boundary: the `rvec` that `cv::solvePnP` or `cv::solvePnPGeneric` returns is converted to a `cv::Quatd` at once in `CameraMath.cpp` (`computeOpenCVCameraRelativePatternTransform`, `computeOpenCVCameraRelativeSquareMarkerTransform`). Nothing downstream stores rvecs.

## Intrinsics

`MikanMonoIntrinsics` (wire struct, populated by `computeMonoLensCameraCalibration` in `CameraMath.cpp`) carries `pixel_width`/`pixel_height`, `hfov`/`vfov` (degrees, from `cv::calibrationMatrixValues`), `znear`/`zfar`, a `distorted_camera_matrix` and an `undistorted_camera_matrix` (`MikanMatrix3d`), and `distortion_coefficients`.

- Camera matrices are in pixel units, OpenCV convention: `fx`, `fy` on the diagonal, principal point `(cx, cy)` in pixels from the image top-left (element accessors in `extractCameraIntrinsicMatrixParameters`). The undistorted matrix is `cv::getOptimalNewCameraMatrix` with alpha 0 (border cropped).

- `MikanMatrix3d` stores columns, not rows: `x`, `y`, `z` name the three column vectors and the digit is the row, so an OpenCV camera matrix lands as `x0 = fx`, `y1 = fy`, `z0 = cx`, `z1 = cy`. Populate one through `cv_mat33d_to_MikanMatrix3d` rather than by aggregate initialization, whose nine values read in declaration order and so transpose the matrix silently. A principal point written into `x2`/`y2` reads back as zero, which collapses `cv::remap` onto the image corner and leaves a nearly black undistorted frame.

- Distortion model: OpenCV rational model, 8 coefficients `(k1, k2, p1, p2, k3, k4, k5, k6)`. Calibration runs `cv::calibrateCamera` with `CALIB_RATIONAL_MODEL + CALIB_ZERO_TANGENT_DIST + CALIB_FIX_K3/K4/K5/K6 + CALIB_FIX_ASPECT_RATIO + CALIB_FIX_PRINCIPAL_POINT`, so k1 and k2 are the only distortion terms it estimates. It keeps the first 8 of OpenCV's 14 outputs, and stores them as a column vector (`cv_vec8_to_Mikan_distortion`; OpenCV's native row vector is transposed on the way in and back out via `Mikan_distortion_to_cv_vec8`).

- Pose solves against undistorted image points pass zeroed distortion coefficients to `cv::solvePnP` and `cv::solvePnPGeneric` (`computeOpenCVCameraRelativePatternTransform`, `computeOpenCVCameraRelativeSquareMarkerTransform`).

---

## Tracking spaces

- VR tracking space (SteamVR/OpenVR) is right handed, +Y up, meters, -Z forward: the same convention as Mikan world space. `vr_HmdMatrix34_to_glm_mat4` in `src/Plugins/MikanSteamVR/Private/MikanSteamVRMath.cpp` is therefore a pure row/column transpose with no axis flip.

- Stage space is the calibrated frame a `StageComponent` establishes: the frame every calibration flow solves in and every tracked pose lands in. World space is the editor's root frame. They are distinct, and `StageComponent::getWorldTransform()` is the conversion between them. A project with one stage at the identity transform makes the two coincide, which is a coincidence and not a rule.

- The VR-to-stage transform is stored per tracking volume: `VRTrackingVolumeComponent::getVRSpaceToStageSpace()` (`src/Editor/ECS/TrackingVolume/VRTrackingVolumeComponent.h`), set by the recenter flow (`AppStage_VRTrackingRecenter`). The single application point is `VRDevicePoseView::convertVRSpaceToPoseSpace` (`src/Editor/ECS/VRObject/VRDevicePoseView.cpp`), which both of the view's pose calls go through: a pose view built with `eVRDevicePoseSpace::MikanTrackingVolumePose` composes the raw device pose with `vrSpaceToStageSpace`. `VRTrackingSystemPose` returns it raw.

- VR tracking space is SteamVR's standing space. The recenter flow sets SteamVR's standing origin to the stage origin (`IVRDeviceManager::setTrackingOrigin`), so after a recenter VR tracking space is stage space up to what SteamVR cannot hold. SteamVR keeps a position and a heading, and its floor is level by its own measure of gravity, so the tilt of the solved stage origin against that floor is what stays in `vr_space_to_stage_space`. A volume recentered before this, or through a runtime that keeps no origin of its own, holds the whole transform there. Either way `convertVRSpaceToPoseSpace` applies it the same.

- A device pose exists only while the device is tracked. `IVRDevice::getDevicePose` returns false for a device that is disconnected, calibrating, or out of range, and `vr_TrackedDevicePose_isTracked` (`MikanSteamVRMath.cpp`) is the one place SteamVR's flags become that answer. `VRDevicePoseView::getPose` passes the refusal on, so calibration never samples an untracked device. `VRDevicePoseView::getPoseOrLastTracked` returns the last tracked pose in its place, which is what a tracked camera is placed by, so a camera stays where it was while its tracker is lost. The pose is held in VR tracking space, so a volume realigned in the meantime still applies. A view whose device has never been tracked has no pose, and a camera on one keeps its own transform.

- Times that pair tracking with video are seconds on the steady clock, from `getSteadyClockSeconds` (`SteadyClock.h` in `MikanCoreApp`). A pose set is stamped when it is read from the runtime, and a video frame when its device hands it over. `IVRDevice::getDevicePose` takes a delay in seconds that counts back from the newest pose set, not from the moment of the call, so every lookup within a tick reads the same pose, and it interpolates between the two sets on either side of that time (`TimedSampleHistory`, `VRDevicePose_interpolate`).

- Camera poses for VR-tracked cameras chain: VR puck pose (`TrackingMountComponent` -> `VRDeviceComponent`) composed with the calibrated puck-to-aperture offset stored in `CameraDefinition` (`CameraComponent::updateAperturePoseFromTrackingMount`). That offset comes from one of two solves ([calibration.md](./calibration.md)). The single-puck solve, `computeHandEyeCameraPuckToApertureXform` (`HandEyeMath.cpp`), works on aperture space poses as they are and adds no axis conversion. The two-puck solve, `computeCameraPuckToApertureXform` (`CameraMath.cpp`), also documents two physical-space quirks: the mat-puck offset measurement swaps Y and Z entering VR tracking space, and the calibration pattern is yawed 180 degrees relative to the mat puck's forward. `CameraComponent::getStageSpaceAperturePose` is that chain's result unless a frame-coupled source drives the camera, whose latest pose it answers with instead, and `getWorldSpaceAperturePose` composes it with the owner stage's world transform.

### Which aperture pose a caller wants

A stage-space view matrix applied to world-space model matrices is the failure this split exists to prevent, so each consumer picks deliberately:

- rendering takes world space: `getApertureViewMatrix` and `getApertureViewProjectionMatrix` are built on `getWorldSpaceAperturePose`, because every model matrix they multiply comes from `TransformComponent::getWorldTransform()`
- calibration solves take world space, since their results are stored with `setWorldTransform` (`StencilAligner`, `AnchorTriangulator`, `NaturalFeatureCloudBuilder`, `AppStage_DepthMeshCapture`)
- the recenter and camera-alignment stages take stage space, because they draw the stage origin at identity to verify the calibration they just solved
- `MikanCameraNewFrameEvent` and the scene lighting estimate take stage space, because a client anchors what it renders at the stage ([wire-protocol.md](./wire-protocol.md))

- Marker-based tracking volumes (`MarkerTrackingVolumeComponent`) anchor stage space to an ArUco origin marker (`TrackingVolumeDefinition::getOriginMarkerId`) instead of a VR-space offset.

- ARKit (iPhone streaming): `ARKitPosePacket` / `ARKitPoseInRTPPayload` (`src/Plugins/MikanARKitVideo/Private/ARKitWireProtocol.h`) carry a row-major `float[16]` camera-to-world transform plus per-frame `fx/fy/cx/cy`. The receiver conversion point is `ARKitVideoSourceComponent::notifyFrameBundleReceived` (`src/Editor/ECS/VideoSource/ARKitVideoSourceComponent.cpp`): a row-major to column-major transpose into `glm::mat4`, deliberately with no axis conversion; ARKit's camera convention (right handed, +Y up, -Z forward) is taken as already matching Mikan's. ARKit reports no distortion, so distorted and undistorted matrices are set equal. The pose is frame-coupled via `IFrameCoupledPoseProvider` rather than polled per tick like VR pucks. That same point is where the marker-solved ARKit-world-to-stage offset is applied, immediately after the transpose and nowhere else ([videosources.md](./videosources.md)).

- Recorded pose tracks (the `*.pose.json` tracks a capture carries for its movie and its marker image) store the same row-major camera-to-world layout in the same ARKit world space. `PoseTrack::readFrame` (`src/Editor/ECS/VideoSource/PoseTrack.cpp`) is their transpose point, again with no axis conversion, and `FileVideoSourceComponent::publishPoseForFrame` is the one place the source's world-to-stage offset is applied to a recorded pose. A take recorder shot's camera track is editor world space rather than ARKit world, and the same point brings it back to stage space by the inverse of the `stage_to_world` the shot recorded, with the offset left at identity ([shot-export.md](./shot-export.md)). The occlusion mesh fusion works in OpenCV camera axes over the same ARKit world, and `OcclusionMeshBuilder::toOpenCvCameraToWorld` (`src/Editor/Reconstruction/OcclusionMeshBuilder.cpp`) is its one conversion point, a half turn about the camera's X applied on the camera side of each recorded pose; the mesh it produces stays in ARKit world and is placed through the same offset ([occlusion-mesh.md](./occlusion-mesh.md)).
- glTF stores texture coordinates with V down and the renderer samples them V up. `GltfModelImporter` flips V once on import and `GlbMeshWriter` flips it once on export; nothing else touches it.

---

## Images, textures, and the Y flip

- Video frames flow through the editor as BGR `cv::Mat` buffers with OpenCV's top-left origin (row 0 is the top of the image). `VideoFrameDistortionView::copyOpenCVMatIntoGLTexture` (`src/Editor/Calibration/VideoFrameDistortionView.cpp`) uploads the bytes in row order via `IMkTexture::copyBufferIntoTexture`, so cv row 0 lands at GL texture coordinate v=0.

- GL samples with a bottom-left UV origin, so displaying a cv-ordered texture upright requires a V flip somewhere. Mikan does it in mesh texcoords, chosen per call site: `createFullscreenQuadMesh(ownerContext, vFlipped, ...)` (`src/Libraries/MikanRenderer/Private/GlTriangulatedMesh.cpp`) builds either a flipped or unflipped fullscreen quad, and each app stage picks (calibration stages pass `false`, `AppStage_TextureSourceSettings` passes `true`). There is no single global flip point.

- Every source texture reaches its view with image row 0 at v=0, whatever produced it: `copyOpenCVMatIntoGLTexture` for a CPU frame, and `ARKitVideoSourceComponent::processDirectVideoFrame`, which converts NV12 to RGBA through an unflipped quad, for a GPU-direct one. See [videosources.md](./videosources.md). A view in BGR display mode shows a frame with no processing, so it shows a GPU-direct source's converted texture itself, as the calibration views do, and only the undistorted mode sends one through the compositor's pass below.

- The compositor's video texture is not a source texture. `GLVideoFrameProcessor` writes it through the view's v-flipped quad, so it holds image row 0 at v=1, and a video layer draws it with `vertical_flip` on. A GPU-direct frame takes the same pass in compositor mode, so a graph never depends on the source or the decode tier.

- Reading a texture back to the CPU goes through `OutputFrameReadback` (`src/Editor/ECS/Output/OutputFrameReadback.h`), whose `bVFlipped` argument is the conversion point. The take recorder reads the compositor's video texture through the flipped quad, which lands image row 0 in the framebuffer's bottom row, the row that reads back first. The RTP output reads the composited texture through the unflipped quad, since the composite already reads back top row first.

- Render-to-texture paths can instead flip in projection: `CameraComponent::getApertureProjectionMatrix(outProj, bVerticalFlip)` pre-multiplies `glm::scale(vec3(1, -1, 1))` "to account for OpenGL's inverted Y-axis"; the compositor's `ColorTextureSourceNode` exposes a `vertical_flip` option.

- Geometry drawn into the compositor's working framebuffer takes that flip. The video layers reach that buffer through a v-flipped fullscreen quad, so its rows run opposite to GL's default, and 3d geometry projected the usual way lands mirrored top to bottom against the video. `DrawShapesNode` and `DepthMaskNode` therefore ask for the flipped aperture projection. `DrawLayerNode`'s stencil mask rendering still asks for the unflipped one and is believed to have the same mirroring, unverified because no graph in the project connects a stencil.

- Horizontal mirroring for mirrored sources is separate: `VideoFrameDistortionView::writeVideoFrame` applies `cv::flip(mat, +1)` when the source definition's mirrored flag is set.

- Pixel-to-ray conversion flips image Y once: `computeCameraRayAtPixel` (`CameraMath.cpp`) computes `local_y = (principal_point_y - imagePoint.y) / fy` because image +Y is down while camera-space +Y is up.

## Window units and pixels

A window's size, a mouse position, an ImGui coordinate, and a viewport rectangle are in window units. A framebuffer's size and every rectangle OpenGL takes are in pixels. The two are the same on Windows and Linux. On a Retina display a window unit covers two pixels in each direction, and `IMkWindowContext::getPixelScale` is the factor.

- Window units become pixels in one place, `mkStateSetWindowViewport`, which every viewport on the back buffer of one of the editor's windows goes through. `mkStateSetViewport` is for a frame buffer object and takes its pixels. A viewport is told the rectangle it asked for in either case, so the 2D line and text overlays lay out in the units their viewport is in.

- Two readers of a back buffer convert for themselves: the window capture behind `screenshot window`, and `IMkFrameBuffer::copyDepthFromBoundFrameBuffer` when the bound framebuffer is a window's.

- A shader uniform compared against `gl_FragCoord` takes pixels.

- The Scene and Compositor Output panels render into frame buffers sized in window units, which the panel draws scaled up.

- A window is created at its size in window units, so `getPrimaryDisplayContentScale` is 1 on macOS, where the system does the scaling.

- A texture source's resolution is in pixels of its own, whatever the display.
