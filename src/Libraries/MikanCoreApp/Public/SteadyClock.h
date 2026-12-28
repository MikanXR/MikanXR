// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include <chrono>

// Seconds on the monotonic clock. Tracking poses and video frames are stamped with
// this one clock so that the time between them can be measured.
inline double getSteadyClockSeconds()
{
	return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
