// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "TemporalAlignmentMath.h"

#include "glm/gtc/quaternion.hpp"

#include <algorithm>
#include <cmath>

// -- constants -----
// The spacing of the grid both signals are resampled onto
static constexpr double k_resampleStepSeconds= 1.0 / 240.0;
// The shortest stretch of the delayed signal a delay is measured from
static constexpr double k_minWindowSeconds= 3.0;
// The least the turning speed has to vary over that stretch, as a standard deviation
static constexpr double k_minSpeedDeviation= 0.087; // 5 degrees per second
static constexpr double k_minPeakCorrelation= 0.8;
// A second peak this close to the best one in height makes the best one a guess
static constexpr double k_ambiguousPeakRatio= 0.9;
// Peaks nearer than this to the best one are ripples on it, not rivals
static constexpr double k_minRivalPeakSeparationSeconds= 0.05;

// -- helpers -----
std::vector<AngularSpeedSample> computeAngularSpeedSignal(const std::vector<TimedRotation>& rotations)
{
	std::vector<AngularSpeedSample> signal;
	for (size_t index= 1; index < rotations.size(); ++index)
	{
		const TimedRotation& previous= rotations[index - 1];
		const TimedRotation& current= rotations[index];
		const double deltaSeconds= current.timeSeconds - previous.timeSeconds;
		if (deltaSeconds <= 0.0)
			continue;

		const glm::dquat relativeRotation= glm::normalize(glm::conjugate(previous.rotation) * current.rotation);
		const double angle= 2.0 * std::acos(std::min(std::fabs(relativeRotation.w), 1.0));

		AngularSpeedSample sample;
		sample.timeSeconds= 0.5 * (previous.timeSeconds + current.timeSeconds);
		sample.speed= angle / deltaSeconds;
		signal.push_back(sample);
	}

	return signal;
}

// The longest run of samples with no break longer than maxGapSeconds between neighbors
static std::vector<AngularSpeedSample> extractLongestUnbrokenStretch(const std::vector<AngularSpeedSample>& signal,
																	 double maxGapSeconds)
{
	size_t bestStart= 0;
	size_t bestEnd= 0;
	double bestDuration= -1.0;

	size_t runStart= 0;
	for (size_t index= 1; index <= signal.size(); ++index)
	{
		const bool bRunEnds=
			index == signal.size() || (signal[index].timeSeconds - signal[index - 1].timeSeconds) > maxGapSeconds;
		if (bRunEnds)
		{
			const double duration= signal[index - 1].timeSeconds - signal[runStart].timeSeconds;
			if (duration > bestDuration)
			{
				bestDuration= duration;
				bestStart= runStart;
				bestEnd= index;
			}
			runStart= index;
		}
	}

	return std::vector<AngularSpeedSample>(signal.begin() + bestStart, signal.begin() + bestEnd);
}

// A signal sampled every k_resampleStepSeconds from startSeconds, by linear interpolation.
// The signal has to cover every time asked for.
static std::vector<double> resampleSignal(const std::vector<AngularSpeedSample>& signal, double startSeconds,
										  size_t sampleCount)
{
	std::vector<double> resampled(sampleCount);

	size_t upperIndex= 1;
	for (size_t gridIndex= 0; gridIndex < sampleCount; ++gridIndex)
	{
		const double timeSeconds= startSeconds + (double)gridIndex * k_resampleStepSeconds;

		while (upperIndex + 1 < signal.size() && signal[upperIndex].timeSeconds < timeSeconds)
			upperIndex++;

		const AngularSpeedSample& lower= signal[upperIndex - 1];
		const AngularSpeedSample& upper= signal[upperIndex];
		const double span= upper.timeSeconds - lower.timeSeconds;
		const double blend= (span > 0.0) ? std::clamp((timeSeconds - lower.timeSeconds) / span, 0.0, 1.0) : 0.0;

		resampled[gridIndex]= lower.speed + (upper.speed - lower.speed) * blend;
	}

	return resampled;
}

static double computeMean(const double* values, size_t count)
{
	double sum= 0.0;
	for (size_t index= 0; index < count; ++index)
		sum+= values[index];

	return sum / (double)count;
}

// How alike two equally long stretches are in shape, from -1 to 1
static double computeNormalizedCorrelation(const double* a, const double* b, size_t count)
{
	const double meanA= computeMean(a, count);
	const double meanB= computeMean(b, count);

	double productSum= 0.0;
	double squaredSumA= 0.0;
	double squaredSumB= 0.0;
	for (size_t index= 0; index < count; ++index)
	{
		const double deviationA= a[index] - meanA;
		const double deviationB= b[index] - meanB;

		productSum+= deviationA * deviationB;
		squaredSumA+= deviationA * deviationA;
		squaredSumB+= deviationB * deviationB;
	}

	const double scale= std::sqrt(squaredSumA * squaredSumB);

	return (scale > 0.0) ? productSum / scale : 0.0;
}

static double computeStandardDeviation(const double* values, size_t count)
{
	const double mean= computeMean(values, count);

	double squaredSum= 0.0;
	for (size_t index= 0; index < count; ++index)
		squaredSum+= (values[index] - mean) * (values[index] - mean);

	return std::sqrt(squaredSum / (double)count);
}

static bool isLocalPeak(const std::vector<double>& values, size_t index)
{
	return index > 0 && index + 1 < values.size() && values[index] >= values[index - 1]
		   && values[index] >= values[index + 1];
}

// -- interface -----
bool computeSignalDelaySeconds(const std::vector<AngularSpeedSample>& referenceSignal,
							   const std::vector<AngularSpeedSample>& delayedSignal, double maxDelaySeconds,
							   double maxGapSeconds, SignalDelayResults& outResults)
{
	outResults= SignalDelayResults();

	const std::vector<AngularSpeedSample> reference= extractLongestUnbrokenStretch(referenceSignal, maxGapSeconds);
	const std::vector<AngularSpeedSample> delayed= extractLongestUnbrokenStretch(delayedSignal, maxGapSeconds);
	if (reference.size() < 2 || delayed.size() < 2)
		return false;

	// The window of the delayed signal that is compared, which the reference signal has
	// to cover at every delay considered
	const double windowStartSeconds=
		std::max(delayed.front().timeSeconds, reference.front().timeSeconds + maxDelaySeconds);
	const double windowEndSeconds= std::min(delayed.back().timeSeconds, reference.back().timeSeconds - maxDelaySeconds);
	if (windowEndSeconds - windowStartSeconds < k_minWindowSeconds)
		return false;

	const size_t windowCount= (size_t)std::floor((windowEndSeconds - windowStartSeconds) / k_resampleStepSeconds) + 1;
	const int maxLag= (int)std::floor(maxDelaySeconds / k_resampleStepSeconds);

	const std::vector<double> delayedWindow= resampleSignal(delayed, windowStartSeconds, windowCount);
	// The reference signal over the same window, reaching maxLag grid steps past either end
	const std::vector<double> referenceWindow= resampleSignal(
		reference, windowStartSeconds - (double)maxLag * k_resampleStepSeconds, windowCount + 2 * (size_t)maxLag);

	if (computeStandardDeviation(delayedWindow.data(), windowCount) < k_minSpeedDeviation)
	{
		outResults.status= eSignalDelayStatus::tooLittleMotion;
		return false;
	}

	// correlations[i] is for a delay of (i - maxLag) grid steps: the delayed signal at a
	// time against the reference signal that delay earlier
	std::vector<double> correlations(2 * (size_t)maxLag + 1);
	for (size_t lagIndex= 0; lagIndex < correlations.size(); ++lagIndex)
	{
		const size_t referenceOffset= 2 * (size_t)maxLag - lagIndex;

		correlations[lagIndex]=
			computeNormalizedCorrelation(delayedWindow.data(), referenceWindow.data() + referenceOffset, windowCount);
	}

	const size_t peakIndex=
		(size_t)std::distance(correlations.begin(), std::max_element(correlations.begin(), correlations.end()));
	const double peakCorrelation= correlations[peakIndex];
	outResults.correlation= peakCorrelation;

	// A best match at the edge of the range is not a peak, only the end of a slope
	if (!isLocalPeak(correlations, peakIndex) || peakCorrelation < k_minPeakCorrelation)
	{
		outResults.status= eSignalDelayStatus::weakCorrelation;
		return false;
	}

	const size_t minRivalSeparation= (size_t)std::ceil(k_minRivalPeakSeparationSeconds / k_resampleStepSeconds);
	for (size_t lagIndex= 0; lagIndex < correlations.size(); ++lagIndex)
	{
		const size_t separation= (lagIndex > peakIndex) ? lagIndex - peakIndex : peakIndex - lagIndex;

		if (separation >= minRivalSeparation && isLocalPeak(correlations, lagIndex)
			&& correlations[lagIndex] > k_ambiguousPeakRatio * peakCorrelation)
		{
			outResults.status= eSignalDelayStatus::ambiguous;
			return false;
		}
	}

	// Fit a parabola through the peak and its neighbors for a delay finer than the grid
	const double before= correlations[peakIndex - 1];
	const double after= correlations[peakIndex + 1];
	const double curvature= before - 2.0 * peakCorrelation + after;
	const double peakOffset= (curvature < 0.0) ? 0.5 * (before - after) / curvature : 0.0;

	outResults.delaySeconds= ((double)peakIndex - (double)maxLag + peakOffset) * k_resampleStepSeconds;
	outResults.status= eSignalDelayStatus::success;
	outResults.bIsValid= true;

	return true;
}
