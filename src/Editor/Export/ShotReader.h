#pragma once

#include "ShotExport.h"

#include <filesystem>
#include <string>
#include <vector>

// What the editor replays of one shot: its plate, its camera track and the stage that track was carried out of, and
// its lens with the keys it changed on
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

// A mesh of the shot as the occlusion matte renders it
struct ShotMatteMesh
{
	std::string name;
	// The GLB, resolved against the shot folder
	std::filesystem::path path;
	// Mesh local to the editor's world
	glm::mat4 worldTransform= glm::mat4(1.f);
};

// What the occlusion matte of one shot is built from
struct ShotMatteManifest
{
	std::filesystem::path shotFolder;
	std::filesystem::path platePath;
	// World space, a record per plate frame
	std::filesystem::path cameraTrackPath;
	std::vector<ShotMatteMesh> meshes;
};

// The reader of a shot folder's shot.json for replay in the editor and for the occlusion matte
namespace ShotReader
{
// Whether the file is named shot.json, which is all that tells a shot manifest from any other JSON file before it is
// read
bool isShotManifestPath(const std::filesystem::path& path);
// shot.json parsed whole, refused unless it is a manifest of the format and version this editor writes
bool parseShotManifest(const std::filesystem::path& shotManifestPath, configuru::Config& outConfig,
					   std::string& outError);
// A shot folder's shot.json, or the path itself when it names a shot.json. Empty for anything else.
std::filesystem::path findShotManifestPath(const std::filesystem::path& shotFolderOrManifest);

// Reads shot.json for the occlusion matte, refusing a file of another format or version and a shot with no meshes.
// The plate, the camera track and each mesh file are resolved against the shot folder and checked to exist.
bool readShotMatteManifest(const std::filesystem::path& shotManifestPath, ShotMatteManifest& outManifest,
						   std::string& outError);

// Reads shot.json, refusing a file of another format or version and a shot recorded before shot.json carried the
// camera's stage. The plate and camera track paths are resolved against the shot folder and checked to exist. Lens
// keys out of the writer's shape are dropped whole, leaving the lens as the shot began.
bool readShotReplayManifest(const std::filesystem::path& shotManifestPath, ShotReplayManifest& outManifest,
							std::string& outError);
} // namespace ShotReader
