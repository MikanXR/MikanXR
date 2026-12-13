#pragma once

#include "AudioStemAnchor.h"
#include "AudioStreamFormat.h"

#include <configuru.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

enum class eAudioStemKind : int
{
	INVALID= -1,

	Input,
	Loopback,

	COUNT
};

// The spelling a stem kind takes in an audio index: input or loopback
const char* audioStemKindToString(eAudioStemKind kind);
// INVALID when the text names no stem kind
eAudioStemKind parseAudioStemKind(const std::string& text);

struct AudioStemRecord
{
	std::string label;
	eAudioStemKind kind= eAudioStemKind::INVALID;
	std::string deviceName;
	// The stem's file name, beside the capture
	std::string file;
	uint32_t sampleRate= 0;
	uint16_t channelCount= 0;
	eAudioSampleKind sampleKind= eAudioSampleKind::INVALID;
	uint64_t frameCount= 0;
	// Frame index against plate time
	std::vector<AudioStemAnchor> anchors;
};

// The audio stems recorded beside a capture. A sidecar, since a capture's members are fixed.
class AudioIndex
{
public:
	inline static const std::string k_formatName= "mikan-audio-index";
	static constexpr int k_version= 1;
	static constexpr size_t k_maxLabelLength= 32;

	// <capture stem>.audio.json beside the capture
	static std::filesystem::path sidecarPathForCapture(const std::filesystem::path& capturePath);
	// <capture stem>.audio.<label>.wav beside the capture, for a label already sanitized
	static std::filesystem::path stemPathForCapture(const std::filesystem::path& capturePath, const std::string& label);
	// A file-name-safe ASCII token: letters, digits, '-' and '_' kept, anything else '_',
	// at most k_maxLabelLength characters, and "audio" when nothing is left
	static std::string sanitizeLabel(const std::string& text);
	// Repeats get _2, _3 and so on, in order. Labels that differ only in case count as
	// repeats, since they name the same file on a case-insensitive file system.
	static std::vector<std::string> makeUniqueLabels(const std::vector<std::string>& labels);

	bool loadFromFile(const std::filesystem::path& path);
	// On any structural error the index is left empty and false is returned
	bool loadFromJSON(const configuru::Config& pt);
	bool isLoaded() const { return m_bIsLoaded; }
	void clear();

	configuru::Config toConfig() const;
	// Writes to a sibling temporary file and renames it into place. Logs and returns false on failure.
	bool writeToFile(const std::filesystem::path& path) const;

	const std::string& getSessionId() const { return m_sessionId; }
	void setSessionId(const std::string& sessionId) { m_sessionId= sessionId; }
	const std::vector<AudioStemRecord>& getStems() const { return m_stems; }
	void addStem(const AudioStemRecord& stem) { m_stems.push_back(stem); }

private:
	std::string m_sessionId;
	std::vector<AudioStemRecord> m_stems;
	bool m_bIsLoaded= false;
};
