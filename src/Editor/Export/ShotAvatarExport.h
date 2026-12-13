#pragma once

#include "AvatarTrack.h"
#include "ShotExport.h"

#include "glm/ext/matrix_float4x4.hpp"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

class PoseTrack;

// The avatars clients recorded beside a take, joined to the take's pose track by compositor frame index and
// written into a shot: the avatar table as avatars.json, every avatar's records as avatars.bin, and each
// distinct model under avatars/. Runs on the exporter's worker, so it logs through the thread safe macros.
class ShotAvatarExport
{
public:
	inline static const std::string k_formatName= "mikan-shot-avatars";
	static constexpr int k_version= 1;
	inline static const std::string k_tableFileName= "avatars.json";
	inline static const std::string k_recordsFileName= "avatars.bin";
	inline static const std::string k_modelsFolderName= "avatars";

	// Reads the capture's avatar track and frame map sidecars and joins each record to the pose record holding
	// its frame index. A take with no frame map, or one whose record count differs from the track's, exports no
	// avatars and logs a warning, as does a track sidecar that does not load.
	void gather(const std::filesystem::path& capturePath, const PoseTrack& track);
	bool hasAvatars() const { return !m_avatars.empty(); }
	// The bytes of the model files the write copies
	uint64_t getModelBytes() const;

	// Writes the avatar members into workingDir, carrying each root into the world through takeToWorld.
	// Returns succeeded, failed with outError set, or cancelled once bCancel is seen.
	eShotExportState write(const glm::mat4& takeToWorld, const std::filesystem::path& workingDir,
						   const std::atomic<bool>& bCancel, const std::function<void(uint64_t)>& onModelBytesCopied,
						   std::string& outError) const;

private:
	// One table entry of one track with at least one joined record
	struct ShotAvatar
	{
		size_t trackIndex= 0;
		size_t tableIndex= 0;
		// The entry's name made unique across the shot
		std::string name;
		// The track's record per joined pose record, in time order
		std::vector<size_t> recordIndices;
		std::vector<int64_t> timesUs;
		bool bHasModel= false;
	};

	struct ShotAvatarModel
	{
		std::string sha256;
		std::filesystem::path sourcePath;
		uint64_t size= 0;
	};

	bool writeTable(const std::filesystem::path& path, std::string& outError) const;
	eShotExportState writeRecords(const glm::mat4& takeToWorld, const std::filesystem::path& path,
								  const std::atomic<bool>& bCancel, std::string& outError) const;

	std::vector<AvatarTrack> m_tracks;
	std::vector<ShotAvatar> m_avatars;
	std::vector<ShotAvatarModel> m_models;
};
