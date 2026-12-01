#pragma once

#include "MikanMathTypes.h"

#include "glm/ext/matrix_float4x4.hpp"

// Solves the offset from a camera's tracking puck to its aperture from views of a
// calibration pattern. The alignment stage drives one of these a frame at a time.
class ITrackerPoseCalibrator
{
public:
	virtual ~ITrackerPoseCalibrator()= default;

	virtual class CalibrationPatternFinder* getPatternFinder() const= 0;

	virtual bool hasFinishedSampling() const= 0;
	virtual float getCalibrationProgress() const= 0;
	virtual void resetCalibrationState()= 0;

	// Reads the tracking devices and looks for the pattern in the latest video frame.
	// False when either is unavailable this frame.
	virtual bool computeCalibrationSample()= 0;
	virtual bool hasValidCalibrationSample() const= 0;
	// Keeps the last computed sample, if the calibrator wants it
	virtual void recordCalibrationSample()= 0;

	// The calibrator's current estimate of the offset, false while it has none
	virtual bool getLastCameraPuckToApertureXform(glm::mat4& outCameraPuckToApertureXform) const= 0;
	// The offset solved from the recorded samples
	virtual bool computeCameraPuckToApertureOffset(MikanQuatd& outRotationOffset,
												   MikanVector3d& outTranslationOffset)= 0;

	virtual void renderApertureSpaceCalibrationState()= 0;
	virtual void renderVRSpaceCalibrationState()= 0;
};
