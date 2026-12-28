// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "AudioPeak.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{
// Samples are read through memcpy, since a buffer gives no alignment for its sample width
int64_t readAudioPeakSample(const uint8_t* bytes, eAudioSampleKind kind)
{
	switch (kind)
	{
	case eAudioSampleKind::Int16:
	{
		int16_t value= 0;
		std::memcpy(&value, bytes, sizeof(value));
		return value;
	}
	case eAudioSampleKind::Int24Packed:
	{
		// Little endian, sign extended from bit 23
		const int32_t value=
			static_cast<int32_t>(static_cast<uint32_t>(bytes[0]) | (static_cast<uint32_t>(bytes[1]) << 8)
								 | (static_cast<uint32_t>(bytes[2]) << 16));
		return (value & 0x800000) != 0 ? value - 0x1000000 : value;
	}
	case eAudioSampleKind::Int32:
	{
		int32_t value= 0;
		std::memcpy(&value, bytes, sizeof(value));
		return value;
	}
	default:
		return 0;
	}
}

double getAudioPeakFullScale(eAudioSampleKind kind)
{
	switch (kind)
	{
	case eAudioSampleKind::Int16:
		return 32768.0;
	case eAudioSampleKind::Int24Packed:
		return 8388608.0;
	case eAudioSampleKind::Int32:
		return 2147483648.0;
	default:
		return 1.0;
	}
}
} // namespace

float measureAudioPeak(const void* frames, uint64_t frameCount, const AudioStreamFormat& format)
{
	if (frames == nullptr || frameCount == 0 || !format.isValid())
		return 0.f;

	const uint8_t* bytes= static_cast<const uint8_t*>(frames);
	const uint64_t sampleCount= frameCount * format.channelCount;
	const uint16_t bytesPerSample= format.getBytesPerSample();

	if (format.isFloat())
	{
		float peak= 0.f;
		for (uint64_t sampleIndex= 0; sampleIndex < sampleCount; ++sampleIndex)
		{
			float value= 0.f;
			std::memcpy(&value, bytes + sampleIndex * bytesPerSample, sizeof(value));
			const float magnitude= std::fabs(value);
			// A NaN compares false and leaves the peak as it was
			if (magnitude > peak)
			{
				peak= magnitude;
			}
		}
		return peak;
	}

	// The magnitude in 64 bits, so the most negative sample has a positive value
	int64_t peakMagnitude= 0;
	for (uint64_t sampleIndex= 0; sampleIndex < sampleCount; ++sampleIndex)
	{
		const int64_t value= readAudioPeakSample(bytes + sampleIndex * bytesPerSample, format.sampleKind);
		peakMagnitude= std::max(peakMagnitude, value < 0 ? -value : value);
	}
	return static_cast<float>(static_cast<double>(peakMagnitude) / getAudioPeakFullScale(format.sampleKind));
}
