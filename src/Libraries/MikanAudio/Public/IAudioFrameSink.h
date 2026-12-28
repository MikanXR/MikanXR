// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include <cstdint>

// Receives interleaved frames in the stream's format, in output order
class IAudioFrameSink
{
public:
	virtual ~IAudioFrameSink()= default;

	virtual void appendFrames(const void* frames, uint64_t frameCount)= 0;
	virtual void appendSilence(uint64_t frameCount)= 0;
};
