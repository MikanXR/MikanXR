<!--
SPDX-AI-Disclosure: ai-generated
SPDX-AI-Provider: Anthropic
-->

# Calibration

The calibration subsystem in `src/Editor/Calibration`, built on OpenCV, plus the `src/Editor/AppStages` UI flows that drive it. Covers lens intrinsics, camera-to-tracker alignment, marker-based camera and stage alignment, and the triangulation/alignment tools for anchors and stencils. See [videosources.md](./videosources.md) for the video frame pipeline these flows consume, [conventions.md](./conventions.md) for coordinate conventions, and [objects.md](./objects.md) for the components that store the results.

Two further consumers of a calibrated frame share this directory but not this doc, because their math is inference rather than geometry: `SceneLightingEstimator` with `MarigoldInference` ([scene-lighting.md](./scene-lighting.md)) and `DepthMeshGenerator` with `MoGeInference` ([depth-proxy-mesh.md](./depth-proxy-mesh.md)). They live here because both start from an undistorted frame plus its calibrated intrinsics, and one of them reuses the ArUco detection below.

---

## Shared infrastructure

- `VideoFrameDistortionView` (`src/Editor/Calibration/VideoFrameDistortionView.h`) supplies frames. Calibration flows create it in `eVideoFrameProcessorMode::CALIBRATION`, which runs `CVVideoFrameProcessor` (CPU `cv::remap` undistortion plus grayscale buffers for pattern detection); the compositor uses `COMPOSITOR` mode with `GLVideoFrameProcessor` (GPU shader undistortion). `applyMonoCameraIntrinsics()` rebuilds the distortion maps via `cv::initUndistortRectifyMap`.

- `CalibrationPatternFinder` is the pattern-detection base class with three subclasses: `CalibrationPatternFinder_Chessboard` (`cv::findChessboardCorners` + `cv::cornerSubPix`), `CalibrationPatternFinder_Charuco` (`cv::aruco::CharucoDetector` with `CORNER_REFINE_SUBPIX`), and `CalibrationPatternFinder_Aruco` (`cv::aruco::ArucoDetector` against a predefined dictionary). The four compile in from MikanCommon and are shared with MikanTrack. A finder holds no editor types: it is built from a frame size, handed a grayscale frame and a lens, and draws nothing. No editor flow builds the chessboard finder. The intrinsics and alignment calibrators build the ChArUco finder.

- `VideoFramePatternFinder` (`src/Editor/Calibration`) is a finder at work on a `VideoFrameDistortionView`, and is what the calibrators and stages hold. Before each search it hands the finder the view's grayscale frame, undistorted unless the view has that turned off, and before each pose estimate the video source's mono intrinsics. It draws what the finder found over the view (`renderCalibrationPattern2D`, `renderSolvePnPPattern3D`), and its static builders hold the project lookups. Pattern parameters (charuco rows/cols, square and marker lengths in mm, dictionary) come from `MarkerObjectSystemDefinition` (`src/Editor/ECS/Marker/MarkerObjectSystem.cpp`) and persist in the project file, and a marker's id and length come from its `MarkerDefinition`. A finder wrapped with no view is handed nothing and draws nothing, which is how the tests wrap `TestCalibrationPatternFinder`.

- A ChArUco finder accepts a frame only when it holds every corner of the board, unless `acceptPartialBoards()` lowers that to a third of them. A board seen in part also has to reach across half of its corner rows and half of its corner columns (`isCharucoCornerSetUsable`), so corners bunched in one patch are refused. Each found corner carries its id, and `estimateNewCalibrationPatternPose()` pairs it with its own model point through `selectCalibrationGeometryPoints()` (`CameraMath.h`). Lens calibration and the two-puck alignment keep the all-corners rule. The single-puck alignment and the delay measurement accept partial boards, because views from varied angles and frames taken in motion rarely show every corner: on a 720p webcam a board of 70 corners gave 63 close up and 35 at an angle.

- `estimateNewCalibrationPatternPose()` on the base finder resolves a camera-to-pattern transform through `CameraMath.cpp`, which compiles in from MikanCommon and is shared with MikanTrack: `computeOpenCVCameraRelativePatternTransform()` wraps `cv::solvePnP` on undistorted image points. `CalibrationPatternFinder_Aruco` overrides the estimate with `computeOpenCVCameraRelativeSquareMarkerTransform()`, OpenCV's square-marker IPPE solve through `cv::solvePnPGeneric`, and refuses a marker whose second candidate pose fits its corners within twice the first's reprojection error, since a planar square seen near head on leaves its tilt a guess. Against the general 4-point AP3P solve it replaced, the IPPE solve held a 0.21 m phone shot's normal within 0.6 degrees of the table where AP3P was 1.7 degrees off; `computeMonoLensCameraCalibration()` wraps `cv::initCameraMatrix2D` + `cv::calibrateCamera`; `computeOpenGLProjMatFromCameraIntrinsics()` turns intrinsics into a GL projection matrix.

- 2D/3D overlay drawing helpers live in `CalibrationRenderHelpers.cpp`.

---

## Mono lens intrinsics

`AppStage_MonoLensCalibration` drives `MonoLensDistortionCalibrator`, which compiles in from MikanCommon and is shared with MikanTrack. The stage builds it from the view's frame size and the ChArUco board the project's marker settings describe, and hands each frame's index, arrival time and raw grayscale buffer to `update()`. A `VideoFrameDistortionView` in calibration mode fills its grayscale buffers for every frame, whatever its display mode shows, since the calibrators search them. Capture is automatic, and nothing in the stage takes a sample by hand:

- A board is captured once it is held still: its corners moved no more than 3 pixels on average against the detection 0.09 seconds earlier.

- A captured board has to move 10 pixels on average before it is captured again.

- 4 of the 12 captures must be tilted, since focal length is only observable from perspective. A board counts as tilted when its opposite outer edges differ in length by a tenth or more. Once the 8 flat captures are in, a flat board is refused and the panel asks for a tilted one.

- The solve drops any view whose corners do not fit the rest (`computeMonoLensCameraCalibrationWithoutOutliers`). When it does, the stage goes back to capturing for the replacements and solves again.

The stage draws the board in view through a `VideoFramePatternFinder` that borrows the calibrator's finder, and outlines the boards captured so far from `getCapturedBoundingQuads()`. Its remote control commands are `get_state` and `get_samples_needed`, and it sends `menu_state_changed`.

`computeCameraCalibration()` runs the solve on a worker thread. `computeMonoLensCameraCalibration()` pairs each captured corner with its board point by id and runs `cv::calibrateCamera` with `CALIB_FIX_ASPECT_RATIO + CALIB_FIX_PRINCIPAL_POINT + CALIB_ZERO_TANGENT_DIST + CALIB_RATIONAL_MODEL + CALIB_FIX_K3 + CALIB_FIX_K4 + CALIB_FIX_K5 + CALIB_FIX_K6`, so only the k1 and k2 radial terms are optimized and the tangential terms stay zero. k6 is held because a free k6 fits the captured corners to sub-pixel error while going wild outside them. It derives the undistorted camera matrix with `cv::getOptimalNewCameraMatrix`, and fails the calibration when the result is not a plausible lens: a horizontal field of view outside 20 to 160 degrees, or an undistorted focal length outside 0.2 to 5 times the distorted one. An error OpenCV throws during the solve also fails it. The result is a `MikanMonoIntrinsics` plus reprojection error; the stage applies it with `VideoSourceComponent::setCameraIntrinsics()`, which stores it on `VideoSourceDefinition` and persists it in the project `*.mikanproj` config. The stage also feeds it back to the live view via `VideoFrameDistortionView::applyMonoCameraIntrinsics()` for immediate undistortion preview.

---

## Camera-to-tracker alignment (aperture offset)

`AppStage_AlignmentCalibration` solves the fixed transform from the camera rig's VR tracking puck (`TrackingMountComponent`) to the lens ("aperture"), by one of two methods behind `ITrackerPoseCalibrator`. The VR volume picks the method: with a ChArUco mat mount assigned the stage runs the two-puck solve, and with none it runs the single-puck solve. Either way the result is written to `CameraDefinition::setAperturePoseOffset()` and persists with the camera component, and `CameraComponent::updateAperturePoseFromTrackingMount()` composes it onto the live puck pose every tick thereafter.

Both methods rest on one relation between four transforms. For a view of the board, `cameraPuckXform_VRSpace * cameraPuckToApertureXform * apertureToPatternXform = patternXform_VRSpace`. The puck pose is tracked, the pattern's pose in aperture space comes from `computeOpenCVCameraRelativePatternTransform()` (`cv::solvePnP`), and the offset is the unknown. The methods differ in how they learn where the board is.

### Two-puck solve

`MonoLensTrackerPoseCalibrator`: a second "mat" puck sits at a known millimeter offset from the printed board, which places the board in VR space. Each sample reads both puck poses through `VRDevicePoseView`s and calls `computeCameraPuckToApertureXform()` (`CameraMath.h`), which gives the offset in closed form from that one view. Twelve samples are averaged (`computeCameraPuckToApertureOffset`, quaternion/vector averaging with `cv::Quatd`). The rig does not need to move, so this is the method for a camera that cannot rotate. Its accuracy is bounded by the hand-measured mat offset and by the second tracker.

### Single-puck solve

`MonoLensHandEyeCalibrator`: the board stays still at a pose nobody measures, and the rig is moved through varied poses. The board's pose in VR space becomes a second unknown, solved together with the offset by `computeHandEyeCameraPuckToApertureXform()` (`src/Editor/Math/HandEyeMath.h`):

- `cv::calibrateHandEye` (Park) gives the offset in closed form from the relative motions between views. The relation holds for any consistent labeling of the camera's axes, so the aperture space poses go in as the finder returns them, with no axis conversion.

- The board pose is seeded as the average of what each view implies under that offset.

- `cv::LMSolver` then refines both transforms together, twelve parameters, minimizing the pixel distance between every detected corner and its projection under the predicted pose. The projection is a pinhole through the undistorted camera matrix, checked against `cv::projectPoints` by the tests.

- A view whose error exceeds three times the median, and at least one pixel, is dropped and the fit runs once more. This is what catches a board bumped during capture.

The offset is only solvable when the rig has rotated about at least two non-parallel axes. Pure translation leaves the offset's translation unsolvable, and rotation about one axis leaves the translation along that axis unsolvable. `computeHandEyeRotationCoverageDegrees()` measures this as the root mean square rotation between views about their second strongest axis, and the solve is refused below 15 degrees. A pan head with a wide pan and no tilt scores zero.

Capture is automatic. A view is recorded when the board is found, in whole or in part, the puck has rested within 2 mm and 0.2 degrees for half a second, and its orientation differs from every recorded view by at least 10 degrees. Capture ends at 15 views once the coverage passes, and continues past 15 until it does. Recording only at rest is what makes the views insensitive to the delay between video and tracking. The panel shows the view count, the coverage, and what the capture is waiting on, and after the solve the reprojection error, with a warning above 0.4 percent of the frame width.

Against synthetic views with tracker noise of 1 mm and 0.1 degrees and a third of a pixel on each corner, 15 views that all look at the board's center recover the offset to a median of 2.5 mm and 0.24 degrees over 200 draws of the noise, with a worst draw of 10.6 mm and 1.0 degrees. The error collects along one direction: swinging the aperture about the point every view looks at barely moves the corners in the image, so a rotation error and the translation that keeps the board centered go together. Views that put the board off center and at varied distances constrain that swing.

Offline tests for both methods run in the editor unit tests: `Calibration/Test/TrackerPoseCalibratorTests.cpp` and `Calibration/Test/HandEyeCalibrationTests.cpp`.

### Video-to-tracker delay

A video frame shows the rig where it was some time ago, since capture, transport, and decode all take time, while a tracker pose is nearly current. `CameraDefinition::getTrackingDelaySeconds()` is that lag, and a tracked camera is posed from where its mount was that long before the newest tracking sample ([videosources.md](./videosources.md)). The stage's camera settings carry a millisecond slider for setting it by eye and a Measure button that runs `TrackerDelayCalibrator`.

The measurement rests on one fact: the speed at which the rig turns is the same whether it is read from the puck or from the pattern's pose in the video, whatever the offset between puck and aperture and wherever the board sits. So it needs no alignment and works under either alignment method. The operator pans and tilts the rig for ten seconds with the still board in view, and `computeSignalDelaySeconds()` (`src/Editor/Math/TemporalAlignmentMath.h`) finds the delay:

- Each signal becomes angular speed, the angle between consecutive rotations over the time between them (`computeAngularSpeedSignal`). The video's rotations are stamped with the time each frame arrived, and the tracker's with the time each pose set was read, on the same clock.

- Both are resampled onto one 240 Hz grid and compared by normalized cross-correlation over delays of plus or minus half a second. The peak, refined by a parabola through its neighbors, is the delay.

- A stretch with the board out of view for more than 0.15 s breaks the video signal, and only its longest unbroken stretch is used.

The measurement is refused when the comparable stretch is under three seconds, when the turning speed varies by less than 5 degrees per second, when the best correlation is under 0.8, or when a second peak comes within 90 percent of the best one. The last is what a metronome-steady swing produces, where one swing lines up with the next, so the prompt asks for an uneven pace.

Against synthetic signals, a 90 Hz tracker with 0.03 degrees of noise and 30 Hz video with 0.1 degrees, delays of 0, 85, and 210 ms are recovered within half a millisecond. Tests are in `Calibration/Test/TrackerDelayTests.cpp`.

The single-puck solve does not depend on the delay, because its views are taken at rest. The two-puck solve reads both pucks through the delayed pose view while nothing moves, so it does not either.

---

## Marker-based camera and stage alignment

Three flows share `ArucoMarkerPoseSampler`, which detects a single ArUco marker (`CalibrationPatternFinder_Aruco` in a `VideoFramePatternFinder`), computes the aperture-relative marker transform each frame through the square-marker solve above, and averages a desired sample count:

- `AppStage_AlignCameraByOriginMarker`: for a camera viewing the stage's designated origin marker (`VRTrackingVolumeDefinition::getOriginMarkerId()`). For a fixed camera the averaged marker pose is inverted into a stage-space aperture pose and applied with `CameraComponent::setRelativeTransform()`. For a frame-coupled source (an ARKit phone, or a recorded take with a pose track) each sample is converted into a world-to-stage offset using that frame's own pose and the average is stored through `IFrameCoupledPoseProvider::setPoseOffset()` instead, see [videosources.md](./videosources.md). That conversion and the averaging live in `FrameCoupledAlignment` (`src/Editor/Calibration/FrameCoupledAlignment.h`), shared with `ARKitMarkerAutoAligner`, which runs the same solve without the stage while the phone's stream prompt polls for it. A source that offers no pose, such as a recording without a track, takes the fixed camera path. A file source with a marker reference recording is switched to it for the stage's lifetime through `IAlignmentReferenceSource`. A trackcamera take with a marker shot does not need the stage: `FileVideoSourceSystem` solves the same offset from the shot when the take opens without an alignment for its session, and the stage overrides that result when run. Either way the offset is then snapped onto the take's time-averaged table height from its depth, see [videosources.md](./videosources.md).

- `AppStage_AlignCameraByUtilityMarker`: same mechanic against an explicit utility `MarkerDefinition`, additionally using a second, already-aligned source camera; the target camera's stage-space aperture transform is set from the shared marker observation.

- `AppStage_VRTrackingRecenter`: pairs `ArucoMarkerPoseSampler` with `VRDevicePoseSampler` (which averages a VR puck pose over the same frames). Given the averaged marker pose in aperture space, the puck pose in VR space, and the calibrated aperture offset, it computes the VR-tracking-space to stage-space transform and stores it with `VRTrackingVolumeComponent::setVRSpaceToStageSpace()`, recentering all VR devices onto the stage origin marker. The result goes to the tracking runtime first (`VRObjectSystem::setTrackingOrigin`), with the footprint of the stage's bounds as the play area, or a 2 m square when the stage has none. The runtime takes the stage origin as its own and the volume stores the remainder. SteamVR keeps the origin in its room setup, which is shared by every project on the machine, so a recenter in one project moves the origin under another.

A fourth flow builds its marker finders with `VideoFramePatternFinder::createForMarker` rather than through the sampler. `AppStage_DepthMeshCapture` searches its captured frame for every marker in the project, and a found marker's four solvePnP corner depths are the ground truth that corrects the depth model's metric scale. The correction persists on the camera, because the error is a property of the lens rather than of the frame. See [depth-proxy-mesh.md](./depth-proxy-mesh.md).

---

## Point tools: anchors, stencils

- `AppStage_AnchorTriangulation` / `AnchorTriangulator`: the user clicks the same physical point from two tracked camera poses; `computeCameraRayAtPixel()` builds a stage-space ray per click and the triangulated point is the ray intersection. Three triangulated points (origin, +X, +Y by convention) define the anchor transform, applied via the anchor component/definition `setWorldTransform`/`setRelativeTransform`.

- `AppStage_StencilAlignment` / `StencilAligner` / `StencilPoseSolver`: places a `ModelStencilComponent` on the real object it was modeled from, from one held video frame. See [Stencil alignment](#stencil-alignment).

- `AppStage_PointCloudAlignment`: model-to-video alignment without manual correspondences. `NaturalFeatureCloudBuilder` tracks natural features across frames from a tracked camera (`cv::goodFeaturesToTrack` + `cv::calcOpticalFlowPyrLK`), triangulating a stage-space feature cloud with reprojection-error and parallax stats. `ModelPointCloudAligner` then runs trimmed-correspondence ICP (SVD-based rigid fit via `cv::SVD::compute`, optional uniform scale, voxel downsampling, optional dominant-plane removal) to produce an `IcpResult` whose `modelWorldTransform` is applied to the `ModelStencilComponent`.

All of these persist through the component definitions into the project `*.mikanproj` file; none write separate calibration files.

### Stencil alignment

Beginning holds the video frame and takes the camera's undistorted intrinsics and world pose for it, so every mark belongs to one picture. The stencil does not move until the result is applied. `StencilPoseSolver` (`src/Editor/Calibration/StencilPoseSolver.h`) holds the math and needs neither GL nor components. It solves a rigid pose, so `StencilAligner` scales the model's vertices by the stencil's scale first and puts the scale back on the result.

The pose comes from either or both of two kinds of marks:

- Points: clicked pixels paired with clicked model vertices, as many as wanted. Every pair pulls on the solve and reports its own error in pixels. A pair more than 3 pixels off pulls with a constant force, so a bad click shows as the largest error instead of spreading over the others. The starts come from `cv::solvePnPGeneric` with `SOLVEPNP_SQPNP`, and the fit is Levenberg-Marquardt over all pairs.

- Outline: open lines traced along the object's edges in the picture. The refine starts from the pose the points gave, or the stencil's present pose, and has to start close. It matches each traced sample to the nearest model edge that runs the same way, moves the model, and repeats with a shrinking reach. It also starts from a few poses nearby, since two edges side by side can be mistaken for each other. One more start only looks close by, so a good pose is not pulled away by a line that fits no edge. Trace crisp edges and leave out soft fabric seams, which the model rarely has in the same place. Clicked pairs stay in the fit.

The model edges are the silhouette and the creases over 30 degrees, less those the model itself hides (`DepthRasterizer`). A noisy scanned mesh has creases everywhere, so the outline suits modeled objects.

Keeping the tilt solves only the position and the turn about the world's up axis, and leaves the stencil's present tilt exactly as it is. It is on at the start when one of the stencil's axes points straight up. Two pairs are enough then, against four.

Each solve reports how far one pixel of error could move the model in its least constrained direction. When that passes half the model's radius the solve is refused as undetermined, which is what a single straight line or points along one line give. Depth is the weakest direction for a small object far from the camera.

---

## Distortion model and downstream use

Intrinsics are stored as `MikanMonoIntrinsics` (see [videosources.md](./videosources.md) and `src/Libraries/MikanClientAPI/Public/MikanVideoSourceTypes.h`): an 8-coefficient OpenCV rational distortion model (`k1..k6` radial numerator/denominator, `p1`/`p2` tangential) plus separate distorted and undistorted 3x3 camera matrices; hfov/vfov are derived from the undistorted matrix. Stereo intrinsics (`MikanStereoIntrinsics`, rectification/essential/fundamental matrices, `computeOpenCVCameraRectification`) are defined and plumbed through `VideoFrameSection` left/right handling, but no stereo calibration AppStage exists (unverified/incomplete).

Results feed rendering in two ways. For image correction, `VideoFrameDistortionView` bakes the model into X/Y remap maps (`cv::initUndistortRectifyMap`) consumed either by `cv::remap` on the CPU or as a distortion-map texture by `GLVideoFrameProcessor::computeUndistortion` on the GPU. For geometry, `VideoSourceComponent::recomputeCameraProjectionMatrix()` and `CameraComponent::getApertureProjectionMatrix()` build the GL projection from the undistorted camera matrix via `computeOpenGLProjMatFromCameraIntrinsics()`, which is what the compositor and client `MikanCameraNewFrameEvent` consumers see. Coordinate-space conventions (OpenCV camera space vs GL, stage space, VR tracking space) are documented in [conventions.md](./conventions.md).
