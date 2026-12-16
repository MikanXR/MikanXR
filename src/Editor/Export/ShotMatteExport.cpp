#include "ShotMatteExport.h"
#include "GlbMeshReader.h"
#include "ShotExport.h"

#include <opencv2/imgcodecs.hpp>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <system_error>

namespace ShotMatteExportInternal
{
// The digits the JSON writer spells a double holding a float exactly in
std::string makeFloatText(float value)
{
	char text[32];
	snprintf(text, sizeof(text), "%g", value);
	if (std::strtof(text, nullptr) != value)
		snprintf(text, sizeof(text), "%.8g", value);

	return std::string(text);
}

// A number the shot writer wrote from a float reads back as the double nearest its digits, which the JSON writer
// spells out in 16 or 17 digits. Held as the float whose digits read back as that same double, it is written in the
// digits it had, so a rewrite changes no member it does not set.
void restoreFloatDigits(configuru::Config& value)
{
	if (value.is_float())
	{
		const double number= value.as_double();
		const float narrowed= static_cast<float>(number);
		if (std::isfinite(number) && static_cast<double>(narrowed) != number
			&& std::strtod(makeFloatText(narrowed).c_str(), nullptr) == number)
		{
			value= static_cast<double>(narrowed);
		}
	}
	else if (value.is_array())
	{
		for (configuru::Config& element : value.as_array())
			restoreFloatDigits(element);
	}
	else if (value.is_object())
	{
		for (auto& entry : value.as_object())
			restoreFloatDigits(entry.value());
	}
}
} // namespace ShotMatteExportInternal

bool ShotMatteExport::loadShotMatteSources(const std::filesystem::path& shotFolderOrManifest,
										   ShotMatteSources& outSources, std::string& outError)
{
	const std::filesystem::path manifestPath= ShotReader::findShotManifestPath(shotFolderOrManifest);
	if (manifestPath.empty())
	{
		outError= shotFolderOrManifest.string() + " is neither a shot folder nor a shot.json";
		return false;
	}
	if (!ShotReader::readShotMatteManifest(manifestPath, outSources.manifest, outError))
		return false;

	const ShotMatteManifest& manifest= outSources.manifest;
	if (!outSources.cameraTrack.loadFromFile(manifest.cameraTrackPath) || outSources.cameraTrack.getFrameCount() == 0)
	{
		outError= "the camera track " + manifest.cameraTrackPath.string() + " does not load or holds no record";
		return false;
	}

	outSources.meshes.clear();
	outSources.meshes.resize(manifest.meshes.size());
	for (size_t i= 0; i < manifest.meshes.size(); ++i)
	{
		std::string meshError;
		if (!GlbMeshReader::read(manifest.meshes[i].path, outSources.meshes[i], meshError))
		{
			outError= "mesh '" + manifest.meshes[i].name + "': " + meshError;
			return false;
		}
	}

	outSources.matteMeshes.clear();
	for (size_t i= 0; i < manifest.meshes.size(); ++i)
	{
		MatteMesh matteMesh;
		matteMesh.mesh= &outSources.meshes[i];
		matteMesh.meshToTakeWorld= manifest.meshes[i].worldTransform;
		matteMesh.name= manifest.meshes[i].name;
		matteMesh.modelPath= manifest.meshes[i].path.string();
		outSources.matteMeshes.push_back(matteMesh);
	}

	outSources.sidecarJsonPath= MatteTrack::sidecarPathForCapture(manifest.platePath);
	return true;
}

std::string ShotMatteExport::makeLabelFileName(size_t plateFrame)
{
	char fileName[64];
	snprintf(fileName, sizeof(fileName), k_labelFilePattern.c_str(), (int)plateFrame);

	return std::string(fileName);
}

bool ShotMatteExport::writeLabelImages(const MatteTrackReader& reader, const std::filesystem::path& shotFolder,
									   std::string& outError)
{
	if (!reader.isOpen())
	{
		outError= "the matte track is not open";
		return false;
	}

	const std::filesystem::path matteFolder= shotFolder / k_matteFolderName;
	const std::filesystem::path workingFolder= shotFolder / ("." + k_matteFolderName + "_working");
	std::error_code ec;
	std::filesystem::remove_all(workingFolder, ec);
	if (!std::filesystem::create_directories(workingFolder, ec))
	{
		outError= "could not create " + workingFolder.string() + ": " + ec.message();
		return false;
	}

	const size_t recordCount= reader.getHeader().recordCount;
	cv::Mat labels;
	std::vector<uint8_t> encoded;
	for (size_t record= 0; record < recordCount; ++record)
	{
		const std::filesystem::path imagePath= workingFolder / makeLabelFileName(record);
		if (!reader.readRecord(record, labels, k_labelImageValues) || !cv::imencode(".png", labels, encoded))
		{
			outError= "could not encode the labels of plate frame " + std::to_string(record);
			std::filesystem::remove_all(workingFolder, ec);
			return false;
		}

		// cv::imwrite takes a narrow path, so the encoded bytes are written through the wide one
		std::ofstream file(imagePath, std::ios::binary);
		file.write(reinterpret_cast<const char*>(encoded.data()), (std::streamsize)encoded.size());
		if (!file)
		{
			outError= "could not write " + imagePath.string();
			std::filesystem::remove_all(workingFolder, ec);
			return false;
		}
	}

	std::filesystem::remove_all(matteFolder, ec);
	if (ec)
	{
		outError= "could not remove the earlier " + matteFolder.string() + ": " + ec.message();
		std::filesystem::remove_all(workingFolder, ec);
		return false;
	}
	std::filesystem::rename(workingFolder, matteFolder, ec);
	if (ec)
	{
		outError= "could not move the label images into " + matteFolder.string() + ": " + ec.message();
		std::filesystem::remove_all(workingFolder, ec);
		return false;
	}

	return true;
}

configuru::Config ShotMatteExport::makeMatteConfig(const ShotMatteInfo& info)
{
	configuru::Config pt= configuru::Config::object();
	pt["folder"]= k_matteFolderName;
	pt["pattern"]= k_labelFilePattern;
	pt["width"]= static_cast<int64_t>(info.width);
	pt["height"]= static_cast<int64_t>(info.height);
	pt["frame_count"]= static_cast<int64_t>(info.frameCount);
	pt["band_px"]= static_cast<int64_t>(info.bandPx);

	return pt;
}

void ShotMatteExport::keepMatteMember(const std::filesystem::path& shotManifestPath, configuru::Config& inoutConfig)
{
	configuru::Config pt;
	std::string error;
	if (!ShotReader::parseShotManifest(shotManifestPath, pt, error) || !pt.has_key(k_matteKey))
		return;

	inoutConfig[k_matteKey]= pt[k_matteKey];
}

bool ShotMatteExport::writeMatteToShotManifest(const std::filesystem::path& shotManifestPath, const ShotMatteInfo& info,
											   std::string& outError)
{
	configuru::Config pt;
	if (!ShotReader::parseShotManifest(shotManifestPath, pt, outError))
		return false;

	// An existing member is replaced where it stands and a new one goes last, so every other member keeps its place
	ShotMatteExportInternal::restoreFloatDigits(pt);
	pt[k_matteKey]= makeMatteConfig(info);

	return ShotExport::writeJsonFileAtomically(shotManifestPath, pt, outError);
}
