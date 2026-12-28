// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "AudioStreamFormat.h"

const char* audioSampleKindToString(eAudioSampleKind kind)
{
	switch (kind)
	{
	case eAudioSampleKind::Int16:
		return "s16";
	case eAudioSampleKind::Int24Packed:
		return "s24";
	case eAudioSampleKind::Int32:
		return "s32";
	case eAudioSampleKind::Float32:
		return "f32";
	default:
		return "";
	}
}

eAudioSampleKind parseAudioSampleKind(const std::string& text)
{
	for (int kindIndex= 0; kindIndex < static_cast<int>(eAudioSampleKind::COUNT); ++kindIndex)
	{
		const eAudioSampleKind kind= static_cast<eAudioSampleKind>(kindIndex);
		if (text == audioSampleKindToString(kind))
			return kind;
	}

	return eAudioSampleKind::INVALID;
}

bool AudioStreamFormat::isValid() const { return sampleRate > 0 && channelCount > 0 && getBytesPerSample() > 0; }

uint16_t AudioStreamFormat::getBytesPerSample() const
{
	switch (sampleKind)
	{
	case eAudioSampleKind::Int16:
		return 2;
	case eAudioSampleKind::Int24Packed:
		return 3;
	case eAudioSampleKind::Int32:
	case eAudioSampleKind::Float32:
		return 4;
	default:
		return 0;
	}
}

uint32_t AudioStreamFormat::getBytesPerFrame() const
{
	return static_cast<uint32_t>(getBytesPerSample()) * static_cast<uint32_t>(channelCount);
}
