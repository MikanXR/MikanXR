// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include <cstdint>
#include <string>

// The encoding of one sample of one channel, interleaved channel by channel within a frame
enum class eAudioSampleKind : int
{
	INVALID= -1,

	Int16,
	Int24Packed,
	Int32,
	Float32,

	COUNT
};

// The spelling a sample kind takes in a shot's manifest: s16, s24, s32 or f32
const char* audioSampleKindToString(eAudioSampleKind kind);
// INVALID when the text names no sample kind
eAudioSampleKind parseAudioSampleKind(const std::string& text);

struct AudioStreamFormat
{
	uint32_t sampleRate= 0;
	uint16_t channelCount= 0;
	eAudioSampleKind sampleKind= eAudioSampleKind::INVALID;
	// The speaker position bits of WAVE_FORMAT_EXTENSIBLE, 0 when unknown
	uint32_t channelMask= 0;

	bool isValid() const;
	uint16_t getBytesPerSample() const;
	uint32_t getBytesPerFrame() const;
	bool isFloat() const { return sampleKind == eAudioSampleKind::Float32; }
};
