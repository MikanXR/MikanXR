// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "ShotExport.h"
#include "GlbMeshWriter.h"
#include "HashUtils.h"
#include "Logger.h"
#include "PoseTrack.h"

#include "opencv2/core.hpp"
#include "opencv2/imgcodecs.hpp"

#include "glm/ext/matrix_float3x3.hpp"
#include "glm/geometric.hpp"
#include "glm/matrix.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <set>
#include <system_error>

namespace
{
constexpr float k_pi= 3.14159265358979323846f;

// Element [row][column] of the file's row-major layout is glm's [column][row]
configuru::Config matrixToRowMajorConfig(const glm::mat4& matrix)
{
	configuru::Config values= configuru::Config::array();
	for (int row= 0; row < 4; ++row)
	{
		for (int column= 0; column < 4; ++column)
		{
			values.push_back(static_cast<double>(matrix[column][row]));
		}
	}
	return values;
}

// {"offset": <byte offset into tracks.bin>}
configuru::Config makeTrackConfig(int64_t trackOffset)
{
	configuru::Config track= configuru::Config::object();
	track["offset"]= trackOffset;
	return track;
}

configuru::Config vectorToConfig(const glm::vec3& vector)
{
	configuru::Config values= configuru::Config::array();
	values.push_back(static_cast<double>(vector.x));
	values.push_back(static_cast<double>(vector.y));
	values.push_back(static_cast<double>(vector.z));
	return values;
}

// The rotation part of a transform with its scale and any shear removed
glm::mat3 extractRotation(const glm::mat4& transform)
{
	glm::vec3 xAxis= glm::vec3(transform[0]);
	glm::vec3 yAxis= glm::vec3(transform[1]);
	glm::vec3 zAxis= glm::vec3(transform[2]);

	xAxis= glm::normalize(xAxis);
	yAxis= glm::normalize(yAxis - glm::dot(yAxis, xAxis) * xAxis);
	zAxis= glm::normalize(zAxis - glm::dot(zAxis, xAxis) * xAxis - glm::dot(zAxis, yAxis) * yAxis);

	return glm::mat3(xAxis, yAxis, zAxis);
}

bool writeFileBytes(const std::filesystem::path& path, const void* data, size_t size, std::string& outError)
{
	std::ofstream file(path, std::ios::binary | std::ios::trunc);
	if (!file.is_open())
	{
		outError= "Could not create " + path.string();
		return false;
	}

	if (size > 0)
	{
		file.write(static_cast<const char*>(data), (std::streamsize)size);
	}
	file.close();
	if (!file)
	{
		outError= "Could not write " + path.string();
		return false;
	}

	return true;
}

bool isReservedWindowsName(const std::string& stem)
{
	std::string upper= stem;
	std::transform(upper.begin(), upper.end(), upper.begin(), [](unsigned char c) { return (char)std::toupper(c); });

	static const std::set<std::string> k_reserved= {"CON",  "PRN",  "AUX",  "NUL",  "COM1", "COM2", "COM3", "COM4",
													"COM5", "COM6", "COM7", "COM8", "COM9", "LPT1", "LPT2", "LPT3",
													"LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9"};
	return k_reserved.count(upper) > 0;
}

// Hidden and unique within the process, so two shots writing beside each other never share one
std::filesystem::path makeTemporarySibling(const std::filesystem::path& path)
{
	static std::atomic<uint64_t> s_counter{0};
	return path.parent_path() / ("." + path.filename().string() + ".tmp" + std::to_string(s_counter++));
}

// The digits the JSON writer spells a double holding a float exactly in
std::string makeFloatText(float value)
{
	char text[32];
	snprintf(text, sizeof(text), "%g", value);
	if (std::strtof(text, nullptr) != value)
		snprintf(text, sizeof(text), "%.8g", value);

	return std::string(text);
}
} // namespace

std::string ShotExport::sanitizeFileStem(const std::string& name, const std::string& fallback)
{
	std::string stem;
	for (const char c : name)
	{
		const unsigned char uc= (unsigned char)c;
		const bool bSafe= uc < 128 && (std::isalnum(uc) || c == '-' || c == '_');
		stem.push_back(bSafe ? c : '_');
	}

	if (stem.empty())
		stem= fallback;
	if (isReservedWindowsName(stem))
		stem+= "_";

	return stem;
}

std::vector<std::string> ShotExport::makeUniqueFileStems(const std::vector<std::string>& names,
														 const std::string& fallback)
{
	auto toLower= [](std::string text)
	{
		std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return (char)std::tolower(c); });
		return text;
	};

	std::vector<std::string> stems;
	stems.reserve(names.size());
	std::set<std::string> usedKeys;
	for (const std::string& name : names)
	{
		const std::string base= sanitizeFileStem(name, fallback);
		std::string candidate= base;
		for (int suffixNumber= 2; usedKeys.count(toLower(candidate)) > 0; ++suffixNumber)
		{
			candidate= base + "_" + std::to_string(suffixNumber);
		}

		usedKeys.insert(toLower(candidate));
		stems.push_back(candidate);
	}

	return stems;
}

std::vector<std::string> ShotExport::makeUniqueNames(const std::vector<std::string>& names)
{
	std::vector<std::string> uniqueNames;
	uniqueNames.reserve(names.size());
	std::set<std::string> usedNames;
	for (const std::string& name : names)
	{
		std::string candidate= name;
		for (int suffixNumber= 2; usedNames.count(candidate) > 0; ++suffixNumber)
		{
			candidate= name + "_" + std::to_string(suffixNumber);
		}

		usedNames.insert(candidate);
		uniqueNames.push_back(candidate);
	}

	return uniqueNames;
}

std::string ShotExport::makeShotFolderName(int32_t shotIndex, const std::string& sceneName)
{
	char number[16];
	std::snprintf(number, sizeof(number), "%02d", shotIndex + 1);
	return std::string("shot_") + number + "_" + sanitizeFileStem(sceneName, "scene");
}

bool ShotExport::writeCameraTrack(const PoseTrack& stageTrack, const glm::mat4& stageToWorld,
								  const std::filesystem::path& path, std::string& outError)
{
	// The track's frames are already in time order
	PoseTrackWriter writer(stageTrack.getSessionId(), stageTrack.getImageWidth(), stageTrack.getImageHeight());
	for (size_t index= 0; index < stageTrack.getFrameCount(); ++index)
	{
		const PoseTrackFrame& frame= stageTrack.getFrame(index);
		writer.append(frame.timeUs, frame.captureTimestampUs, stageToWorld * frame.cameraToWorld, frame.fx, frame.fy,
					  frame.cx, frame.cy);
	}

	return writeJsonFileAtomically(path, writer.toConfig(), outError);
}

bool ShotExport::writeLighting(const ShotLighting& lighting, const std::filesystem::path& path, std::string& outError)
{
	const glm::mat3 stageToWorldRotation= extractRotation(lighting.stageToWorld);

	configuru::Config coefficients= configuru::Config::array();
	for (int coefficientIndex= 0; coefficientIndex < k_shCoefficientCount; ++coefficientIndex)
	{
		for (int channel= 0; channel < 3; ++channel)
		{
			coefficients.push_back(static_cast<double>(lighting.environment.coefficients[coefficientIndex][channel]));
		}
	}

	configuru::Config pt= configuru::Config::object();
	pt["format"]= k_lightingFormatName;
	pt["version"]= static_cast<int64_t>(k_lightingVersion);
	pt["space"]= "stage";
	pt["sh_coefficients"]= coefficients;
	pt["directionality"]= static_cast<double>(lighting.directionality);
	pt["key_light_direction"]= vectorToConfig(lighting.keyLightDirection);
	pt["key_light_direction_world"]= vectorToConfig(stageToWorldRotation * lighting.keyLightDirection);
	pt["stage_to_world"]= matrixToRowMajorConfig(lighting.stageToWorld);

	return writeJsonFileAtomically(path, pt, outError);
}

bool ShotExport::writeEnvironmentMap(const ShotLighting& lighting, const std::filesystem::path& path,
									 std::string& outError)
{
	// The environment is evaluated in its own stage space, so each pixel's world
	// direction is carried back into the stage rather than the coefficients forward
	const glm::mat3 worldToStageRotation= glm::transpose(extractRotation(lighting.stageToWorld));

	cv::Mat image(k_environmentHeight, k_environmentWidth, CV_32FC3);
	for (int row= 0; row < image.rows; ++row)
	{
		for (int column= 0; column < image.cols; ++column)
		{
			const glm::vec3 worldDirection= environmentPixelDirection(column, row);
			const glm::vec3 radiance= lighting.environment.evalRadianceClamped(worldToStageRotation * worldDirection);
			// OpenCV's channel order is BGR
			image.at<cv::Vec3f>(row, column)= cv::Vec3f(radiance.z, radiance.y, radiance.x);
		}
	}

	// Encoded to memory so a folder path outside the ANSI code page still works
	std::vector<uint8_t> bytes;
	if (!cv::imencode(".hdr", image, bytes))
	{
		outError= "Could not encode the environment map";
		return false;
	}

	return writeFileAtomically(path, bytes.data(), bytes.size(), outError);
}

configuru::Config ShotExport::makeLightsConfig(const std::vector<ShotLight>& lights,
											   const std::vector<ShotPixelGrid>& grids,
											   const std::vector<std::vector<uint8_t>>& frameBytes)
{
	configuru::Config lightList= configuru::Config::array();
	for (size_t lightIndex= 0; lightIndex < lights.size(); ++lightIndex)
	{
		const ShotLight& light= lights[lightIndex];
		const size_t firstByte= lightIndex * 3;

		configuru::Config keys= configuru::Config::array();
		std::array<uint8_t, 3> lastRgb= {0, 0, 0};
		for (size_t frameIndex= 0; frameIndex < frameBytes.size(); ++frameIndex)
		{
			const std::vector<uint8_t>& bytes= frameBytes[frameIndex];
			std::array<uint8_t, 3> rgb= {0, 0, 0};
			if (firstByte + 3 <= bytes.size())
			{
				rgb= {bytes[firstByte], bytes[firstByte + 1], bytes[firstByte + 2]};
			}

			if (frameIndex > 0 && rgb == lastRgb)
				continue;

			configuru::Config key= configuru::Config::array();
			key.push_back(static_cast<int64_t>(frameIndex));
			key.push_back(static_cast<int64_t>(rgb[0]));
			key.push_back(static_cast<int64_t>(rgb[1]));
			key.push_back(static_cast<int64_t>(rgb[2]));
			keys.push_back(key);
			lastRgb= rgb;
		}

		configuru::Config lightConfig= configuru::Config::object();
		lightConfig["name"]= light.name;
		lightConfig["kind"]= "spot";
		lightConfig["transform"]= matrixToRowMajorConfig(light.worldTransform);
		lightConfig["cone_angle_degrees"]= static_cast<double>(light.coneAngleDegrees);
		lightConfig["cone_range_meters"]= static_cast<double>(light.coneRangeMeters);
		lightConfig["max_wattage"]= static_cast<double>(light.maxWattage);
		lightConfig["lumens_per_watt"]= static_cast<double>(light.lumensPerWatt);
		lightConfig["keys"]= keys;
		if (light.trackOffset >= 0)
		{
			lightConfig["track"]= makeTrackConfig(light.trackOffset);
		}
		lightList.push_back(lightConfig);
	}

	const std::vector<std::string> gridFiles= makePixelGridFiles(grids);
	for (size_t gridIndex= 0; gridIndex < grids.size(); ++gridIndex)
	{
		const ShotPixelGrid& grid= grids[gridIndex];

		configuru::Config pixelSize= configuru::Config::array();
		pixelSize.push_back(static_cast<double>(grid.pixelSizeMM.x));
		pixelSize.push_back(static_cast<double>(grid.pixelSizeMM.y));
		pixelSize.push_back(static_cast<double>(grid.pixelSizeMM.z));
		configuru::Config pixelSeparation= configuru::Config::array();
		pixelSeparation.push_back(static_cast<double>(grid.pixelSeparationMM.x));
		pixelSeparation.push_back(static_cast<double>(grid.pixelSeparationMM.y));

		configuru::Config gridConfig= configuru::Config::object();
		gridConfig["name"]= grid.name;
		gridConfig["kind"]= "pixel_grid";
		gridConfig["transform"]= matrixToRowMajorConfig(grid.worldTransform);
		gridConfig["columns"]= static_cast<int64_t>(grid.columns);
		gridConfig["rows"]= static_cast<int64_t>(grid.rows);
		gridConfig["pixel_size_mm"]= pixelSize;
		gridConfig["pixel_separation_mm"]= pixelSeparation;
		gridConfig["max_wattage"]= static_cast<double>(grid.maxWattage);
		gridConfig["lumens_per_watt"]= static_cast<double>(grid.lumensPerWatt);
		gridConfig["pixels"]= gridFiles[gridIndex];
		if (grid.trackOffset >= 0)
		{
			gridConfig["track"]= makeTrackConfig(grid.trackOffset);
		}
		lightList.push_back(gridConfig);
	}

	configuru::Config pt= configuru::Config::object();
	pt["format"]= k_lightsFormatName;
	pt["version"]= static_cast<int64_t>(k_lightsVersion);
	pt["frame_count"]= static_cast<int64_t>(frameBytes.size());
	pt["lights"]= lightList;
	return pt;
}

bool ShotExport::writeLights(const std::vector<ShotLight>& lights, const std::vector<ShotPixelGrid>& grids,
							 const std::vector<std::vector<uint8_t>>& frameBytes,
							 const std::filesystem::path& shotFolder, std::string& outError)
{
	// The grids' bytes follow the spot lights' in each frame
	const std::vector<std::string> gridFiles= makePixelGridFiles(grids);
	size_t firstByte= lights.size() * 3;
	for (size_t gridIndex= 0; gridIndex < grids.size(); ++gridIndex)
	{
		const ShotPixelGrid& grid= grids[gridIndex];
		cv::Mat image;
		makePixelGridImage(grid, firstByte, frameBytes, image);
		firstByte+= static_cast<size_t>(grid.getPixelCount()) * 3;
		if (image.empty())
		{
			outError= "The pixel grid " + grid.name + " has no pixel or no frame to write";
			return false;
		}

		// The stem is ASCII, so it converts to a path as it stands
		const std::filesystem::path imagePath= shotFolder / gridFiles[gridIndex];
		std::error_code ec;
		std::filesystem::create_directories(imagePath.parent_path(), ec);
		if (ec)
		{
			outError= "Could not create " + imagePath.parent_path().string() + ": " + ec.message();
			return false;
		}

		// Encoded to memory so a folder path outside the ANSI code page still works
		std::vector<uint8_t> bytes;
		if (!cv::imencode(".png", image, bytes))
		{
			outError= "Could not encode the image of the pixel grid " + grid.name;
			return false;
		}
		if (!writeFileAtomically(imagePath, bytes.data(), bytes.size(), outError))
			return false;
	}

	return writeJsonFileAtomically(shotFolder / k_lightsFileName, makeLightsConfig(lights, grids, frameBytes),
								   outError);
}

std::vector<std::string> ShotExport::makePixelGridFiles(const std::vector<ShotPixelGrid>& grids)
{
	std::vector<std::string> names;
	names.reserve(grids.size());
	for (const ShotPixelGrid& grid : grids)
	{
		names.push_back(grid.name);
	}

	std::vector<std::string> files;
	for (const std::string& stem : makeUniqueFileStems(names, "pixel_grid"))
	{
		files.push_back(k_lightsFolderName + "/" + stem + ".png");
	}
	return files;
}

void ShotExport::makePixelGridImage(const ShotPixelGrid& grid, size_t firstByte,
									const std::vector<std::vector<uint8_t>>& frameBytes, cv::Mat& outBgr)
{
	const int pixelCount= grid.getPixelCount();
	if (pixelCount <= 0 || frameBytes.empty())
	{
		outBgr= cv::Mat();
		return;
	}

	outBgr= cv::Mat::zeros(static_cast<int>(frameBytes.size()), pixelCount, CV_8UC3);
	for (size_t frameIndex= 0; frameIndex < frameBytes.size(); ++frameIndex)
	{
		const std::vector<uint8_t>& bytes= frameBytes[frameIndex];
		uint8_t* row= outBgr.ptr<uint8_t>(static_cast<int>(frameIndex));
		for (int pixel= 0; pixel < pixelCount; ++pixel)
		{
			const size_t byte= firstByte + static_cast<size_t>(pixel) * 3;
			if (byte + 3 > bytes.size())
				break;

			// RGB in, BGR out
			row[pixel * 3]= bytes[byte + 2];
			row[pixel * 3 + 1]= bytes[byte + 1];
			row[pixel * 3 + 2]= bytes[byte];
		}
	}
}

bool ShotExport::writeTracks(const std::vector<glm::mat4>& beginTransforms,
							 const std::vector<std::vector<glm::mat4>>& frameTransforms,
							 const std::filesystem::path& path, std::vector<int64_t>& outOffsets, std::string& outError)
{
	const size_t itemCount= beginTransforms.size();
	const size_t frameCount= frameTransforms.size();
	outOffsets.assign(itemCount, -1);

	// Each item's transform on every frame, a frame short of the item holding the one before
	std::vector<std::vector<glm::mat4>> itemTracks(itemCount);
	for (size_t itemIndex= 0; itemIndex < itemCount; ++itemIndex)
	{
		std::vector<glm::mat4>& track= itemTracks[itemIndex];
		track.reserve(frameCount);
		glm::mat4 transform= beginTransforms[itemIndex];
		for (const std::vector<glm::mat4>& transforms : frameTransforms)
		{
			if (itemIndex < transforms.size())
			{
				transform= transforms[itemIndex];
			}
			track.push_back(transform);
		}
	}

	// The cached world transform changes only when something sets it, so an item that stood still compares equal
	constexpr size_t k_recordBytes= 16 * sizeof(float);
	std::vector<uint8_t> bytes;
	for (size_t itemIndex= 0; itemIndex < itemCount; ++itemIndex)
	{
		const std::vector<glm::mat4>& track= itemTracks[itemIndex];
		const bool bMoved= std::any_of(track.begin(), track.end(),
									   [&track](const glm::mat4& transform) { return transform != track.front(); });
		if (!bMoved)
			continue;

		outOffsets[itemIndex]= static_cast<int64_t>(bytes.size());
		bytes.resize(bytes.size() + frameCount * k_recordBytes);
		uint8_t* cursor= bytes.data() + outOffsets[itemIndex];
		for (const glm::mat4& transform : track)
		{
			// Element [row][column] of the file's row-major layout is glm's [column][row]
			for (int row= 0; row < 4; ++row)
			{
				for (int column= 0; column < 4; ++column)
				{
					const float value= transform[column][row];
					std::memcpy(cursor, &value, sizeof(float));
					cursor+= sizeof(float);
				}
			}
		}
	}

	if (bytes.empty())
		return true;

	return writeFileAtomically(path, bytes.data(), bytes.size(), outError);
}

std::vector<ShotLensKey> ShotExport::makeLensKeys(const std::vector<float>& focusDistances,
												  const std::vector<float>& apertureDiametersMM)
{
	std::vector<ShotLensKey> keys;
	const size_t frameCount= std::min(focusDistances.size(), apertureDiametersMM.size());
	for (size_t frameIndex= 0; frameIndex < frameCount; ++frameIndex)
	{
		const float focusDistance= focusDistances[frameIndex];
		const float apertureDiameterMM= apertureDiametersMM[frameIndex];
		if (frameIndex > 0 && focusDistance == keys.back().focusDistance
			&& apertureDiameterMM == keys.back().apertureDiameterMM)
			continue;

		ShotLensKey key;
		key.frameIndex= static_cast<int64_t>(frameIndex);
		key.focusDistance= focusDistance;
		key.apertureDiameterMM= apertureDiameterMM;
		keys.push_back(key);
	}

	// A lens that held still has nothing to key beyond the values taken when the shot began
	if (keys.size() < 2)
	{
		keys.clear();
	}
	return keys;
}

bool ShotExport::writeSharedMesh(const std::vector<uint8_t>& glbBytes, const std::filesystem::path& sharedFolder,
								 std::string& outShotRelativeFile, std::string& outError)
{
	const std::filesystem::path meshesFolder= sharedFolder / k_meshesFolderName;
	std::error_code ec;
	std::filesystem::create_directories(meshesFolder, ec);
	if (ec)
	{
		outError= "Could not create " + meshesFolder.string() + ": " + ec.message();
		return false;
	}

	// Hashed from the file, so the name is the hash of exactly the bytes on disk
	const std::filesystem::path tempPath= makeTemporarySibling(meshesFolder / "mesh.glb");
	if (!writeFileBytes(tempPath, glbBytes.data(), glbBytes.size(), outError))
	{
		std::filesystem::remove(tempPath, ec);
		return false;
	}

	const std::string sha256= HashUtils::sha256File(tempPath);
	if (sha256.empty())
	{
		outError= "Could not hash " + tempPath.string();
		std::filesystem::remove(tempPath, ec);
		return false;
	}

	const std::string fileName= sha256 + ".glb";
	const std::filesystem::path meshPath= meshesFolder / fileName;
	if (std::filesystem::exists(meshPath, ec))
	{
		// Named by its hash, so the file already there holds the same bytes
		std::filesystem::remove(tempPath, ec);
	}
	else
	{
		std::filesystem::rename(tempPath, meshPath, ec);
		if (ec)
		{
			const std::string renameError= ec.message();
			std::filesystem::remove(tempPath, ec);

			// Another shot's worker may have placed the same hash first, and a reader may hold it open
			std::error_code existsError;
			if (!std::filesystem::exists(meshPath, existsError))
			{
				outError= "Could not move " + tempPath.string() + " into place: " + renameError;
				return false;
			}
		}
	}

	outShotRelativeFile= "../" + k_sharedFolderName + "/" + k_meshesFolderName + "/" + fileName;
	return true;
}

namespace
{
// The straight color byte of each premultiplied byte under each alpha, indexed [alpha][premultiplied]. A premultiplied
// value above its alpha clamps to 255, and alpha 0 gives 0.
const std::array<std::array<uint8_t, 256>, 256>& getStraightColorTable()
{
	static const std::array<std::array<uint8_t, 256>, 256> table= []()
	{
		std::array<std::array<uint8_t, 256>, 256> values{};
		for (uint32_t a= 1; a < 256; ++a)
		{
			for (uint32_t premultiplied= 0; premultiplied < 256; ++premultiplied)
			{
				values[a][premultiplied]=
					static_cast<uint8_t>(std::min<uint32_t>(255, (premultiplied * 255 + a / 2) / a));
			}
		}
		return values;
	}();
	return table;
}
} // namespace

void ShotExport::packColorAlphaPicture(const cv::Mat& premultipliedRgba, cv::Mat& outBgr)
{
	if (premultipliedRgba.type() != CV_8UC4)
	{
		outBgr= cv::Mat();
		return;
	}

	const std::array<std::array<uint8_t, 256>, 256>& straightColor= getStraightColorTable();
	const int width= premultipliedRgba.cols;
	const int height= premultipliedRgba.rows;
	outBgr.create(height, width * 2, CV_8UC3);
	for (int row= 0; row < height; ++row)
	{
		const uint8_t* rgba= premultipliedRgba.ptr<uint8_t>(row);
		uint8_t* color= outBgr.ptr<uint8_t>(row);
		uint8_t* alpha= color + width * 3;
		for (int column= 0; column < width; ++column)
		{
			const uint8_t a= rgba[column * 4 + 3];
			const std::array<uint8_t, 256>& straightUnderAlpha= straightColor[a];
			// RGBA in, BGR out
			for (int channel= 0; channel < 3; ++channel)
			{
				color[column * 3 + channel]= straightUnderAlpha[rgba[column * 4 + (2 - channel)]];
			}
			alpha[column * 3]= static_cast<uint8_t>(a);
			alpha[column * 3 + 1]= static_cast<uint8_t>(a);
			alpha[column * 3 + 2]= static_cast<uint8_t>(a);
		}
	}
}

bool ShotExport::makeSurfaceMeshGlb(const std::string& meshName, const std::vector<glm::vec3>& positions,
									const std::vector<glm::vec3>& normals, const std::vector<glm::vec2>& uvs,
									const std::vector<uint32_t>& indices, std::vector<uint8_t>& outGlbBytes)
{
	GlbMeshWriter::MeshData mesh;
	mesh.name= meshName;
	mesh.vertices= positions;
	mesh.normals= normals;
	mesh.indices= indices;
	// The writer takes V-up texcoords and flips them, so the V-down UVs go in flipped and land as given
	mesh.texCoords.reserve(uvs.size());
	for (const glm::vec2& uv : uvs)
	{
		mesh.texCoords.push_back(glm::vec2(uv.x, 1.f - uv.y));
	}

	return GlbMeshWriter::writeToBytes({mesh}, {}, outGlbBytes);
}

configuru::Config ShotExport::makeShotConfig(const ShotManifest& manifest)
{
	configuru::Config source= configuru::Config::object();
	source["session_id"]= manifest.recordingId;

	configuru::Config space= configuru::Config::object();
	space["up"]= "+Y";
	space["forward"]= "-Z";
	space["handedness"]= "right";
	space["units"]= "meters";

	configuru::Config scene= configuru::Config::object();
	scene["name"]= manifest.sceneName;
	scene["id"]= static_cast<int64_t>(manifest.sceneId);

	configuru::Config meshes= configuru::Config::array();
	for (const ShotManifestMesh& mesh : manifest.meshes)
	{
		configuru::Config meshConfig= configuru::Config::object();
		meshConfig["name"]= mesh.name;
		meshConfig["file"]= mesh.file;
		meshConfig["transform"]= matrixToRowMajorConfig(mesh.worldTransform);
		meshConfig["client_holdout"]= mesh.bClientHoldout;
		meshConfig["cull_mode"]= mesh.cullMode;
		if (mesh.trackOffset >= 0)
		{
			meshConfig["track"]= makeTrackConfig(mesh.trackOffset);
		}
		meshes.push_back(meshConfig);
	}

	configuru::Config pt= configuru::Config::object();
	pt["format"]= k_formatName;
	pt["version"]= static_cast<int64_t>(k_version);
	pt["producer"]= manifest.producer;
	pt["created_utc"]= manifest.createdUtc;
	pt["recording"]= manifest.recordingId;
	pt["shot_index"]= static_cast<int64_t>(manifest.shotIndex);
	pt["scene"]= scene;
	pt["source"]= source;
	pt["space"]= space;
	pt["image_width"]= static_cast<int64_t>(manifest.imageWidth);
	pt["image_height"]= static_cast<int64_t>(manifest.imageHeight);
	pt["frame_count"]= static_cast<int64_t>(manifest.frameCount);
	pt["frame_rate"]= manifest.frameRate;
	pt["duration_us"]= static_cast<int64_t>(manifest.durationUs);
	pt["plate"]= manifest.plateFileName;
	pt["camera"]= k_cameraFileName;

	configuru::Config lens= configuru::Config::object();
	lens["focus_distance"]= static_cast<double>(manifest.lens.focusDistance);
	lens["aperture_diameter_mm"]= static_cast<double>(manifest.lens.apertureDiameterMM);
	if (!manifest.lens.keys.empty())
	{
		configuru::Config keys= configuru::Config::array();
		for (const ShotLensKey& lensKey : manifest.lens.keys)
		{
			configuru::Config key= configuru::Config::array();
			key.push_back(static_cast<int64_t>(lensKey.frameIndex));
			key.push_back(static_cast<double>(lensKey.focusDistance));
			key.push_back(static_cast<double>(lensKey.apertureDiameterMM));
			keys.push_back(key);
		}
		lens["keys"]= keys;
	}
	pt["lens"]= lens;

	if (manifest.camera.bHasCamera)
	{
		configuru::Config cameraSetup= configuru::Config::object();
		cameraSetup["id"]= static_cast<int64_t>(manifest.camera.cameraId);
		cameraSetup["stage_to_world"]= matrixToRowMajorConfig(manifest.camera.stageToWorld);
		pt[k_cameraSetupKey]= cameraSetup;
	}

	pt["meshes"]= meshes;

	if (manifest.trackFrameCount > 0)
	{
		configuru::Config tracks= configuru::Config::object();
		tracks["file"]= k_tracksFileName;
		tracks["frame_count"]= static_cast<int64_t>(manifest.trackFrameCount);
		pt["tracks"]= tracks;
	}

	if (!manifest.stencils.empty())
	{
		configuru::Config stencils= configuru::Config::array();
		for (const ShotStencil& stencil : manifest.stencils)
		{
			configuru::Config stencilConfig= configuru::Config::object();
			stencilConfig["name"]= stencil.name;
			if (stencil.kind == eShotStencilKind::box)
			{
				stencilConfig["kind"]= "box";
				stencilConfig["size_x"]= static_cast<double>(stencil.boxSize.x);
				stencilConfig["size_y"]= static_cast<double>(stencil.boxSize.y);
				stencilConfig["size_z"]= static_cast<double>(stencil.boxSize.z);
			}
			else
			{
				stencilConfig["kind"]= "quad";
				stencilConfig["width"]= static_cast<double>(stencil.width);
				stencilConfig["height"]= static_cast<double>(stencil.height);
				stencilConfig["double_sided"]= stencil.bDoubleSided;
			}
			stencilConfig["transform"]= matrixToRowMajorConfig(stencil.worldTransform);
			stencilConfig["cull_mode"]= stencil.cullMode;
			if (stencil.trackOffset >= 0)
			{
				stencilConfig["track"]= makeTrackConfig(stencil.trackOffset);
			}
			stencils.push_back(stencilConfig);
		}
		pt["stencils"]= stencils;
	}

	if (manifest.bHasLighting)
	{
		configuru::Config environment= configuru::Config::object();
		environment["file"]= k_environmentFileName;
		environment["projection"]= "equirectangular";
		environment["width"]= static_cast<int64_t>(k_environmentWidth);
		environment["height"]= static_cast<int64_t>(k_environmentHeight);
		environment["center"]= "-Z";
		environment["right"]= "+X";
		environment["top"]= "+Y";

		pt["lighting"]= k_lightingFileName;
		pt["environment"]= environment;
	}

	if (manifest.bHasLights)
	{
		pt["lights"]= k_lightsFileName;
	}

	if (!manifest.audioStems.empty())
	{
		pt["audio"]= makeAudioConfig(manifest.audioStems);
	}

	if (!manifest.textures.empty())
	{
		configuru::Config textures= configuru::Config::array();
		for (const ShotManifestTexture& texture : manifest.textures)
		{
			configuru::Config textureConfig= configuru::Config::object();
			textureConfig["name"]= texture.name;
			textureConfig["file"]= texture.file;
			textureConfig["width"]= static_cast<int64_t>(texture.width);
			textureConfig["height"]= static_cast<int64_t>(texture.height);
			textureConfig["frame_count"]= static_cast<int64_t>(texture.frameCount);
			if (texture.bColorAlpha)
			{
				textureConfig["layout"]= k_colorAlphaLayoutName;
			}
			textures.push_back(textureConfig);
		}
		pt["textures"]= textures;
	}

	if (!manifest.shapes.empty())
	{
		configuru::Config shapes= configuru::Config::array();
		for (const ShotShape& shape : manifest.shapes)
		{
			configuru::Config shapeConfig= configuru::Config::object();
			shapeConfig["name"]= shape.name;
			if (shape.kind == eShotShapeKind::surface)
			{
				shapeConfig["kind"]= "surface";
				if (!shape.meshFile.empty())
				{
					shapeConfig["mesh"]= shape.meshFile;
				}
				shapeConfig["transform"]= matrixToRowMajorConfig(shape.worldTransform);
				shapeConfig["alpha_cutoff"]= static_cast<double>(shape.alphaCutoff);
				shapeConfig["casts_shadow"]= shape.bCastsShadow;
				shapeConfig["double_sided"]= shape.bDoubleSided;
			}
			else if (shape.kind == eShotShapeKind::box)
			{
				shapeConfig["kind"]= "box";
				shapeConfig["size_x"]= static_cast<double>(shape.boxSize.x);
				shapeConfig["size_y"]= static_cast<double>(shape.boxSize.y);
				shapeConfig["size_z"]= static_cast<double>(shape.boxSize.z);
				shapeConfig["casts_shadow"]= shape.bCastsShadow;
				shapeConfig["transform"]= matrixToRowMajorConfig(shape.worldTransform);
			}
			else if (shape.kind == eShotShapeKind::model)
			{
				shapeConfig["kind"]= "model";
				if (!shape.meshFile.empty())
				{
					shapeConfig["mesh"]= shape.meshFile;
				}
				shapeConfig["transform"]= matrixToRowMajorConfig(shape.worldTransform);
				shapeConfig["casts_shadow"]= shape.bCastsShadow;
			}
			else
			{
				shapeConfig["kind"]= "quad";
				shapeConfig["width"]= static_cast<double>(shape.width);
				shapeConfig["height"]= static_cast<double>(shape.height);
				shapeConfig["double_sided"]= shape.bDoubleSided;
				shapeConfig["casts_shadow"]= shape.bCastsShadow;
				shapeConfig["transform"]= matrixToRowMajorConfig(shape.worldTransform);
			}
			// The binding is whole or absent
			if (!shape.textureName.empty())
			{
				shapeConfig["material"]= shape.materialName;
				shapeConfig["sampler"]= shape.samplerName;
				shapeConfig["texture"]= shape.textureName;
			}
			if (shape.trackOffset >= 0)
			{
				shapeConfig["track"]= makeTrackConfig(shape.trackOffset);
			}
			shapes.push_back(shapeConfig);
		}
		pt["shapes"]= shapes;
	}

	return pt;
}

configuru::Config ShotExport::makeRecordingConfig(const std::string& recordingId, const std::string& producer,
												  const std::string& createdUtc,
												  const std::vector<RecordingManifestShot>& shots)
{
	configuru::Config shotList= configuru::Config::array();
	for (const RecordingManifestShot& shot : shots)
	{
		configuru::Config scene= configuru::Config::object();
		scene["name"]= shot.sceneName;
		scene["id"]= static_cast<int64_t>(shot.sceneId);

		configuru::Config shotConfig= configuru::Config::object();
		shotConfig["folder"]= shot.folder;
		shotConfig["shot_index"]= static_cast<int64_t>(shot.shotIndex);
		shotConfig["scene"]= scene;
		shotConfig["frame_count"]= static_cast<int64_t>(shot.frameCount);
		shotConfig["frame_rate"]= shot.frameRate;
		shotConfig["duration_us"]= static_cast<int64_t>(shot.durationUs);
		shotList.push_back(shotConfig);
	}

	configuru::Config pt= configuru::Config::object();
	pt["format"]= k_recordingFormatName;
	pt["version"]= static_cast<int64_t>(k_recordingVersion);
	pt["producer"]= producer;
	pt["created_utc"]= createdUtc;
	pt["recording_id"]= recordingId;
	pt["shots"]= shotList;
	return pt;
}

configuru::Config ShotExport::makeAudioConfig(const std::vector<ShotAudioStem>& stems)
{
	configuru::Config stemList= configuru::Config::array();
	for (const ShotAudioStem& stem : stems)
	{
		configuru::Config anchors= configuru::Config::array();
		for (const AudioStemAnchor& anchor : makeShotAnchors(stem.anchors))
		{
			configuru::Config pair= configuru::Config::array();
			pair.push_back(static_cast<int64_t>(anchor.frameIndex));
			pair.push_back(static_cast<int64_t>(anchor.timeUs));
			anchors.push_back(pair);
		}

		configuru::Config stemConfig= configuru::Config::object();
		stemConfig["label"]= stem.label;
		stemConfig["kind"]= std::string(audioStemKindToString(stem.kind));
		stemConfig["file"]= k_audioFolderName + "/" + stem.label + ".wav";
		stemConfig["sample_rate"]= static_cast<int64_t>(stem.sampleRate);
		stemConfig["channel_count"]= static_cast<int64_t>(stem.channelCount);
		stemConfig["sample_format"]= std::string(audioSampleKindToString(stem.sampleKind));
		stemConfig["frame_count"]= static_cast<int64_t>(stem.frameCount);
		stemConfig["anchors"]= anchors;
		stemList.push_back(stemConfig);
	}

	configuru::Config pt= configuru::Config::object();
	pt["stems"]= stemList;
	return pt;
}

std::vector<AudioStemAnchor> ShotExport::makeShotAnchors(const std::vector<AudioStemAnchor>& plateAnchors)
{
	std::vector<AudioStemAnchor> anchors;
	anchors.push_back(AudioStemAnchor());

	for (const AudioStemAnchor& anchor : plateAnchors)
	{
		const AudioStemAnchor& last= anchors.back();
		if (anchor.frameIndex > last.frameIndex && anchor.timeUs > last.timeUs)
		{
			anchors.push_back(anchor);
		}
	}

	return anchors;
}

bool ShotExport::writeFileAtomically(const std::filesystem::path& path, const void* data, size_t size,
									 std::string& outError)
{
	const std::filesystem::path tempPath= makeTemporarySibling(path);
	std::error_code ec;
	if (!writeFileBytes(tempPath, data, size, outError))
	{
		std::filesystem::remove(tempPath, ec);
		return false;
	}

	// The rename replaces a file already there
	std::filesystem::rename(tempPath, path, ec);
	if (ec)
	{
		outError= "Could not move " + tempPath.string() + " into place: " + ec.message();
		std::filesystem::remove(tempPath, ec);
		return false;
	}

	return true;
}

bool ShotExport::writeJsonFileAtomically(const std::filesystem::path& path, const configuru::Config& config,
										 std::string& outError)
{
	const std::string text= configuru::dump_string(config, configuru::JSON);
	return writeFileAtomically(path, text.data(), text.size(), outError);
}

// A number the shot writer wrote from a float reads back as the double nearest its digits, which the JSON writer
// spells out in 16 or 17 digits. Held as the float whose digits read back as that same double, it is written in the
// digits it had.
void ShotExport::restoreFloatDigits(configuru::Config& inoutConfig)
{
	if (inoutConfig.is_float())
	{
		const double number= inoutConfig.as_double();
		const float narrowed= static_cast<float>(number);
		if (std::isfinite(number) && static_cast<double>(narrowed) != number
			&& std::strtod(makeFloatText(narrowed).c_str(), nullptr) == number)
		{
			inoutConfig= static_cast<double>(narrowed);
		}
	}
	else if (inoutConfig.is_array())
	{
		for (configuru::Config& element : inoutConfig.as_array())
			restoreFloatDigits(element);
	}
	else if (inoutConfig.is_object())
	{
		for (auto& entry : inoutConfig.as_object())
			restoreFloatDigits(entry.value());
	}
}

glm::vec3 ShotExport::environmentPixelDirection(int column, int row)
{
	const float u= ((float)column + 0.5f) / (float)k_environmentWidth;
	const float v= ((float)row + 0.5f) / (float)k_environmentHeight;
	const float phi= (u - 0.5f) * 2.f * k_pi;
	const float theta= v * k_pi;

	return glm::vec3(std::sin(theta) * std::sin(phi), std::cos(theta), -std::sin(theta) * std::cos(phi));
}
