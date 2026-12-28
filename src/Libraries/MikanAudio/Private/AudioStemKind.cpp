// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "AudioStemKind.h"

#include <algorithm>
#include <set>

namespace
{
bool isAudioLabelCharacter(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
}

std::string lowerAsciiAudioLabel(const std::string& label)
{
	std::string lowered= label;
	for (char& c : lowered)
	{
		if (c >= 'A' && c <= 'Z')
		{
			c= static_cast<char>(c - 'A' + 'a');
		}
	}
	return lowered;
}
} // namespace

const char* audioStemKindToString(eAudioStemKind kind)
{
	switch (kind)
	{
	case eAudioStemKind::Input:
		return "input";
	case eAudioStemKind::Loopback:
		return "loopback";
	default:
		return "";
	}
}

eAudioStemKind parseAudioStemKind(const std::string& text)
{
	for (int kindIndex= 0; kindIndex < static_cast<int>(eAudioStemKind::COUNT); ++kindIndex)
	{
		const eAudioStemKind kind= static_cast<eAudioStemKind>(kindIndex);
		if (text == audioStemKindToString(kind))
			return kind;
	}

	return eAudioStemKind::INVALID;
}

std::string AudioStemLabels::sanitizeLabel(const std::string& text)
{
	std::string label;
	for (const char c : text)
	{
		if (label.size() >= k_maxLabelLength)
			break;

		// A UTF-8 continuation byte belongs to the character already replaced
		const unsigned char byte= static_cast<unsigned char>(c);
		if (byte >= 0x80 && byte < 0xC0)
			continue;

		label.push_back(isAudioLabelCharacter(c) ? c : '_');
	}

	return label.empty() ? std::string("audio") : label;
}

std::vector<std::string> AudioStemLabels::makeUniqueLabels(const std::vector<std::string>& labels)
{
	std::vector<std::string> uniqueLabels;
	uniqueLabels.reserve(labels.size());

	std::set<std::string> usedKeys;
	for (const std::string& label : labels)
	{
		std::string candidate= label;
		for (int suffixNumber= 2; usedKeys.count(lowerAsciiAudioLabel(candidate)) > 0; ++suffixNumber)
		{
			const std::string suffix= "_" + std::to_string(suffixNumber);
			const size_t baseLength= std::min(label.size(), k_maxLabelLength - suffix.size());
			candidate= label.substr(0, baseLength) + suffix;
		}

		usedKeys.insert(lowerAsciiAudioLabel(candidate));
		uniqueLabels.push_back(candidate);
	}

	return uniqueLabels;
}
