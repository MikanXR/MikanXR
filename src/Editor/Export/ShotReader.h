#pragma once

#include "ShotExport.h"

#include <filesystem>
#include <string>
#include <vector>

// What the editor replays of one shot: its plate, its camera track and the stage that track was carried out of, and
// its lens
struct ShotReplayManifest
{
	std::filesystem::path shotFolder;
	std::filesystem::path platePath;
	// World space, a record per plate frame
	std::filesystem::path cameraTrackPath;
	ShotLens lens;
	ShotCamera camera;
	double frameRate= 0.0;
	std::string sceneName;
};

// The reader of a shot folder's shot.json for replay in the editor
namespace ShotReader
{
// Whether the file is named shot.json, which is all that tells a shot manifest from any other JSON file before it is
// read
bool isShotManifestPath(const std::filesystem::path& path);
// shot.json parsed whole, refused unless it is a manifest of the format and version this editor writes
bool parseShotManifest(const std::filesystem::path& shotManifestPath, configuru::Config& outConfig,
					   std::string& outError);
// Reads shot.json, refusing a file of another format or version and a shot recorded before shot.json carried the
// camera's stage. The plate and camera track paths are resolved against the shot folder and checked to exist.
bool readShotReplayManifest(const std::filesystem::path& shotManifestPath, ShotReplayManifest& outManifest,
							std::string& outError);
} // namespace ShotReader
