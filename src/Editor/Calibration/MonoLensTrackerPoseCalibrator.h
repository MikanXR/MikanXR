// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include "ComponentFwd.h"
#include "ITrackerPoseCalibrator.h"
#include "MikanMathTypes.h"
#include "ObjectSystemConfigFwd.h"

#include "glm/ext/quaternion_double.hpp"
#include "glm/ext/vector_double3.hpp"
#include "glm/ext/matrix_double4x4.hpp"

// Solves the camera puck to aperture offset with a second "mat" puck that sits at a
// measured offset from the pattern, which places the pattern in VR tracking space
class MonoLensTrackerPoseCalibrator : public ITrackerPoseCalibrator
{
public:
	MonoLensTrackerPoseCalibrator(CameraComponentPtr cameraComponent, VRDevicePoseViewPtr cameraPuckPoseView,
								  VRDevicePoseViewPtr matTrackingPuckView,
								  class VideoFrameDistortionView* distortionView, int desiredSampleCount);
	virtual ~MonoLensTrackerPoseCalibrator();

	inline class VideoFramePatternFinder* getPatternFinder() const { return m_patternFinder; }

	bool getLastCameraPuckToApertureResults(CameraPuckToApertureResults& outResults) const;

	// -- ITrackerPoseCalibrator ----
	bool hasFinishedSampling() const override;
	float getCalibrationProgress() const override;
	void resetCalibrationState() override;
	bool computeCalibrationSample() override;
	bool hasValidCalibrationSample() const override;
	void recordCalibrationSample() override;
	bool getLastCameraPuckToApertureXform(glm::mat4& outCameraToCameraPuckXform) const override;
	// The average of the offsets every recorded sample gave
	bool computeCameraPuckToApertureOffset(MikanQuatd& outRotationOffset, MikanVector3d& outTranslationOffset) override;
	void renderApertureSpaceCalibrationState() override;
	void renderVRSpaceCalibrationState() override;

protected:
	// Protected constructor for test subclasses (bypasses CameraComponent + VideoFrameDistortionView)
	MonoLensTrackerPoseCalibrator(class CalibrationPatternFinder* patternFinder,
								  const struct MikanMonoIntrinsics& cameraIntrinsics, int desiredSampleCount);

	// Overridable input accessors — test subclasses return stored test values
	virtual bool fetchCameraPuckVRSpacePose(glm::dmat4& outPose) const;
	virtual bool fetchMatPuckVRSpacePose(glm::dmat4& outPose) const;
	virtual glm::dvec3 fetchMatPuckOffsetMM() const;

	float frameWidth;
	float frameHeight;

	// Internal Calibration State
	struct MonoLensTrackerCalibrationState* m_calibrationState;

	// Tracking used for calibration
	CameraComponentPtr m_cameraComponent;
	VRDevicePoseViewPtr m_cameraPuckPose_VRSystemSpace;
	VRDevicePoseViewPtr m_matPuckPose_VRSystemSpace;

	// Video buffer state
	class VideoFrameDistortionView* m_distortionView;

	// Calibration pattern being used
	class VideoFramePatternFinder* m_patternFinder;
};