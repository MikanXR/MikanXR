#include "AudioIndex.h"
#include "Logger.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <set>
#include <system_error>
#include <utility>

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

bool readAudioIndexInteger(const configuru::Config& pt, const char* key, int64_t minValue, int64_t& outValue)
{
	if (!pt.has_key(key) || !pt[key].is_int())
		return false;

	const int64_t value= pt[key].as_integer<int64_t>();
	if (value < minValue)
		return false;

	outValue= value;
	return true;
}

bool readAudioIndexString(const configuru::Config& pt, const char* key, std::string& outValue)
{
	if (!pt.has_key(key) || !pt[key].is_string())
		return false;

	outValue= pt[key].as_string();
	return true;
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

std::filesystem::path AudioIndex::sidecarPathForCapture(const std::filesystem::path& capturePath)
{
	std::filesystem::path fileName= capturePath.stem();
	fileName+= ".audio.json";
	return capturePath.parent_path() / fileName;
}

std::filesystem::path AudioIndex::stemPathForCapture(const std::filesystem::path& capturePath, const std::string& label)
{
	std::filesystem::path fileName= capturePath.stem();
	fileName+= ".audio.";
	fileName+= label;
	fileName+= ".wav";
	return capturePath.parent_path() / fileName;
}

std::string AudioIndex::sanitizeLabel(const std::string& text)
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

std::vector<std::string> AudioIndex::makeUniqueLabels(const std::vector<std::string>& labels)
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

bool AudioIndex::loadFromFile(const std::filesystem::path& path)
{
	clear();

	std::error_code ec;
	if (!std::filesystem::exists(path, ec))
	{
		MIKAN_MT_LOG_ERROR("AudioIndex::loadFromFile") << "Audio index file does not exist: " << path;
		return false;
	}

	try
	{
		std::ifstream file(path, std::ios::binary);
		if (!file.is_open())
		{
			MIKAN_MT_LOG_ERROR("AudioIndex::loadFromFile") << "Could not open " << path;
			return false;
		}

		const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
		const configuru::Config pt= configuru::parse_string(text.c_str(), configuru::JSON, "audio index");
		return loadFromJSON(pt);
	}
	catch (std::exception& e)
	{
		MIKAN_MT_LOG_ERROR("AudioIndex::loadFromFile") << "Failed to parse audio index: " << path << " - " << e.what();
		clear();
		return false;
	}
}

bool AudioIndex::loadFromJSON(const configuru::Config& pt)
{
	clear();

	if (!pt.is_object())
	{
		MIKAN_MT_LOG_ERROR("AudioIndex::loadFromJSON") << "Audio index root is not an object";
		return false;
	}

	if (!pt.has_key("format") || !pt["format"].is_string() || pt["format"].as_string() != k_formatName)
	{
		MIKAN_MT_LOG_ERROR("AudioIndex::loadFromJSON") << "Audio index format is missing or not " << k_formatName;
		return false;
	}

	if (!pt.has_key("version") || !pt["version"].is_int())
	{
		MIKAN_MT_LOG_ERROR("AudioIndex::loadFromJSON") << "Audio index version is missing";
		return false;
	}

	const int version= pt["version"].as_integer<int>();
	if (version != k_version)
	{
		MIKAN_MT_LOG_ERROR("AudioIndex::loadFromJSON") << "Audio index version " << version << " is not " << k_version;
		return false;
	}

	if (!pt.has_key("sessionId") || !pt["sessionId"].is_string() || pt["sessionId"].as_string().empty())
	{
		MIKAN_MT_LOG_ERROR("AudioIndex::loadFromJSON") << "Audio index sessionId is missing";
		return false;
	}

	if (!pt.has_key("stems") || !pt["stems"].is_array())
	{
		MIKAN_MT_LOG_ERROR("AudioIndex::loadFromJSON") << "Audio index stems array is missing";
		return false;
	}

	std::vector<AudioStemRecord> stems;
	stems.reserve(pt["stems"].array_size());
	for (const configuru::Config& element : pt["stems"].as_array())
	{
		const size_t stemIndex= stems.size();
		if (!element.is_object())
		{
			MIKAN_MT_LOG_ERROR("AudioIndex::loadFromJSON") << "Audio index stem " << stemIndex << " is not an object";
			return false;
		}

		AudioStemRecord stem;
		std::string kindText;
		std::string sampleFormatText;
		int64_t sampleRate= 0;
		int64_t channelCount= 0;
		int64_t frameCount= 0;
		if (!readAudioIndexString(element, "label", stem.label) || stem.label.empty()
			|| !readAudioIndexString(element, "kind", kindText)
			|| !readAudioIndexString(element, "deviceName", stem.deviceName)
			|| !readAudioIndexString(element, "file", stem.file) || stem.file.empty()
			|| !readAudioIndexInteger(element, "sampleRate", 1, sampleRate) || sampleRate > UINT32_MAX
			|| !readAudioIndexInteger(element, "channelCount", 1, channelCount) || channelCount > UINT16_MAX
			|| !readAudioIndexString(element, "sampleFormat", sampleFormatText)
			|| !readAudioIndexInteger(element, "frameCount", 0, frameCount))
		{
			MIKAN_MT_LOG_ERROR("AudioIndex::loadFromJSON")
				<< "Audio index stem " << stemIndex << " is missing a field or has one out of range";
			return false;
		}

		stem.kind= parseAudioStemKind(kindText);
		if (stem.kind == eAudioStemKind::INVALID)
		{
			MIKAN_MT_LOG_ERROR("AudioIndex::loadFromJSON")
				<< "Audio index stem " << stemIndex << " kind " << kindText << " is not input or loopback";
			return false;
		}

		stem.sampleKind= parseAudioSampleKind(sampleFormatText);
		if (stem.sampleKind == eAudioSampleKind::INVALID)
		{
			MIKAN_MT_LOG_ERROR("AudioIndex::loadFromJSON")
				<< "Audio index stem " << stemIndex << " sampleFormat " << sampleFormatText << " is not known";
			return false;
		}

		stem.sampleRate= static_cast<uint32_t>(sampleRate);
		stem.channelCount= static_cast<uint16_t>(channelCount);
		stem.frameCount= static_cast<uint64_t>(frameCount);

		if (!element.has_key("anchors") || !element["anchors"].is_array())
		{
			MIKAN_MT_LOG_ERROR("AudioIndex::loadFromJSON")
				<< "Audio index stem " << stemIndex << " anchors array is missing";
			return false;
		}

		for (const configuru::Config& anchorElement : element["anchors"].as_array())
		{
			if (!anchorElement.is_array() || anchorElement.array_size() != 2 || !anchorElement[0].is_int()
				|| !anchorElement[1].is_int())
			{
				MIKAN_MT_LOG_ERROR("AudioIndex::loadFromJSON")
					<< "Audio index stem " << stemIndex << " anchor " << stem.anchors.size()
					<< " is not a [frameIndex, time_us] pair";
				return false;
			}

			AudioStemAnchor anchor;
			anchor.frameIndex= anchorElement[0].as_integer<int64_t>();
			anchor.timeUs= anchorElement[1].as_integer<int64_t>();
			stem.anchors.push_back(anchor);
		}

		stems.push_back(std::move(stem));
	}

	m_sessionId= pt["sessionId"].as_string();
	m_stems= std::move(stems);
	m_bIsLoaded= true;
	return true;
}

void AudioIndex::clear()
{
	m_sessionId.clear();
	m_stems.clear();
	m_bIsLoaded= false;
}

configuru::Config AudioIndex::toConfig() const
{
	configuru::Config pt= configuru::Config::object();
	pt["format"]= k_formatName;
	pt["version"]= static_cast<int64_t>(k_version);
	pt["sessionId"]= m_sessionId;

	configuru::Config stems= configuru::Config::array();
	for (const AudioStemRecord& stem : m_stems)
	{
		configuru::Config stemPt= configuru::Config::object();
		stemPt["label"]= stem.label;
		stemPt["kind"]= std::string(audioStemKindToString(stem.kind));
		stemPt["deviceName"]= stem.deviceName;
		stemPt["file"]= stem.file;
		stemPt["sampleRate"]= static_cast<int64_t>(stem.sampleRate);
		stemPt["channelCount"]= static_cast<int64_t>(stem.channelCount);
		stemPt["sampleFormat"]= std::string(audioSampleKindToString(stem.sampleKind));
		stemPt["frameCount"]= static_cast<int64_t>(stem.frameCount);

		configuru::Config anchors= configuru::Config::array();
		for (const AudioStemAnchor& anchor : stem.anchors)
		{
			configuru::Config pair= configuru::Config::array();
			pair.push_back(static_cast<int64_t>(anchor.frameIndex));
			pair.push_back(static_cast<int64_t>(anchor.timeUs));
			anchors.push_back(pair);
		}
		stemPt["anchors"]= anchors;

		stems.push_back(stemPt);
	}
	pt["stems"]= stems;

	return pt;
}

bool AudioIndex::writeToFile(const std::filesystem::path& path) const
{
	std::filesystem::path tempPath= path;
	tempPath+= ".tmp";

	std::error_code ec;
	std::filesystem::create_directories(path.parent_path(), ec);

	{
		std::ofstream file(tempPath, std::ios::binary | std::ios::trunc);
		if (!file.is_open())
		{
			MIKAN_MT_LOG_ERROR("AudioIndex::writeToFile") << "Could not open " << tempPath;
			return false;
		}

		file << configuru::dump_string(toConfig(), configuru::JSON);
		file.close();
		if (!file)
		{
			MIKAN_MT_LOG_ERROR("AudioIndex::writeToFile") << "Could not write " << tempPath;
			std::filesystem::remove(tempPath, ec);
			return false;
		}
	}

	std::filesystem::rename(tempPath, path, ec);
	if (ec)
	{
		MIKAN_MT_LOG_ERROR("AudioIndex::writeToFile")
			<< "Could not move " << tempPath << " into place: " << ec.message();
		std::filesystem::remove(tempPath, ec);
		return false;
	}

	return true;
}
