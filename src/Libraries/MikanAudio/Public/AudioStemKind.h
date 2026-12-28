// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include <cstddef>
#include <string>
#include <vector>

enum class eAudioStemKind : int
{
	INVALID= -1,

	Input,
	Loopback,

	COUNT
};

// The spelling a stem kind takes on disk: input or loopback
const char* audioStemKindToString(eAudioStemKind kind);
// INVALID when the text names no stem kind
eAudioStemKind parseAudioStemKind(const std::string& text);

// The labels that name stem files
namespace AudioStemLabels
{
constexpr size_t k_maxLabelLength= 32;

// A file-name-safe ASCII token: letters, digits, '-' and '_' kept, anything else '_',
// at most k_maxLabelLength characters, and "audio" when nothing is left
std::string sanitizeLabel(const std::string& text);
// Repeats get _2, _3 and so on, in order. Labels that differ only in case count as
// repeats, since they name the same file on a case-insensitive file system.
std::vector<std::string> makeUniqueLabels(const std::vector<std::string>& labels);
} // namespace AudioStemLabels
