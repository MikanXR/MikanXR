// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once
#include "MonoLensHandEyeCalibrator.h"

// Test double: injects the puck pose, the view of the pattern, and the clock directly,
// bypassing CameraComponent / VRDevicePoseView / the pattern finder.
class TestMonoLensHandEyeCalibrator : public MonoLensHandEyeCalibrator
{
public:
	TestMonoLensHandEyeCalibrator(const MikanMonoIntrinsics& cameraIntrinsics, int desiredSampleCount)
		: MonoLensHandEyeCalibrator(cameraIntrinsics, desiredSampleCount)
	{
	}

	void setView(const HandEyeSample& view) { m_view= view; }
	void setPatternVisible(bool bVisible) { m_bPatternVisible= bVisible; }
	void setTimeSeconds(double timeSeconds) { m_timeSeconds= timeSeconds; }

protected:
	bool fetchCameraPuckVRSpacePose(glm::dmat4& outPose) const override
	{
		outPose= m_view.cameraPuckXform_VRSpace;
		return true;
	}
	bool fetchPatternView(HandEyeSample& outSample) const override
	{
		if (!m_bPatternVisible)
			return false;

		outSample.apertureToPatternXform= m_view.apertureToPatternXform;
		outSample.imagePoints= m_view.imagePoints;
		outSample.patternPoints= m_view.patternPoints;
		return true;
	}
	double fetchTimeSeconds() const override { return m_timeSeconds; }

private:
	HandEyeSample m_view;
	bool m_bPatternVisible= true;
	double m_timeSeconds= 0.0;
};
