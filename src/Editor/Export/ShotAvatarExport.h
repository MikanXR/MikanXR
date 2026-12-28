// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "AvatarTrack.h"

#include "glm/ext/matrix_float4x4.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

class FrameMap;
class PoseTrack;

// The avatars clients recorded during a shot, joined to the shot's camera track by the client frame each camera
// record's composite took from the track's client, and written into the shot folder: the avatar table as avatars.json
// and every avatar's records as avatars.bin. The uploads arrive after the shot has finished, so this runs on a worker
// each time one does, and logs through the thread safe macros.
class ShotAvatarExport
{
public:
	inline static const std::string k_formatName= "mikan-shot-avatars";
	static constexpr int k_version= 1;
	inline static const std::string k_trackExtension= ".mkavtrk";

	// Every uploaded avatar track of the shot, <shot folder>/avatars/*.mkavtrk, sorted by name
	static std::vector<std::filesystem::path> findShotTracks(const std::filesystem::path& shotFolder);
	// Reads a frame map from its bytes. False when it is missing or does not load.
	static bool loadFrameMap(const std::filesystem::path& path, FrameMap& outFrameMap);

	// Joins each track's records to every camera track record that served its client frame index, through the frame
	// map's array for the track's client. A map with no array for the client joins a record to the first camera
	// record holding its index as a frame index. A frame map whose record count differs from the camera track's joins
	// nothing and logs a warning, as does a track that does not load, which leaves out that track alone.
	void gather(const std::vector<std::filesystem::path>& trackPaths, const FrameMap& frameMap,
				const PoseTrack& cameraTrack);
	bool hasAvatars() const { return !m_avatars.empty(); }

	// Writes avatars.bin and then avatars.json into the shot folder, each through a temporary file, carrying each
	// root from stage space into the world through stageToWorld. An avatar's model is the shared folder's
	// avatars/<sha256>.vrm, named relative to the shot folder, when that file exists.
	bool write(const glm::mat4& stageToWorld, const std::filesystem::path& shotFolder,
			   const std::filesystem::path& sharedFolder, std::string& outError) const;

private:
	// One table entry of one track with at least one joined record
	struct ShotAvatar
	{
		size_t trackIndex= 0;
		size_t tableIndex= 0;
		// The entry's name made unique across the shot
		std::string name;
		// The track's record per joined camera record, in time order
		std::vector<size_t> recordIndices;
		std::vector<int64_t> timesUs;
	};

	bool writeTable(const std::filesystem::path& shotFolder, const std::filesystem::path& sharedFolder,
					std::string& outError) const;
	bool writeRecords(const glm::mat4& stageToWorld, const std::filesystem::path& shotFolder,
					  std::string& outError) const;

	std::vector<AvatarTrack> m_tracks;
	std::vector<ShotAvatar> m_avatars;
};
