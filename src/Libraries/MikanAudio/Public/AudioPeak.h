// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "AudioStreamFormat.h"

#include <cstdint>

// The largest absolute sample of any channel, linear with 1 as full scale. The most
// negative integer sample reads as exactly 1, and a float sample may read above 1. A NaN
// sample is skipped. Null frames, no frames, or an invalid format read 0.
float measureAudioPeak(const void* frames, uint64_t frameCount, const AudioStreamFormat& format);
