// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "HandEyeMath.h"
#include "ITrackerPoseCalibrator.h"
#include "MikanMathTypes.h"
#include "ObjectSystemConfigFwd.h"
#include "VRDevicePoseView.h"

#include "glm/ext/matrix_double4x4.hpp"

// What the capture is waiting on, for the operator
enum class eHandEyeCaptureHint : int
{
	patternNotVisible,
	holdStill,
	moveToNewAngle,
	rotateAboutAnotherAxis,
	captured,
};

// Solves the camera puck to aperture offset with the camera puck alone. The pattern
// stays where it is, unmeasured, while the rig is moved through varied poses. A view
// is recorded each time the rig comes to rest at an orientation not yet sampled, and
// resting is what makes the samples insensitive to the delay between video and tracking.
class MonoLensHandEyeCalibrator : public ITrackerPoseCalibrator
{
public:
	// The puck holds still while it stays within these bounds of where it came to rest
	static constexpr double k_stillnessMaxTranslation= 0.002; // meters
	static constexpr double k_stillnessMaxRotationDegrees= 0.2;
	static constexpr double k_stillnessDurationSeconds= 0.5;
	// A new sample's puck orientation differs from every recorded one by at least this
	static constexpr double k_minSampleRotationDegrees= 10.0;

	MonoLensHandEyeCalibrator(CameraComponentPtr cameraComponent, VRDevicePoseViewPtr cameraPuckPoseView,
							  class VideoFrameDistortionView* distortionView, int desiredSampleCount);
	virtual ~MonoLensHandEyeCalibrator();

	class VideoFramePatternFinder* getPatternFinder() const { return m_patternFinder; }

	int getCapturedSampleCount() const;
	int getDesiredSampleCount() const;
	// Rotation coverage of the recorded samples as a fraction of what a solve needs, clamped to 1
	float getRotationCoverageFraction() const;
	eHandEyeCaptureHint getCaptureHint() const;
	// The width in pixels of the frames the reprojection error is measured in
	int getFrameWidth() const;
	// Corners of the board found in the last frame, and how many the board has
	int getDetectedCornerCount() const;
	int getBoardCornerCount() const;
	// The last solve, valid or not
	const HandEyeSolveResults& getSolveResults() const;

	// -- ITrackerPoseCalibrator ----
	bool hasFinishedSampling() const override;
	float getCalibrationProgress() const override;
	void resetCalibrationState() override;
	bool computeCalibrationSample() override;
	bool hasValidCalibrationSample() const override;
	void recordCalibrationSample() override;
	bool getLastCameraPuckToApertureXform(glm::mat4& outCameraPuckToApertureXform) const override;
	bool computeCameraPuckToApertureOffset(MikanQuatd& outRotationOffset, MikanVector3d& outTranslationOffset) override;
	void renderApertureSpaceCalibrationState() override;
	void renderVRSpaceCalibrationState() override;

protected:
	// Constructor for test subclasses, which supply every input through the accessors below
	MonoLensHandEyeCalibrator(const struct MikanMonoIntrinsics& cameraIntrinsics, int desiredSampleCount);

	// Overridable input accessors
	virtual bool fetchCameraPuckVRSpacePose(glm::dmat4& outPose) const;
	// The pattern's pose in aperture space with its matched image and pattern points
	virtual bool fetchPatternView(HandEyeSample& outSample) const;
	virtual double fetchTimeSeconds() const;

private:
	// Internal Calibration State
	struct MonoLensHandEyeCalibrationState* m_calibrationState;

	// Tracking used for calibration
	CameraComponentPtr m_cameraComponent;
	VRDevicePoseViewPtr m_cameraPuckPose_VRSystemSpace;

	// Video buffer state
	class VideoFrameDistortionView* m_distortionView= nullptr;

	// Calibration pattern being used
	class VideoFramePatternFinder* m_patternFinder= nullptr;
};
