// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "TrackerDelayTests.h"
#include "MathUtility.h"
#include "TestNoise.h"
#include "TemporalAlignmentMath.h"
#include "TrackerDelayCalibrator.h"
#include "unit_test.h"

#include "glm/gtc/quaternion.hpp"

#include <algorithm>
#include <functional>
#include <math.h>
#include <random>

// ---- Helpers ----

static const double k_maxDelaySeconds= 0.5;
static const double k_maxGapSeconds= 0.15;
static const double k_trackerRateHz= 90.0;
static const double k_videoRateHz= 30.0;

using RigMotion= std::function<glm::dquat(double)>;

// A rig panned and tilted by hand: swings of uneven pace about two axes
static glm::dquat get_uneven_rig_rotation(double timeSeconds)
{
	const double pan=
		0.5 * sin(k_real64_two_pi * 0.31 * timeSeconds) + 0.3 * sin(k_real64_two_pi * 0.73 * timeSeconds + 1.0);
	const double tilt= 0.3 * sin(k_real64_two_pi * 0.43 * timeSeconds + 0.5);

	return glm::angleAxis(pan, glm::dvec3(0.0, 1.0, 0.0)) * glm::angleAxis(tilt, glm::dvec3(1.0, 0.0, 0.0));
}

// A rig swung back and forth like a metronome, fast enough that one swing lines up
// with the next inside the range of delays considered
static glm::dquat get_steady_rig_rotation(double timeSeconds)
{
	return glm::angleAxis(0.5 * sin(k_real64_two_pi * 1.5 * timeSeconds), glm::dvec3(0.0, 1.0, 0.0));
}

static glm::dquat get_resting_rig_rotation(double) { return glm::dquat(1.0, 0.0, 0.0, 0.0); }

static glm::dquat make_noise_rotation(std::mt19937& generator, double sigmaDegrees)
{
	// Each draw is its own statement, since the order arguments are evaluated in is unspecified
	glm::dvec3 axis;
	axis.x= sample_unit_normal(generator);
	axis.y= sample_unit_normal(generator);
	axis.z= sample_unit_normal(generator);
	axis= glm::normalize(axis);

	return glm::angleAxis(glm::radians(sigmaDegrees) * sample_unit_normal(generator), axis);
}

// What the tracker reports: the puck's orientation in tracking space, sampled as it happens
static std::vector<TimedRotation> make_tracker_rotations(const RigMotion& motion, double durationSeconds,
														 std::mt19937& generator, double noiseDegrees)
{
	std::vector<TimedRotation> rotations;
	for (double timeSeconds= 0.0; timeSeconds < durationSeconds; timeSeconds+= 1.0 / k_trackerRateHz)
	{
		TimedRotation sample;
		sample.timeSeconds= timeSeconds;
		sample.rotation= motion(timeSeconds) * make_noise_rotation(generator, noiseDegrees);
		rotations.push_back(sample);
	}

	return rotations;
}

// What the video shows: the pattern's orientation in aperture space, which is the inverse of
// the rig's motion seen through a fixed offset, arriving delaySeconds after it happened
static std::vector<TimedRotation> make_video_rotations(const RigMotion& motion, double durationSeconds,
													   double delaySeconds, std::mt19937& generator,
													   double noiseDegrees)
{
	const glm::dquat puckToAperture= glm::angleAxis(glm::radians(25.0), glm::normalize(glm::dvec3(0.2, 1.0, 0.4)));
	const glm::dquat patternInTrackingSpace= glm::angleAxis(glm::radians(-80.0), glm::dvec3(1.0, 0.0, 0.0));

	std::vector<TimedRotation> rotations;
	for (double timeSeconds= 0.0; timeSeconds < durationSeconds; timeSeconds+= 1.0 / k_videoRateHz)
	{
		const glm::dquat apertureInTrackingSpace= motion(timeSeconds - delaySeconds) * puckToAperture;

		TimedRotation sample;
		sample.timeSeconds= timeSeconds;
		sample.rotation= glm::conjugate(apertureInTrackingSpace) * patternInTrackingSpace
						 * make_noise_rotation(generator, noiseDegrees);
		rotations.push_back(sample);
	}

	return rotations;
}

static bool measure_delay(const std::vector<TimedRotation>& trackerRotations,
						  const std::vector<TimedRotation>& videoRotations, SignalDelayResults& outResults)
{
	return computeSignalDelaySeconds(computeAngularSpeedSignal(trackerRotations),
									 computeAngularSpeedSignal(videoRotations), k_maxDelaySeconds, k_maxGapSeconds,
									 outResults);
}

// Test double: plays both signals back against a clock the test advances
class TestTrackerDelayCalibrator : public TrackerDelayCalibrator
{
public:
	TestTrackerDelayCalibrator(const std::vector<TimedRotation>& trackerRotations,
							   const std::vector<TimedRotation>& videoRotations)
		: TrackerDelayCalibrator(k_maxDelaySeconds)
		, m_trackerRotations(trackerRotations)
		, m_videoRotations(videoRotations)
	{
	}

	void setTimeSeconds(double timeSeconds) { m_timeSeconds= timeSeconds; }

protected:
	bool fetchTrackerRotation(TimedRotation& outRotation) const override
	{
		return fetchNewest(m_trackerRotations, outRotation);
	}
	bool fetchVideoRotation(TimedRotation& outRotation, double& outFrameTimeSeconds) const override
	{
		const bool bHasFrame= fetchNewest(m_videoRotations, outRotation);
		outFrameTimeSeconds= bHasFrame ? outRotation.timeSeconds : 0.0;
		return bHasFrame;
	}

private:
	// The last sample taken at or before the current time
	bool fetchNewest(const std::vector<TimedRotation>& rotations, TimedRotation& outRotation) const
	{
		bool bFound= false;
		for (const TimedRotation& rotation : rotations)
		{
			if (rotation.timeSeconds > m_timeSeconds)
				break;

			outRotation= rotation;
			bFound= true;
		}
		return bFound;
	}

	std::vector<TimedRotation> m_trackerRotations;
	std::vector<TimedRotation> m_videoRotations;
	double m_timeSeconds= 0.0;
};

// ---- Test cases ----

bool tracker_delay_test_recovers_delay()
{
	UNIT_TEST_BEGIN("a known delay is recovered from noisy signals at different rates")

	for (double delaySeconds : {0.0, 0.085, 0.210})
	{
		std::mt19937 generator(4321);
		const auto trackerRotations= make_tracker_rotations(get_uneven_rig_rotation, 12.0, generator, 0.03);
		const auto videoRotations= make_video_rotations(get_uneven_rig_rotation, 12.0, delaySeconds, generator, 0.1);

		SignalDelayResults results;
		success&= UNIT_TEST_CHECK(measure_delay(trackerRotations, videoRotations, results));
		fprintf(stdout, "      delay %.1f ms measured as %.2f ms, correlation %.3f\n", delaySeconds * 1000.0,
				results.delaySeconds * 1000.0, results.correlation);
		success&= UNIT_TEST_CHECK(results.status == eSignalDelayStatus::success);
		success&= UNIT_TEST_CHECK(fabs(results.delaySeconds - delaySeconds) < 0.002);
	}

	UNIT_TEST_COMPLETE()
}

bool tracker_delay_test_gap_in_video()
{
	UNIT_TEST_BEGIN("a stretch with the pattern out of view is worked around")

	const double delaySeconds= 0.120;
	std::mt19937 generator(4321);
	const auto trackerRotations= make_tracker_rotations(get_uneven_rig_rotation, 12.0, generator, 0.03);
	auto videoRotations= make_video_rotations(get_uneven_rig_rotation, 12.0, delaySeconds, generator, 0.1);

	// The pattern leaves the frame from 3 s to 4 s
	videoRotations.erase(std::remove_if(videoRotations.begin(), videoRotations.end(), [](const TimedRotation& sample)
										{ return sample.timeSeconds > 3.0 && sample.timeSeconds < 4.0; }),
						 videoRotations.end());

	SignalDelayResults results;
	success&= UNIT_TEST_CHECK(measure_delay(trackerRotations, videoRotations, results));
	fprintf(stdout, "      delay %.1f ms measured as %.2f ms\n", delaySeconds * 1000.0, results.delaySeconds * 1000.0);
	success&= UNIT_TEST_CHECK(fabs(results.delaySeconds - delaySeconds) < 0.002);

	UNIT_TEST_COMPLETE()
}

bool tracker_delay_test_refusals()
{
	UNIT_TEST_BEGIN("a rig at rest, a metronome swing, and a short recording are refused")

	std::mt19937 generator(4321);
	SignalDelayResults results;

	success&= UNIT_TEST_CHECK(!measure_delay(make_tracker_rotations(get_resting_rig_rotation, 12.0, generator, 0.03),
											 make_video_rotations(get_resting_rig_rotation, 12.0, 0.1, generator, 0.1),
											 results));
	success&= UNIT_TEST_CHECK(results.status == eSignalDelayStatus::tooLittleMotion);

	// Every swing looks like the next, so several delays fit equally well
	success&= UNIT_TEST_CHECK(!measure_delay(make_tracker_rotations(get_steady_rig_rotation, 12.0, generator, 0.03),
											 make_video_rotations(get_steady_rig_rotation, 12.0, 0.1, generator, 0.1),
											 results));
	success&= UNIT_TEST_CHECK(results.status == eSignalDelayStatus::ambiguous);

	success&= UNIT_TEST_CHECK(!measure_delay(make_tracker_rotations(get_uneven_rig_rotation, 2.0, generator, 0.03),
											 make_video_rotations(get_uneven_rig_rotation, 2.0, 0.1, generator, 0.1),
											 results));
	success&= UNIT_TEST_CHECK(results.status == eSignalDelayStatus::tooShort);
	success&= UNIT_TEST_CHECK(!results.bIsValid);

	UNIT_TEST_COMPLETE()
}

bool tracker_delay_calibrator_test_records_and_measures()
{
	UNIT_TEST_BEGIN("calibrator records each sample once and measures the delay")

	const double delaySeconds= 0.085;
	std::mt19937 generator(4321);
	TestTrackerDelayCalibrator calibrator(
		make_tracker_rotations(get_uneven_rig_rotation, 12.0, generator, 0.03),
		make_video_rotations(get_uneven_rig_rotation, 12.0, delaySeconds, generator, 0.1));

	calibrator.resetRecording();
	success&= UNIT_TEST_CHECK(!calibrator.hasFinishedRecording());

	// An editor that ticks faster than either signal reads many samples more than once
	double timeSeconds= 0.0;
	while (!calibrator.hasFinishedRecording() && timeSeconds < 20.0)
	{
		calibrator.setTimeSeconds(timeSeconds);
		calibrator.updateRecording();
		timeSeconds+= 1.0 / 144.0;
	}

	success&= UNIT_TEST_CHECK(calibrator.hasFinishedRecording());
	success&= UNIT_TEST_CHECK(fabs(timeSeconds - TrackerDelayCalibrator::k_recordingDurationSeconds) < 0.1);
	success&= UNIT_TEST_CHECK(calibrator.computeDelay());
	fprintf(stdout, "      delay %.1f ms measured as %.2f ms\n", delaySeconds * 1000.0,
			calibrator.getResults().delaySeconds * 1000.0);
	success&= UNIT_TEST_CHECK(fabs(calibrator.getResults().delaySeconds - delaySeconds) < 0.002);

	UNIT_TEST_COMPLETE()
}

// ---- Module entry ----

bool run_tracker_delay_unit_tests()
{
	UNIT_TEST_MODULE_BEGIN("tracker_delay")
	UNIT_TEST_MODULE_CALL_TEST(tracker_delay_test_recovers_delay);
	UNIT_TEST_MODULE_CALL_TEST(tracker_delay_test_gap_in_video);
	UNIT_TEST_MODULE_CALL_TEST(tracker_delay_test_refusals);
	UNIT_TEST_MODULE_CALL_TEST(tracker_delay_calibrator_test_records_and_measures);
	UNIT_TEST_MODULE_END()
}
