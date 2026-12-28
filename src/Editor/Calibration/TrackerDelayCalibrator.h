// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "ObjectSystemConfigFwd.h"
#include "TemporalAlignmentMath.h"
#include "VRDevicePoseView.h"

// Measures how far a camera's video lags its tracking puck. The rig is panned and
// tilted while it views a stationary calibration pattern, and the delay is the one at
// which the turning speed seen in the video best matches the turning speed of the puck.
// Neither the puck-to-aperture offset nor the pattern's position enters into it.
class TrackerDelayCalibrator
{
public:
	static constexpr double k_recordingDurationSeconds= 10.0;
	// A stretch of video with the pattern out of view for longer than this is broken there
	static constexpr double k_maxSampleGapSeconds= 0.15;

	TrackerDelayCalibrator(CameraComponentPtr cameraComponent, VRDevicePoseViewPtr cameraPuckPoseView,
						   class VideoFrameDistortionView* distortionView, double maxDelaySeconds);
	virtual ~TrackerDelayCalibrator();

	class VideoFramePatternFinder* getPatternFinder() const;

	void resetRecording();
	// Records the newest tracking sample and the newest video frame, once each
	void updateRecording();
	bool hasFinishedRecording() const;
	float getRecordingProgress() const;
	// Whether the pattern was found in the last video frame recorded
	bool isPatternVisible() const { return m_bPatternVisible; }
	// Corners of the board found in the last frame, and how many the board has
	int getDetectedCornerCount() const;
	int getBoardCornerCount() const;

	bool computeDelay();
	const SignalDelayResults& getResults() const { return m_results; }

protected:
	// Constructor for test subclasses, which supply both signals through the accessors below
	explicit TrackerDelayCalibrator(double maxDelaySeconds);

	// Overridable input accessors
	// The puck's newest orientation and the time it was sampled at
	virtual bool fetchTrackerRotation(TimedRotation& outRotation) const;
	// The pattern's orientation in the newest video frame and the time that frame arrived at.
	// outFrameTimeSeconds is set whether or not the pattern was found.
	virtual bool fetchVideoRotation(TimedRotation& outRotation, double& outFrameTimeSeconds) const;

private:
	double m_maxDelaySeconds;

	// Tracking and video used for calibration
	CameraComponentPtr m_cameraComponent;
	VRDevicePoseViewPtr m_cameraPuckPose_VRSystemSpace;
	class VideoFrameDistortionView* m_distortionView= nullptr;
	class VideoFramePatternFinder* m_patternFinder= nullptr;

	// Recording State
	std::vector<TimedRotation> m_trackerRotations;
	std::vector<TimedRotation> m_videoRotations;
	double m_recordingStartSeconds= -1.0;
	double m_lastTrackerTimeSeconds= -1.0;
	double m_lastVideoFrameTimeSeconds= -1.0;
	bool m_bPatternVisible= false;

	// Result
	SignalDelayResults m_results;
};
