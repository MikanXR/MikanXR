#include "ShotReader.h"
#include "PathUtils.h"

#include <configuru.hpp>

#include <algorithm>
#include <cctype>
#include <system_error>

namespace
{
// The inverse of the writer's row major layout: 16 numbers, row by row
bool readRowMajorMatrix(const configuru::Config& values, glm::mat4& outMatrix)
{
	if (!values.is_array() || values.array_size() != 16)
		return false;

	for (int row= 0; row < 4; ++row)
	{
		for (int column= 0; column < 4; ++column)
		{
			const configuru::Config& value= values[row * 4 + column];
			if (!value.is_number())
				return false;
			outMatrix[column][row]= static_cast<float>(value.as_double());
		}
	}

	return true;
}

// A member file the manifest names, resolved against the shot folder and required to exist
bool readMemberPath(const configuru::Config& pt, const std::string& key, const std::filesystem::path& shotFolder,
					std::filesystem::path& outPath, std::string& outError)
{
	if (!pt.has_key(key) || !pt[key].is_string() || pt[key].as_string().empty())
	{
		outError= "shot.json names no " + key;
		return false;
	}

	outPath= (shotFolder / PathUtils::utf8ToPath(pt[key].as_string())).lexically_normal();
	std::error_code ec;
	if (!std::filesystem::is_regular_file(outPath, ec))
	{
		outError= "the shot's " + key + " file " + outPath.string() + " does not exist";
		return false;
	}

	return true;
}

// The lens keys as the writer lays them out, [plate frame, focus_distance, aperture_diameter_mm] in rising frame order
// from frame 0. Any key out of that shape refuses the whole list, so replay takes the lens as the shot began.
bool readLensKeys(const configuru::Config& values, std::vector<ShotLensKey>& outKeys)
{
	outKeys.clear();
	if (!values.is_array())
		return false;

	for (const configuru::Config& entry : values.as_array())
	{
		if (!entry.is_array() || entry.array_size() != 3 || !entry[0].is_int() || !entry[1].is_number()
			|| !entry[2].is_number())
		{
			outKeys.clear();
			return false;
		}

		ShotLensKey key;
		key.frameIndex= entry[0].as_integer<int64_t>();
		key.focusDistance= static_cast<float>(entry[1].as_double());
		key.apertureDiameterMM= static_cast<float>(entry[2].as_double());
		const bool bInOrder= outKeys.empty() ? key.frameIndex == 0 : key.frameIndex > outKeys.back().frameIndex;
		if (!bInOrder)
		{
			outKeys.clear();
			return false;
		}
		outKeys.push_back(key);
	}

	return true;
}
} // namespace

bool ShotReader::parseShotManifest(const std::filesystem::path& shotManifestPath, configuru::Config& outConfig,
								   std::string& outError)
{
	std::error_code ec;
	if (!std::filesystem::is_regular_file(shotManifestPath, ec))
	{
		outError= shotManifestPath.string() + " does not exist";
		return false;
	}

	try
	{
		outConfig= configuru::parse_file(shotManifestPath.string(), configuru::JSON);
	}
	catch (std::exception& e)
	{
		outError= shotManifestPath.string() + " is not readable JSON: " + e.what();
		return false;
	}

	if (!outConfig.is_object() || !outConfig.has_key("format") || !outConfig["format"].is_string()
		|| outConfig["format"].as_string() != ShotExport::k_formatName)
	{
		outError= shotManifestPath.string() + " is not a " + ShotExport::k_formatName + " manifest";
		return false;
	}
	if (!outConfig.has_key("version") || !outConfig["version"].is_int()
		|| outConfig["version"].as_integer<int>() != ShotExport::k_version)
	{
		outError= shotManifestPath.string() + " is not " + ShotExport::k_formatName + " version "
				  + std::to_string(ShotExport::k_version);
		return false;
	}

	return true;
}

bool ShotReader::isShotManifestPath(const std::filesystem::path& path)
{
	std::string filename= path.filename().string();
	std::transform(filename.begin(), filename.end(), filename.begin(),
				   [](unsigned char c) { return (char)std::tolower(c); });
	return filename == ShotExport::k_shotFileName;
}

std::filesystem::path ShotReader::findShotManifestPath(const std::filesystem::path& shotFolderOrManifest)
{
	std::error_code ec;
	if (std::filesystem::is_directory(shotFolderOrManifest, ec))
		return shotFolderOrManifest / ShotExport::k_shotFileName;
	if (isShotManifestPath(shotFolderOrManifest))
		return shotFolderOrManifest;

	return std::filesystem::path();
}

bool ShotReader::readCameraSetup(const configuru::Config& shotConfig, ShotCamera& outCamera)
{
	outCamera= ShotCamera();

	if (!shotConfig.is_object() || !shotConfig.has_key(ShotExport::k_cameraSetupKey))
		return false;

	const configuru::Config& cameraSetup= shotConfig[ShotExport::k_cameraSetupKey];
	if (!cameraSetup.is_object() || !cameraSetup.has_key("stage_to_world")
		|| !readRowMajorMatrix(cameraSetup["stage_to_world"], outCamera.stageToWorld))
	{
		outCamera= ShotCamera();
		return false;
	}

	outCamera.bHasCamera= true;
	if (cameraSetup.has_key("id") && cameraSetup["id"].is_int())
		outCamera.cameraId= cameraSetup["id"].as_integer<MikanCameraID>();

	return true;
}

bool ShotReader::readShotMatteManifest(const std::filesystem::path& shotManifestPath, ShotMatteManifest& outManifest,
									   std::string& outError)
{
	outManifest= ShotMatteManifest();

	configuru::Config pt;
	if (!parseShotManifest(shotManifestPath, pt, outError))
		return false;

	outManifest.shotFolder= shotManifestPath.parent_path();
	if (!readMemberPath(pt, "plate", outManifest.shotFolder, outManifest.platePath, outError)
		|| !readMemberPath(pt, "camera", outManifest.shotFolder, outManifest.cameraTrackPath, outError))
	{
		outError= shotManifestPath.string() + ": " + outError;
		return false;
	}

	if (pt.has_key("meshes") && pt["meshes"].is_array())
	{
		for (const configuru::Config& entry : pt["meshes"].as_array())
		{
			ShotMatteMesh mesh;
			if (!entry.is_object() || !entry.has_key("transform")
				|| !readRowMajorMatrix(entry["transform"], mesh.worldTransform))
			{
				outError= shotManifestPath.string() + ": a mesh has no transform";
				return false;
			}
			mesh.name= entry.get_or<std::string>("name", std::string());
			// A mesh is captured from a real object that stands still, so one that moved is virtual and has no
			// outline in the plate
			if (entry.has_key("track"))
			{
				outManifest.movedMeshNames.push_back(mesh.name);
				continue;
			}
			if (!readMemberPath(entry, "file", outManifest.shotFolder, mesh.path, outError))
			{
				outError= shotManifestPath.string() + ": mesh '" + mesh.name + "': " + outError;
				return false;
			}
			outManifest.meshes.push_back(mesh);
		}
	}
	if (outManifest.meshes.empty() && !outManifest.movedMeshNames.empty())
	{
		outError= shotManifestPath.string()
				  + ": every mesh moved during the shot, so none has an outline in the plate for the matte to correct";
		return false;
	}
	if (outManifest.meshes.empty())
	{
		outError= shotManifestPath.string() + " lists no meshes, so there is nothing for the matte to correct";
		return false;
	}

	return true;
}

bool ShotReader::readShotReplayManifest(const std::filesystem::path& shotManifestPath, ShotReplayManifest& outManifest,
										std::string& outError)
{
	outManifest= ShotReplayManifest();

	configuru::Config pt;
	if (!parseShotManifest(shotManifestPath, pt, outError))
		return false;

	// The camera track is in world space, and replay needs the stage it was carried out of to bring it back
	if (!readCameraSetup(pt, outManifest.camera))
	{
		outError= shotManifestPath.string() + " was recorded before shots carried the camera's stage ("
				  + ShotExport::k_cameraSetupKey
				  + ".stage_to_world), so its camera cannot be replayed. Record the take again.";
		return false;
	}

	outManifest.shotFolder= shotManifestPath.parent_path();
	if (!readMemberPath(pt, "plate", outManifest.shotFolder, outManifest.platePath, outError)
		|| !readMemberPath(pt, "camera", outManifest.shotFolder, outManifest.cameraTrackPath, outError))
	{
		outError= shotManifestPath.string() + ": " + outError;
		return false;
	}

	if (pt.has_key("lens") && pt["lens"].is_object())
	{
		const configuru::Config& lens= pt["lens"];
		outManifest.lens.focusDistance=
			static_cast<float>(lens.get_or<double>("focus_distance", outManifest.lens.focusDistance));
		outManifest.lens.apertureDiameterMM=
			static_cast<float>(lens.get_or<double>("aperture_diameter_mm", outManifest.lens.apertureDiameterMM));
		if (lens.has_key("keys"))
			readLensKeys(lens["keys"], outManifest.lens.keys);
	}

	outManifest.frameRate= pt.get_or<double>("frame_rate", 0.0);
	if (pt.has_key("scene") && pt["scene"].is_object())
		outManifest.sceneName= pt["scene"].get_or<std::string>("name", std::string());

	return true;
}
