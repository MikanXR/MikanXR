#include "FrameMap.h"
#include "Logger.h"
#include "PathUtils.h"

#include <fstream>
#include <system_error>
#include <utility>

std::filesystem::path FrameMap::sidecarPathForCapture(const std::filesystem::path& capturePath)
{
	return capturePath.parent_path() / (capturePath.stem().string() + ".frames.json");
}

bool FrameMap::loadFromFile(const std::filesystem::path& path)
{
	clear();

	const std::filesystem::path absPath= PathUtils::resolveProjectResource(path);
	if (absPath.empty())
	{
		MIKAN_MT_LOG_ERROR("FrameMap::loadFromFile") << "Frame map file does not exist: " << path;
		return false;
	}

	try
	{
		const configuru::Config pt= configuru::parse_file(absPath.string(), configuru::JSON);
		return loadFromJSON(pt);
	}
	catch (std::exception& e)
	{
		MIKAN_MT_LOG_ERROR("FrameMap::loadFromFile") << "Failed to parse frame map: " << absPath << " - " << e.what();
		clear();
		return false;
	}
}

bool FrameMap::loadFromJSON(const configuru::Config& pt)
{
	clear();

	if (!pt.is_object())
	{
		MIKAN_MT_LOG_ERROR("FrameMap::loadFromJSON") << "Frame map root is not an object";
		return false;
	}

	if (!pt.has_key("format") || !pt["format"].is_string() || pt["format"].as_string() != k_formatName)
	{
		MIKAN_MT_LOG_ERROR("FrameMap::loadFromJSON") << "Frame map format is missing or not " << k_formatName;
		return false;
	}

	if (!pt.has_key("version") || !pt["version"].is_int())
	{
		MIKAN_MT_LOG_ERROR("FrameMap::loadFromJSON") << "Frame map version is missing";
		return false;
	}

	const int version= pt["version"].as_integer<int>();
	if (version != k_version)
	{
		MIKAN_MT_LOG_ERROR("FrameMap::loadFromJSON") << "Frame map version " << version << " is not " << k_version;
		return false;
	}

	if (!pt.has_key("session_id") || !pt["session_id"].is_string() || pt["session_id"].as_string().empty())
	{
		MIKAN_MT_LOG_ERROR("FrameMap::loadFromJSON") << "Frame map session_id is missing";
		return false;
	}

	if (!pt.has_key("frame_indices") || !pt["frame_indices"].is_array())
	{
		MIKAN_MT_LOG_ERROR("FrameMap::loadFromJSON") << "Frame map frame_indices array is missing";
		return false;
	}

	std::vector<int64_t> frameIndices;
	frameIndices.reserve(pt["frame_indices"].array_size());
	for (const configuru::Config& element : pt["frame_indices"].as_array())
	{
		if (!element.is_int())
		{
			MIKAN_MT_LOG_ERROR("FrameMap::loadFromJSON")
				<< "Frame map entry " << frameIndices.size() << " is not an integer";
			return false;
		}

		frameIndices.push_back(element.as_integer<int64_t>());
	}

	m_sessionId= pt["session_id"].as_string();
	m_frameIndices= std::move(frameIndices);
	m_bIsLoaded= true;
	return true;
}

void FrameMap::clear()
{
	m_sessionId.clear();
	m_frameIndices.clear();
	m_bIsLoaded= false;
}

bool FrameMap::findRecord(int64_t frameIndex, size_t& outRecordIndex) const
{
	// A scan, since nothing in the file promises the indices ascend
	for (size_t recordIndex= 0; recordIndex < m_frameIndices.size(); ++recordIndex)
	{
		if (m_frameIndices[recordIndex] == frameIndex)
		{
			outRecordIndex= recordIndex;
			return true;
		}
	}

	return false;
}

// -- FrameMapWriter -----
FrameMapWriter::FrameMapWriter(const std::string& sessionId)
	: m_sessionId(sessionId)
{
}

void FrameMapWriter::append(int64_t frameIndex) { m_frameIndices.push_back(frameIndex); }

configuru::Config FrameMapWriter::toConfig() const
{
	configuru::Config pt= configuru::Config::object();
	pt["format"]= FrameMap::k_formatName;
	pt["version"]= static_cast<int64_t>(FrameMap::k_version);
	pt["session_id"]= m_sessionId;

	configuru::Config frameIndices= configuru::Config::array();
	for (const int64_t frameIndex : m_frameIndices)
	{
		frameIndices.push_back(static_cast<int64_t>(frameIndex));
	}
	pt["frame_indices"]= frameIndices;

	return pt;
}

bool FrameMapWriter::writeToFile(const std::filesystem::path& path) const
{
	const std::filesystem::path tempPath= path.string() + ".tmp";

	std::error_code ec;
	std::filesystem::create_directories(path.parent_path(), ec);

	{
		std::ofstream file(tempPath, std::ios::binary | std::ios::trunc);
		if (!file.is_open())
		{
			MIKAN_MT_LOG_ERROR("FrameMapWriter::writeToFile") << "Could not open " << tempPath;
			return false;
		}

		file << configuru::dump_string(toConfig(), configuru::JSON);
		file.close();
		if (!file)
		{
			MIKAN_MT_LOG_ERROR("FrameMapWriter::writeToFile") << "Could not write " << tempPath;
			std::filesystem::remove(tempPath, ec);
			return false;
		}
	}

	std::filesystem::rename(tempPath, path, ec);
	if (ec)
	{
		MIKAN_MT_LOG_ERROR("FrameMapWriter::writeToFile")
			<< "Could not move " << tempPath << " into place: " << ec.message();
		std::filesystem::remove(tempPath, ec);
		return false;
	}

	return true;
}
