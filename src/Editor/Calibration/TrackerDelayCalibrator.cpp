#include "TrackerDelayCalibrator.h"
#include "CalibrationPatternFinder.h"
#include "CameraComponent.h"
#include "MathTypeConversion.h"
#include "VideoFrameDistortionView.h"
#include "VRDeviceComponent.h"
#include "VRDeviceMath.h"

#include "glm/gtc/quaternion.hpp"

#include <algorithm>

TrackerDelayCalibrator::TrackerDelayCalibrator(CameraComponentPtr cameraComponent,
											   VRDevicePoseViewPtr cameraPuckPoseView,
											   VideoFrameDistortionView* distortionView,
											   CalibrationPatternFinder* patternFinder, double maxDelaySeconds)
	: m_maxDelaySeconds(maxDelaySeconds)
	, m_cameraComponent(cameraComponent)
	, m_cameraPuckPose_VRSystemSpace(cameraPuckPoseView)
	, m_distortionView(distortionView)
	, m_patternFinder(patternFinder)
{
}

TrackerDelayCalibrator::TrackerDelayCalibrator(double maxDelaySeconds)
	: m_maxDelaySeconds(maxDelaySeconds)
{
}

bool TrackerDelayCalibrator::fetchTrackerRotation(TimedRotation& outRotation) const
{
	// Read the device itself: a pose view applies the delay this is here to measure
	const VRDeviceComponent* deviceComponent= m_cameraPuckPose_VRSystemSpace->getDeviceComponent();
	const double newestPoseDelaySeconds= 0.0;
	VRDevicePose devicePose;
	if (deviceComponent == nullptr || !deviceComponent->getDevicePose(newestPoseDelaySeconds, devicePose))
		return false;

	outRotation.timeSeconds= deviceComponent->getNewestPoseTimeSeconds();
	outRotation.rotation= glm::dquat(VRDeviceQuat_to_glm_quat(devicePose.orientation));

	return true;
}

bool TrackerDelayCalibrator::fetchVideoRotation(TimedRotation& outRotation, double& outFrameTimeSeconds) const
{
	outFrameTimeSeconds= m_distortionView->getProcessedFrameArrivalSeconds();

	glm::dmat4 apertureToPatternXform;
	if (!m_patternFinder->estimateNewCalibrationPatternPose(apertureToPatternXform))
		return false;

	outRotation.timeSeconds= outFrameTimeSeconds;
	outRotation.rotation= glm::quat_cast(glm::dmat3(apertureToPatternXform));

	return true;
}

void TrackerDelayCalibrator::resetRecording()
{
	m_trackerRotations.clear();
	m_videoRotations.clear();
	m_recordingStartSeconds= -1.0;
	m_lastTrackerTimeSeconds= -1.0;
	m_lastVideoFrameTimeSeconds= -1.0;
	m_bPatternVisible= false;
	m_results= SignalDelayResults();
}

void TrackerDelayCalibrator::updateRecording()
{
	// A tracking sample is recorded once, however many times it is read
	TimedRotation trackerRotation;
	if (fetchTrackerRotation(trackerRotation) && trackerRotation.timeSeconds > m_lastTrackerTimeSeconds)
	{
		m_lastTrackerTimeSeconds= trackerRotation.timeSeconds;
		m_trackerRotations.push_back(trackerRotation);

		if (m_recordingStartSeconds < 0.0)
			m_recordingStartSeconds= trackerRotation.timeSeconds;
	}

	// So is a video frame, which arrives less often than the editor ticks
	TimedRotation videoRotation;
	double frameTimeSeconds= 0.0;
	const bool bPatternFound= fetchVideoRotation(videoRotation, frameTimeSeconds);
	if (frameTimeSeconds > m_lastVideoFrameTimeSeconds)
	{
		m_lastVideoFrameTimeSeconds= frameTimeSeconds;
		m_bPatternVisible= bPatternFound;

		if (bPatternFound)
			m_videoRotations.push_back(videoRotation);
	}
}

bool TrackerDelayCalibrator::hasFinishedRecording() const { return getRecordingProgress() >= 1.f; }

float TrackerDelayCalibrator::getRecordingProgress() const
{
	if (m_recordingStartSeconds < 0.0)
		return 0.f;

	const double recordedSeconds= m_lastTrackerTimeSeconds - m_recordingStartSeconds;

	return (float)std::clamp(recordedSeconds / k_recordingDurationSeconds, 0.0, 1.0);
}

bool TrackerDelayCalibrator::computeDelay()
{
	const std::vector<AngularSpeedSample> trackerSignal= computeAngularSpeedSignal(m_trackerRotations);
	const std::vector<AngularSpeedSample> videoSignal= computeAngularSpeedSignal(m_videoRotations);

	return computeSignalDelaySeconds(trackerSignal, videoSignal, m_maxDelaySeconds, k_maxSampleGapSeconds, m_results);
}
