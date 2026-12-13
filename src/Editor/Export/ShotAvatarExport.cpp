#include "ShotAvatarExport.h"
#include "FrameMap.h"
#include "Logger.h"
#include "PoseTrack.h"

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
constexpr uint64_t k_modelCopyChunkBytes= 4 * 1024 * 1024;

// The model sidecar is named by the hash, so only a well formed one may name a file in the shot
bool isModelSha256(const std::string& sha256)
{
	return sha256.size() == 64
		   && std::all_of(sha256.begin(), sha256.end(),
						  [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

bool readAvatarSidecarBytes(const std::filesystem::path& path, std::vector<uint8_t>& outBytes)
{
	std::ifstream file(path, std::ios::binary);
	if (!file.is_open())
		return false;

	outBytes.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
	return !file.bad();
}

bool loadAvatarFrameMap(const std::filesystem::path& path, FrameMap& outFrameMap)
{
	std::vector<uint8_t> bytes;
	std::error_code ec;
	if (!std::filesystem::is_regular_file(path, ec) || !readAvatarSidecarBytes(path, bytes))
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

eShotExportState copyModelFile(const std::filesystem::path& source, const std::filesystem::path& destination,
							   const std::atomic<bool>& bCancel,
							   const std::function<void(uint64_t)>& onModelBytesCopied, std::string& outError)
{
	std::ifstream input(source, std::ios::binary);
	if (!input.is_open())
	{
		outError= "Could not open " + source.string();
		return eShotExportState::failed;
	}

	std::ofstream output(destination, std::ios::binary | std::ios::trunc);
	if (!output.is_open())
	{
		outError= "Could not create " + destination.string();
		return eShotExportState::failed;
	}

	std::vector<char> buffer((size_t)k_modelCopyChunkBytes);
	while (input)
	{
		if (bCancel.load())
			return eShotExportState::cancelled;

		input.read(buffer.data(), (std::streamsize)buffer.size());
		const std::streamsize readBytes= input.gcount();
		if (readBytes <= 0)
			break;

		output.write(buffer.data(), readBytes);
		if (!output)
		{
			outError= "Could not write " + destination.string();
			return eShotExportState::failed;
		}
		onModelBytesCopied((uint64_t)readBytes);
	}

	if (input.bad())
	{
		outError= "Could not read " + source.string();
		return eShotExportState::failed;
	}

	output.close();
	if (!output)
	{
		outError= "Could not write " + destination.string();
		return eShotExportState::failed;
	}

	return eShotExportState::succeeded;
}
} // namespace

void ShotAvatarExport::gather(const std::filesystem::path& capturePath, const PoseTrack& track)
{
	m_tracks.clear();
	m_avatars.clear();
	m_models.clear();

	const std::vector<std::filesystem::path> sidecarPaths= AvatarTrack::findTrackSidecarsForCapture(capturePath);
	if (sidecarPaths.empty())
		return;

	FrameMap frameMap;
	if (!loadAvatarFrameMap(FrameMap::sidecarPathForCapture(capturePath), frameMap))
	{
		MIKAN_MT_LOG_WARNING("ShotExporter")
			<< "Left the take's avatars out: it has no readable frame map to place them in time";
		return;
	}
	if (frameMap.getRecordCount() != track.getFrameCount())
	{
		MIKAN_MT_LOG_WARNING("ShotExporter")
			<< "Left the take's avatars out: its frame map holds " << frameMap.getRecordCount()
			<< " records and its pose track " << track.getFrameCount();
		return;
	}

	// The track's frames are sorted by time, so a frame's position in it is its place in time
	std::vector<size_t> positionByRecord(track.getFrameCount(), 0);
	for (size_t position= 0; position < track.getFrameCount(); ++position)
	{
		const size_t recordIndex= track.getFrame(position).fileIndex;
		if (recordIndex < positionByRecord.size())
			positionByRecord[recordIndex]= position;
	}

	// The first record holding a frame index wins, as in FrameMap::findRecord
	std::unordered_map<int64_t, size_t> recordByFrameIndex;
	for (size_t recordIndex= 0; recordIndex < frameMap.getRecordCount(); ++recordIndex)
		recordByFrameIndex.emplace(frameMap.getFrameIndex(recordIndex), recordIndex);

	std::set<std::string> takenNames;
	for (const std::filesystem::path& sidecarPath : sidecarPaths)
	{
		std::vector<uint8_t> bytes;
		AvatarTrack avatarTrack;
		if (!readAvatarSidecarBytes(sidecarPath, bytes) || !avatarTrack.loadFromBytes(std::move(bytes)))
		{
			MIKAN_MT_LOG_WARNING("ShotExporter")
				<< "Left the avatar track " << sidecarPath.filename().string() << " out: it does not load";
			continue;
		}

		// Per table entry, the track's record per pose track position. A later record on the same
		// position replaces an earlier one.
		std::vector<std::map<size_t, size_t>> joinedRecords(avatarTrack.getAvatars().size());
		for (size_t recordIndex= 0; recordIndex < avatarTrack.getRecordCount(); ++recordIndex)
		{
			const AvatarTrackRecord& record= avatarTrack.getRecord(recordIndex);
			const auto poseRecordIt= recordByFrameIndex.find(record.frameIndex);
			if (poseRecordIt == recordByFrameIndex.end())
				continue;

			joinedRecords[record.avatarIndex][positionByRecord[poseRecordIt->second]]= recordIndex;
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
				avatar.timesUs.push_back(track.getFrame(joined.first).timeUs);
				avatar.recordIndices.push_back(joined.second);
			}

			// A restricted avatar's model is never uploaded, so its sidecar may be absent
			const bool bModelListed=
				std::any_of(m_models.begin(), m_models.end(),
							[&entry](const ShotAvatarModel& model) { return model.sha256 == entry.modelSha256; });
			if (bModelListed)
			{
				avatar.bHasModel= true;
			}
			else if (isModelSha256(entry.modelSha256))
			{
				const std::filesystem::path modelPath=
					AvatarTrack::modelSidecarPathForCapture(capturePath, entry.modelSha256);
				std::error_code ec;
				if (std::filesystem::is_regular_file(modelPath, ec))
				{
					ShotAvatarModel model;
					model.sha256= entry.modelSha256;
					model.sourcePath= modelPath;
					const uintmax_t modelSize= std::filesystem::file_size(modelPath, ec);
					model.size= ec ? 0 : (uint64_t)modelSize;
					m_models.push_back(model);
					avatar.bHasModel= true;
				}
			}

			m_avatars.push_back(std::move(avatar));
		}

		m_tracks.push_back(std::move(avatarTrack));
	}
}

uint64_t ShotAvatarExport::getModelBytes() const
{
	uint64_t totalBytes= 0;
	for (const ShotAvatarModel& model : m_models)
		totalBytes+= model.size;
	return totalBytes;
}

eShotExportState ShotAvatarExport::write(const glm::mat4& takeToWorld, const std::filesystem::path& workingDir,
										 const std::atomic<bool>& bCancel,
										 const std::function<void(uint64_t)>& onModelBytesCopied,
										 std::string& outError) const
{
	if (!m_models.empty())
	{
		std::error_code ec;
		std::filesystem::create_directories(workingDir / k_modelsFolderName, ec);
		if (ec)
		{
			outError= "Could not create the avatars folder: " + ec.message();
			return eShotExportState::failed;
		}
	}

	for (const ShotAvatarModel& model : m_models)
	{
		const eShotExportState result=
			copyModelFile(model.sourcePath, workingDir / k_modelsFolderName / (model.sha256 + ".vrm"), bCancel,
						  onModelBytesCopied, outError);
		if (result != eShotExportState::succeeded)
			return result;
	}

	if (bCancel.load())
		return eShotExportState::cancelled;
	const eShotExportState result= writeRecords(takeToWorld, workingDir / k_recordsFileName, bCancel, outError);
	if (result != eShotExportState::succeeded)
		return result;

	if (bCancel.load())
		return eShotExportState::cancelled;
	return writeTable(workingDir / k_tableFileName, outError) ? eShotExportState::succeeded : eShotExportState::failed;
}

bool ShotAvatarExport::writeTable(const std::filesystem::path& path, std::string& outError) const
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
		if (avatar.bHasModel)
			avatarConfig["model"]= k_modelsFolderName + "/" + entry.modelSha256 + ".vrm";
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

	const std::string text= configuru::dump_string(pt, configuru::JSON);
	std::ofstream file(path, std::ios::binary | std::ios::trunc);
	if (!file.is_open())
	{
		outError= "Could not create " + path.string();
		return false;
	}

	file.write(text.data(), (std::streamsize)text.size());
	file.close();
	if (!file)
	{
		outError= "Could not write " + path.string();
		return false;
	}

	return true;
}

eShotExportState ShotAvatarExport::writeRecords(const glm::mat4& takeToWorld, const std::filesystem::path& path,
												const std::atomic<bool>& bCancel, std::string& outError) const
{
	std::ofstream file(path, std::ios::binary | std::ios::trunc);
	if (!file.is_open())
	{
		outError= "Could not create " + path.string();
		return eShotExportState::failed;
	}

	// Little endian on disk, as on every platform the editor builds for
	std::vector<uint8_t> recordBytes;
	for (const ShotAvatar& avatar : m_avatars)
	{
		if (bCancel.load())
			return eShotExportState::cancelled;

		const AvatarTrack& avatarTrack= m_tracks[avatar.trackIndex];
		const AvatarTrackAvatar& entry= avatarTrack.getAvatars()[avatar.tableIndex];
		const size_t jointFloats= AvatarTrack::k_floatsPerJoint * entry.jointNames.size();
		const size_t morphFloats= entry.morphTargetNames.size();
		recordBytes.resize(avatarRecordBytes(entry));

		for (size_t joinedIndex= 0; joinedIndex < avatar.recordIndices.size(); ++joinedIndex)
		{
			const AvatarTrackRecord& record= avatarTrack.getRecord(avatar.recordIndices[joinedIndex]);
			const glm::mat4 rootToWorld= takeToWorld * record.rootTransform;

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

			file.write(reinterpret_cast<const char*>(recordBytes.data()), (std::streamsize)recordBytes.size());
		}

		if (!file)
		{
			outError= "Could not write " + path.string();
			return eShotExportState::failed;
		}
	}

	file.close();
	if (!file)
	{
		outError= "Could not write " + path.string();
		return eShotExportState::failed;
	}

	return eShotExportState::succeeded;
}
