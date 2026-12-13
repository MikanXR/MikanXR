#include "AvatarTrack.h"
#include "Logger.h"
#include "PathUtils.h"

#include "glm/gtc/type_ptr.hpp"
#include "glm/matrix.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstring>
#include <exception>
#include <fstream>
#include <system_error>
#include <utility>

namespace
{
constexpr char k_magic[8]= {'M', 'K', 'A', 'V', 'T', 'R', 'K', '\0'};
constexpr size_t k_versionOffset= 8;
constexpr size_t k_trailerOffsetOffset= 16;
// avatar_index, frame_index
constexpr size_t k_recordHeaderBytes= sizeof(int32_t) + sizeof(int64_t);
const char* k_trackSidecarInfix= ".avatars.";
const char* k_trackSidecarExtension= ".bin";

// The file is little endian, as is every platform the editor builds for
template <typename t_value>
t_value readValue(const std::vector<uint8_t>& bytes, size_t offset)
{
	t_value value;
	std::memcpy(&value, bytes.data() + offset, sizeof(t_value));
	return value;
}

bool readStringList(const nlohmann::json& value, std::vector<std::string>& outList)
{
	if (!value.is_array())
		return false;

	outList.clear();
	for (const nlohmann::json& element : value)
	{
		if (!element.is_string())
			return false;
		outList.push_back(element.get<std::string>());
	}

	return true;
}
} // namespace

// -- Sidecar paths -----
std::string AvatarTrack::sanitizeClientName(const std::string& clientName)
{
	std::string result= clientName;
	for (char& c : result)
	{
		const bool bAllowed= (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.'
							 || c == '_' || c == '-';
		if (!bAllowed)
			c= '_';
	}

	return result;
}

std::filesystem::path AvatarTrack::trackSidecarPathForCapture(const std::filesystem::path& capturePath,
															  const std::string& clientName)
{
	return capturePath.parent_path()
		   / (capturePath.stem().string() + k_trackSidecarInfix + sanitizeClientName(clientName)
			  + k_trackSidecarExtension);
}

std::filesystem::path AvatarTrack::modelSidecarPathForCapture(const std::filesystem::path& capturePath,
															  const std::string& modelSha256)
{
	return capturePath.parent_path() / (capturePath.stem().string() + ".avatar." + modelSha256 + ".vrm");
}

std::vector<std::filesystem::path> AvatarTrack::findTrackSidecarsForCapture(const std::filesystem::path& capturePath)
{
	std::vector<std::filesystem::path> sidecarPaths;

	const std::string prefix= capturePath.stem().string() + k_trackSidecarInfix;
	const std::string suffix= k_trackSidecarExtension;

	std::error_code ec;
	std::filesystem::directory_iterator dirIt(capturePath.parent_path(), ec);
	if (ec)
		return sidecarPaths;

	for (const std::filesystem::directory_entry& entry : dirIt)
	{
		if (!entry.is_regular_file(ec))
			continue;

		// At least one character of client name between the two
		const std::string fileName= entry.path().filename().string();
		if (fileName.size() > prefix.size() + suffix.size() && fileName.compare(0, prefix.size(), prefix) == 0
			&& fileName.compare(fileName.size() - suffix.size(), suffix.size(), suffix) == 0)
		{
			sidecarPaths.push_back(entry.path());
		}
	}

	std::sort(sidecarPaths.begin(), sidecarPaths.end());
	return sidecarPaths;
}

// -- AvatarTrack -----
bool AvatarTrack::loadFromFile(const std::filesystem::path& path)
{
	clear();

	const std::filesystem::path absPath= PathUtils::resolveProjectResource(path);
	if (absPath.empty())
	{
		MIKAN_MT_LOG_ERROR("AvatarTrack::loadFromFile") << "Avatar track file does not exist: " << path;
		return false;
	}

	std::ifstream file(absPath, std::ios::binary | std::ios::ate);
	if (!file.is_open())
	{
		MIKAN_MT_LOG_ERROR("AvatarTrack::loadFromFile") << "Could not open " << absPath;
		return false;
	}

	const std::streamoff fileSize= file.tellg();
	std::vector<uint8_t> bytes(fileSize > 0 ? static_cast<size_t>(fileSize) : 0);
	file.seekg(0);
	if (!bytes.empty())
	{
		file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
	}
	if (!file)
	{
		MIKAN_MT_LOG_ERROR("AvatarTrack::loadFromFile") << "Could not read " << absPath;
		return false;
	}

	return loadFromBytes(std::move(bytes));
}

bool AvatarTrack::loadFromBytes(std::vector<uint8_t> bytes)
{
	clear();
	m_bytes= std::move(bytes);

	if (m_bytes.size() < k_preambleBytes || std::memcmp(m_bytes.data(), k_magic, sizeof(k_magic)) != 0)
	{
		MIKAN_MT_LOG_ERROR("AvatarTrack::loadFromBytes") << "Not a " << k_formatName << " file";
		clear();
		return false;
	}

	const uint32_t version= readValue<uint32_t>(m_bytes, k_versionOffset);
	if (version != k_version)
	{
		MIKAN_MT_LOG_ERROR("AvatarTrack::loadFromBytes")
			<< "Avatar track version " << version << " is not " << k_version;
		clear();
		return false;
	}

	// A buffer the client never closed still holds 0 here
	const uint64_t trailerOffset= readValue<uint64_t>(m_bytes, k_trailerOffsetOffset);
	if (trailerOffset == 0)
	{
		MIKAN_MT_LOG_ERROR("AvatarTrack::loadFromBytes") << "Avatar track has no trailer, it was never closed";
		clear();
		return false;
	}
	if (trailerOffset < k_preambleBytes || trailerOffset >= m_bytes.size())
	{
		MIKAN_MT_LOG_ERROR("AvatarTrack::loadFromBytes") << "Avatar track trailer offset " << trailerOffset
														 << " is outside the file's " << m_bytes.size() << " bytes";
		clear();
		return false;
	}

	// The trailer first, since the records are checked against its avatar table
	if (!parseTrailer(static_cast<size_t>(trailerOffset)) || !parseRecords(static_cast<size_t>(trailerOffset)))
	{
		clear();
		return false;
	}

	if (m_trailerRecordCount != m_records.size())
	{
		MIKAN_MT_LOG_ERROR("AvatarTrack::loadFromBytes") << "Avatar track trailer counts " << m_trailerRecordCount
														 << " records, the file holds " << m_records.size();
		clear();
		return false;
	}

	m_bIsLoaded= true;
	return true;
}

void AvatarTrack::clear()
{
	m_bytes.clear();
	m_recordingId.clear();
	m_clientId.clear();
	m_avatars.clear();
	m_records.clear();
	m_trailerRecordCount= 0;
	m_bIsLoaded= false;
}

bool AvatarTrack::parseTrailer(size_t trailerOffset)
{
	const nlohmann::json trailer= nlohmann::json::parse(m_bytes.begin() + trailerOffset, m_bytes.end(), nullptr, false);
	if (trailer.is_discarded() || !trailer.is_object())
	{
		MIKAN_MT_LOG_ERROR("AvatarTrack::parseTrailer") << "Avatar track trailer is not a JSON object";
		return false;
	}

	try
	{
		if (trailer.value("format", std::string()) != k_formatName)
		{
			MIKAN_MT_LOG_ERROR("AvatarTrack::parseTrailer")
				<< "Avatar track trailer format is missing or not " << k_formatName;
			return false;
		}
		if (!trailer.contains("version") || !trailer["version"].is_number_integer()
			|| trailer["version"].get<int64_t>() != static_cast<int64_t>(k_version))
		{
			MIKAN_MT_LOG_ERROR("AvatarTrack::parseTrailer")
				<< "Avatar track trailer version is missing or not " << k_version;
			return false;
		}
		if (!trailer.contains("recording_id") || !trailer["recording_id"].is_string() || !trailer.contains("client_id")
			|| !trailer["client_id"].is_string())
		{
			MIKAN_MT_LOG_ERROR("AvatarTrack::parseTrailer")
				<< "Avatar track trailer recording_id or client_id is missing";
			return false;
		}
		if (!trailer.contains("record_count") || !trailer["record_count"].is_number_unsigned())
		{
			MIKAN_MT_LOG_ERROR("AvatarTrack::parseTrailer") << "Avatar track trailer record_count is missing";
			return false;
		}
		if (!trailer.contains("avatars") || !trailer["avatars"].is_array())
		{
			MIKAN_MT_LOG_ERROR("AvatarTrack::parseTrailer") << "Avatar track trailer avatars array is missing";
			return false;
		}

		std::vector<AvatarTrackAvatar> avatars;
		for (const nlohmann::json& element : trailer["avatars"])
		{
			const size_t avatarIndex= avatars.size();
			AvatarTrackAvatar avatar;
			bool bValid= element.is_object() && element.contains("id") && element["id"].is_number_integer()
						 && element.contains("name") && element["name"].is_string() && element.contains("model_sha256")
						 && element["model_sha256"].is_string() && element.contains("joint_names")
						 && readStringList(element["joint_names"], avatar.jointNames)
						 && element.contains("morph_target_names")
						 && readStringList(element["morph_target_names"], avatar.morphTargetNames)
						 && element.contains("joint_parents") && element["joint_parents"].is_array()
						 && element.contains("rest_pose") && element["rest_pose"].is_array();
			if (bValid)
			{
				avatar.clientAvatarId= element["id"].get<int>();
				avatar.name= element["name"].get<std::string>();
				avatar.modelSha256= element["model_sha256"].get<std::string>();
				for (const nlohmann::json& parent : element["joint_parents"])
				{
					bValid&= parent.is_number_integer();
					if (bValid)
						avatar.jointParents.push_back(parent.get<int>());
				}
				for (const nlohmann::json& value : element["rest_pose"])
				{
					bValid&= value.is_number();
					if (bValid)
						avatar.restPose.push_back(value.get<float>());
				}
			}

			// Every per-joint list has to agree with the joint names, which fix the record layout
			const size_t jointCount= avatar.jointNames.size();
			if (!bValid || avatar.jointParents.size() != jointCount
				|| avatar.restPose.size() != k_floatsPerJoint * jointCount)
			{
				MIKAN_MT_LOG_ERROR("AvatarTrack::parseTrailer")
					<< "Avatar track avatar " << avatarIndex << " is malformed";
				return false;
			}

			avatars.push_back(std::move(avatar));
		}

		m_recordingId= trailer["recording_id"].get<std::string>();
		m_clientId= trailer["client_id"].get<std::string>();
		m_trailerRecordCount= trailer["record_count"].get<uint64_t>();
		m_avatars= std::move(avatars);
	}
	catch (const std::exception& e)
	{
		MIKAN_MT_LOG_ERROR("AvatarTrack::parseTrailer") << "Avatar track trailer is malformed: " << e.what();
		return false;
	}

	return true;
}

bool AvatarTrack::parseRecords(size_t trailerOffset)
{
	// Counted before any record is kept, so the records vector is one allocation
	size_t recordCount= 0;
	for (int pass= 0; pass < 2; ++pass)
	{
		if (pass == 1)
		{
			m_records.reserve(recordCount);
		}

		size_t offset= k_preambleBytes;
		while (offset < trailerOffset)
		{
			if (trailerOffset - offset < sizeof(uint32_t))
			{
				MIKAN_MT_LOG_ERROR("AvatarTrack::parseRecords")
					<< "Avatar track record at " << offset << " overruns the trailer";
				return false;
			}

			const uint32_t recordBytes= readValue<uint32_t>(m_bytes, offset);
			const size_t bodyOffset= offset + sizeof(uint32_t);
			if (recordBytes > trailerOffset - bodyOffset || recordBytes < k_recordHeaderBytes)
			{
				MIKAN_MT_LOG_ERROR("AvatarTrack::parseRecords")
					<< "Avatar track record at " << offset << " of " << recordBytes << " bytes overruns the trailer";
				return false;
			}

			const int32_t avatarIndex= readValue<int32_t>(m_bytes, bodyOffset);
			if (avatarIndex < 0 || static_cast<size_t>(avatarIndex) >= m_avatars.size())
			{
				MIKAN_MT_LOG_ERROR("AvatarTrack::parseRecords")
					<< "Avatar track record at " << offset << " names avatar " << avatarIndex << " of "
					<< m_avatars.size();
				return false;
			}

			const AvatarTrackAvatar& avatar= m_avatars[avatarIndex];
			const size_t jointFloats= k_floatsPerJoint * avatar.jointNames.size();
			const size_t morphFloats= avatar.morphTargetNames.size();
			const size_t expectedBytes=
				k_recordHeaderBytes + sizeof(float) * (k_rootTransformFloats + jointFloats + morphFloats);
			if (recordBytes != expectedBytes)
			{
				MIKAN_MT_LOG_ERROR("AvatarTrack::parseRecords")
					<< "Avatar track record at " << offset << " is " << recordBytes << " bytes, avatar " << avatarIndex
					<< " needs " << expectedBytes;
				return false;
			}

			if (pass == 0)
			{
				++recordCount;
			}
			else
			{
				const size_t rootOffset= bodyOffset + k_recordHeaderBytes;
				float rootRowMajor[k_rootTransformFloats];
				std::memcpy(rootRowMajor, m_bytes.data() + rootOffset, sizeof(rootRowMajor));

				// Every field sits at a multiple of four bytes from the buffer's start, so the floats are aligned
				const float* jointPoses=
					reinterpret_cast<const float*>(m_bytes.data() + rootOffset + sizeof(float) * k_rootTransformFloats);

				AvatarTrackRecord record;
				record.avatarIndex= avatarIndex;
				record.frameIndex= readValue<int64_t>(m_bytes, bodyOffset + sizeof(int32_t));
				record.rootTransform= glm::transpose(glm::make_mat4(rootRowMajor));
				record.jointPoses= jointPoses;
				record.morphWeights= jointPoses + jointFloats;
				m_records.push_back(record);
			}

			offset= bodyOffset + recordBytes;
		}
	}

	return true;
}
