// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

// -- includes -----
#include "glm/ext/quaternion_double.hpp"

#include <vector>

// A rotation and the time it was measured at, in seconds
struct TimedRotation
{
	double timeSeconds= 0.0;
	glm::dquat rotation= glm::dquat(1.0, 0.0, 0.0, 0.0);
};

// How fast something was turning at a time, in radians per second
struct AngularSpeedSample
{
	double timeSeconds= 0.0;
	double speed= 0.0;
};

enum class eSignalDelayStatus : int
{
	success,
	// The signals do not share a long enough unbroken stretch of time
	tooShort,
	tooLittleMotion,
	// No delay lines the signals up well
	weakCorrelation,
	// More than one delay lines the signals up about as well, as a steady swing does
	ambiguous,
};

struct SignalDelayResults
{
	// How far the delayed signal lags the reference signal
	double delaySeconds= 0.0;
	// How well the signals match at that delay, 1 for the same shape
	double correlation= 0.0;
	eSignalDelayStatus status= eSignalDelayStatus::tooShort;
	bool bIsValid= false;
};

// The speed of rotation between each pair of consecutive rotations, placed at the time
// midway between them. It is the same for two frames rigidly attached to each other
// whatever the transform between them, and whatever each is measured relative to.
std::vector<AngularSpeedSample> computeAngularSpeedSignal(const std::vector<TimedRotation>& rotations);

// The delay at which one angular speed signal best matches another: delayedSignal at a
// time looks like referenceSignal did delaySeconds earlier. Delays from -maxDelaySeconds
// to +maxDelaySeconds are considered. A break longer than maxGapSeconds splits a signal,
// and only its longest unbroken stretch is used.
bool computeSignalDelaySeconds(const std::vector<AngularSpeedSample>& referenceSignal,
							   const std::vector<AngularSpeedSample>& delayedSignal, double maxDelaySeconds,
							   double maxGapSeconds, SignalDelayResults& outResults);
