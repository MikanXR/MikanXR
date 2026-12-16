#pragma once

#include "MatteTrack.h"
#include "OcclusionMatteBuilder.h"
#include "PoseTrack.h"
#include "ReconstructionTypes.h"
#include "ShotReader.h"

#include <configuru.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// The matte member of shot.json
struct ShotMatteInfo
{
	// The size of one label image
	int width= 0;
	int height= 0;
	// One label image per plate frame
	int64_t frameCount= 0;
	// Half width in video pixels of the band around each occluding contour the labels may change
	int bandPx= 0;
};

// Everything the occlusion matte of a shot is built from, loaded. matteMeshes point into meshes, so the sources are
// filled in place and never copied.
struct ShotMatteSources
{
	ShotMatteSources()= default;
	ShotMatteSources(const ShotMatteSources&)= delete;
	ShotMatteSources& operator=(const ShotMatteSources&)= delete;

	ShotMatteManifest manifest;
	// The shot's camera track: camera to world, a record per plate frame
	PoseTrack cameraTrack;
	std::vector<TriangleMesh> meshes;
	// Each mesh that held still, placed in the world by its manifest transform, the world the camera track's poses
	// are in
	std::vector<MatteMesh> matteMeshes;
	// The sidecar pair the editor plays, beside the plate: plate.matte.json and plate.matte.bin
	std::filesystem::path sidecarJsonPath;
};

// The occlusion matte of a take recorder shot: the inputs gathered from the shot folder, and the label images and
// manifest member written back into it
namespace ShotMatteExport
{
inline const std::string k_matteKey= "matte";
inline const std::string k_matteFolderName= "matte";
// The file name of the label image of a plate frame, the frame zero padded to six digits
inline const std::string k_labelFilePattern= "label_%06d.png";
// The byte a label image holds for removed, keep and added
constexpr MatteLabelValues k_labelImageValues= {0, 128, 255};

// Reads shot.json, the camera track and every mesh of the shot named by its folder or its shot.json
bool loadShotMatteSources(const std::filesystem::path& shotFolderOrManifest, ShotMatteSources& outSources,
						  std::string& outError);

// label_000042.png for plate frame 42
std::string makeLabelFileName(size_t plateFrame);
// Writes record n of the matte track as matte/label_<n>.png in the shot folder, an 8-bit single channel PNG holding
// k_labelImageValues, for every record. The images are written into a hidden sibling folder that then replaces any
// earlier matte folder whole.
bool writeLabelImages(const MatteTrackReader& reader, const std::filesystem::path& shotFolder, std::string& outError);

configuru::Config makeMatteConfig(const ShotMatteInfo& info);
// Copies the matte member of the shot.json on disk into a manifest config about to replace it. A file that has no
// matte member or does not parse leaves the config as it was.
void keepMatteMember(const std::filesystem::path& shotManifestPath, configuru::Config& inoutConfig);
// Rewrites shot.json with its matte member set to info, every other member kept as it was and in its place
bool writeMatteToShotManifest(const std::filesystem::path& shotManifestPath, const ShotMatteInfo& info,
							  std::string& outError);
} // namespace ShotMatteExport
