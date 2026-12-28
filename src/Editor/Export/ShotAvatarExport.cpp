// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "ShotAvatarExport.h"
#include "FrameMap.h"
#include "Logger.h"
#include "PoseTrack.h"
#include "ShotExport.h"

#include <configuru.hpp>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <system_error>
#include <unordered_map>

namespace
{
// The camera track records an index joins, in record order
using RecordsByIndex= std::unordered_map<int64_t, std::vector<size_t>>;

// The model is named by the hash, so only a well formed one may name a file
bool isModelSha256(const std::string& sha256)
{
	return sha256.size() == 64
		   && std::all_of(sha256.begin(), sha256.end(),
						  [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

bool readFileBytes(const std::filesystem::path& path, std::vector<uint8_t>& outBytes)
{
	std::ifstream file(path, std::ios::binary);
	if (!file.is_open())
		return false;

	outBytes.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
	return !file.bad();
}

configuru::Config stringListToConfig(const std::vector<std::string>& values)
{
	configuru::Config list= configuru::Config::array();
	for (const std::string& value : values)
		list.push_back(value);
	return list;
}

size_t avatarRecordBytes(const AvatarTrackAvatar& avatar)
{
	return sizeof(int64_t)
		   + sizeof(float)
				 * (AvatarTrack::k_rootTransformFloats + AvatarTrack::k_floatsPerJoint * avatar.jointNames.size()
					+ avatar.morphTargetNames.size());
}
} // namespace

std::vector<std::filesystem::path> ShotAvatarExport::findShotTracks(const std::filesystem::path& shotFolder)
{
	std::vector<std::filesystem::path> trackPaths;
	const std::filesystem::path avatarsFolder= shotFolder / ShotExport::k_avatarsFolderName;
	std::error_code ec;
	if (!std::filesystem::is_directory(avatarsFolder, ec))
		return trackPaths;

	for (std::filesystem::directory_iterator it(avatarsFolder, ec), end; !ec && it != end; it.increment(ec))
	{
		// An upload still streaming is a hidden extensionless file, so it is never picked up
		if (it->is_regular_file(ec) && it->path().extension() == k_trackExtension)
		{
			trackPaths.push_back(it->path());
		}
	}

	std::sort(trackPaths.begin(), trackPaths.end());
	return trackPaths;
}

bool ShotAvatarExport::loadFrameMap(const std::filesystem::path& path, FrameMap& outFrameMap)
{
	std::vector<uint8_t> bytes;
	std::error_code ec;
	if (!std::filesystem::is_regular_file(path, ec) || !readFileBytes(path, bytes))
		return false;

	try
	{
		const std::string text(bytes.begin(), bytes.end());
		return outFrameMap.loadFromJSON(configuru::parse_string(text.c_str(), configuru::JSON, "frame map"));
	}
	catch (std::exception&)
	{
		return false;
	}
}

void ShotAvatarExport::gather(const std::vector<std::filesystem::path>& trackPaths, const FrameMap& frameMap,
							  const PoseTrack& cameraTrack)
{
	m_tracks.clear();
	m_avatars.clear();

	if (trackPaths.empty())
		return;

	if (frameMap.getRecordCount() != cameraTrack.getFrameCount())
	{
		MIKAN_MT_LOG_WARNING("ShotAvatarExport")
			<< "Left the shot's avatars out: its frame map holds " << frameMap.getRecordCount()
			<< " records and its camera track " << cameraTrack.getFrameCount();
		return;
	}

	// The track's frames are sorted by time, so a frame's position in it is its place in time
	std::vector<size_t> positionByRecord(cameraTrack.getFrameCount(), 0);
	for (size_t position= 0; position < cameraTrack.getFrameCount(); ++position)
	{
		const size_t recordIndex= cameraTrack.getFrame(position).fileIndex;
		if (recordIndex < positionByRecord.size())
			positionByRecord[recordIndex]= position;
	}

	// Without a client's own array, a pose joins the first record holding its index as a frame index, as in
	// FrameMap::findRecord
	RecordsByIndex recordsByFrameIndex;
	for (size_t recordIndex= 0; recordIndex < frameMap.getRecordCount(); ++recordIndex)
		recordsByFrameIndex.emplace(frameMap.getFrameIndex(recordIndex), std::vector<size_t>{recordIndex});

	std::set<std::string> takenNames;
	for (const std::filesystem::path& trackPath : trackPaths)
	{
		std::vector<uint8_t> bytes;
		AvatarTrack avatarTrack;
		if (!readFileBytes(trackPath, bytes) || !avatarTrack.loadFromBytes(std::move(bytes)))
		{
			MIKAN_MT_LOG_WARNING("ShotAvatarExport")
				<< "Left the avatar track " << trackPath.filename().string() << " out: it does not load";
			continue;
		}

		// With the client's own array, a pose joins every record that served its client frame, and a client frame
		// no record served joins none
		RecordsByIndex recordsByClientFrameIndex;
		const RecordsByIndex* recordsByIndex= &recordsByFrameIndex;
		if (const std::vector<int64_t>* clientFrameIndices= frameMap.findClientFrameIndices(avatarTrack.getClientId()))
		{
			for (size_t recordIndex= 0; recordIndex < clientFrameIndices->size(); ++recordIndex)
			{
				const int64_t clientFrameIndex= (*clientFrameIndices)[recordIndex];
				if (clientFrameIndex >= 0)
					recordsByClientFrameIndex[clientFrameIndex].push_back(recordIndex);
			}
			recordsByIndex= &recordsByClientFrameIndex;
		}

		// Per table entry, the track's record per camera track position. A later record on the same
		// position replaces an earlier one.
		std::vector<std::map<size_t, size_t>> joinedRecords(avatarTrack.getAvatars().size());
		for (size_t recordIndex= 0; recordIndex < avatarTrack.getRecordCount(); ++recordIndex)
		{
			const AvatarTrackRecord& record= avatarTrack.getRecord(recordIndex);
			const auto poseRecordsIt= recordsByIndex->find(record.clientFrameIndex);
			if (poseRecordsIt == recordsByIndex->end())
				continue;

			for (const size_t poseRecordIndex : poseRecordsIt->second)
				joinedRecords[record.avatarIndex][positionByRecord[poseRecordIndex]]= recordIndex;
		}

		const size_t trackIndex= m_tracks.size();
		for (size_t tableIndex= 0; tableIndex < joinedRecords.size(); ++tableIndex)
		{
			if (joinedRecords[tableIndex].empty())
				continue;

			const AvatarTrackAvatar& entry= avatarTrack.getAvatars()[tableIndex];

			ShotAvatar avatar;
			avatar.trackIndex= trackIndex;
			avatar.tableIndex= tableIndex;
			avatar.name= entry.name;
			for (int suffix= 2; takenNames.count(avatar.name) > 0; ++suffix)
				avatar.name= entry.name + "_" + std::to_string(suffix);
			takenNames.insert(avatar.name);

			for (const auto& joined : joinedRecords[tableIndex])
			{
				avatar.timesUs.push_back(cameraTrack.getFrame(joined.first).timeUs);
				avatar.recordIndices.push_back(joined.second);
			}

			m_avatars.push_back(std::move(avatar));
		}

		m_tracks.push_back(std::move(avatarTrack));
	}
}

bool ShotAvatarExport::write(const glm::mat4& stageToWorld, const std::filesystem::path& shotFolder,
							 const std::filesystem::path& sharedFolder, std::string& outError) const
{
	// The table is written last, so a table always names records that are there
	return writeRecords(stageToWorld, shotFolder, outError) && writeTable(shotFolder, sharedFolder, outError);
}

bool ShotAvatarExport::writeTable(const std::filesystem::path& shotFolder, const std::filesystem::path& sharedFolder,
								  std::string& outError) const
{
	configuru::Config avatars= configuru::Config::array();
	uint64_t recordOffset= 0;
	for (const ShotAvatar& avatar : m_avatars)
	{
		const AvatarTrack& avatarTrack= m_tracks[avatar.trackIndex];
		const AvatarTrackAvatar& entry= avatarTrack.getAvatars()[avatar.tableIndex];

		configuru::Config jointParents= configuru::Config::array();
		for (const int parent : entry.jointParents)
			jointParents.push_back(static_cast<int64_t>(parent));

		configuru::Config restPose= configuru::Config::array();
		for (const float value : entry.restPose)
			restPose.push_back(static_cast<double>(value));

		configuru::Config avatarConfig= configuru::Config::object();
		avatarConfig["name"]= avatar.name;
		avatarConfig["client_id"]= avatarTrack.getClientId();
		avatarConfig["model_sha256"]= entry.modelSha256;
		// A restricted avatar's model is never uploaded
		if (isModelSha256(entry.modelSha256))
		{
			const std::string modelFileName= entry.modelSha256 + ".vrm";
			std::error_code ec;
			if (std::filesystem::is_regular_file(sharedFolder / ShotExport::k_avatarsFolderName / modelFileName, ec))
			{
				avatarConfig["model"]= "../" + ShotExport::k_sharedFolderName + "/" + ShotExport::k_avatarsFolderName
									   + "/" + modelFileName;
			}
		}
		avatarConfig["joint_names"]= stringListToConfig(entry.jointNames);
		avatarConfig["joint_parents"]= jointParents;
		avatarConfig["rest_pose"]= restPose;
		avatarConfig["morph_target_names"]= stringListToConfig(entry.morphTargetNames);
		avatarConfig["record_count"]= static_cast<int64_t>(avatar.recordIndices.size());
		avatarConfig["record_offset"]= static_cast<int64_t>(recordOffset);
		avatars.push_back(avatarConfig);

		recordOffset+= (uint64_t)avatarRecordBytes(entry) * avatar.recordIndices.size();
	}

	configuru::Config pt= configuru::Config::object();
	pt["format"]= k_formatName;
	pt["version"]= static_cast<int64_t>(k_version);
	pt["avatars"]= avatars;

	return ShotExport::writeJsonFileAtomically(shotFolder / ShotExport::k_avatarTableFileName, pt, outError);
}

bool ShotAvatarExport::writeRecords(const glm::mat4& stageToWorld, const std::filesystem::path& shotFolder,
									std::string& outError) const
{
	// Little endian on disk, as on every platform the editor builds for
	std::vector<uint8_t> fileBytes;
	std::vector<uint8_t> recordBytes;
	for (const ShotAvatar& avatar : m_avatars)
	{
		const AvatarTrack& avatarTrack= m_tracks[avatar.trackIndex];
		const AvatarTrackAvatar& entry= avatarTrack.getAvatars()[avatar.tableIndex];
		const size_t jointFloats= AvatarTrack::k_floatsPerJoint * entry.jointNames.size();
		const size_t morphFloats= entry.morphTargetNames.size();
		recordBytes.resize(avatarRecordBytes(entry));

		for (size_t joinedIndex= 0; joinedIndex < avatar.recordIndices.size(); ++joinedIndex)
		{
			const AvatarTrackRecord& record= avatarTrack.getRecord(avatar.recordIndices[joinedIndex]);
			const glm::mat4 rootToWorld= stageToWorld * record.rootTransform;

			uint8_t* cursor= recordBytes.data();
			std::memcpy(cursor, &avatar.timesUs[joinedIndex], sizeof(int64_t));
			cursor+= sizeof(int64_t);

			// Element [row][column] of the file's row-major layout is glm's [column][row]
			for (int row= 0; row < 4; ++row)
			{
				for (int column= 0; column < 4; ++column)
				{
					const float value= rootToWorld[column][row];
					std::memcpy(cursor, &value, sizeof(float));
					cursor+= sizeof(float);
				}
			}

			if (jointFloats > 0)
			{
				std::memcpy(cursor, record.jointPoses, sizeof(float) * jointFloats);
				cursor+= sizeof(float) * jointFloats;
			}
			if (morphFloats > 0)
			{
				std::memcpy(cursor, record.morphWeights, sizeof(float) * morphFloats);
			}

			fileBytes.insert(fileBytes.end(), recordBytes.begin(), recordBytes.end());
		}
	}

	return ShotExport::writeFileAtomically(shotFolder / ShotExport::k_avatarRecordsFileName, fileBytes.data(),
										   fileBytes.size(), outError);
}
