// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "ShotMatteTests.h"
#include "unit_test.h"

#include "GlbMeshWriter.h"
#include "MatteTrack.h"
#include "PoseTrack.h"
#include "ShotExport.h"
#include "ShotMatteExport.h"
#include "ShotReader.h"

#include "opencv2/core.hpp"
#include "opencv2/imgcodecs.hpp"

#include "glm/ext/matrix_transform.hpp"
#include "glm/geometric.hpp"
#include "glm/trigonometric.hpp"

#include <configuru.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>
#include <vector>

namespace ShotMatteTestsInternal
{
const char* k_recordingId= "0d6c5e2a-matte-4c4c-9d9d-0123456789ab";
const int k_imageWidth= 64;
const int k_imageHeight= 48;
const size_t k_frameCount= 3;
const int64_t k_framePeriodUs= 33333;
const int k_matteWidth= 8;
const int k_matteHeight= 4;
const std::string k_meshFile= "../shared/meshes/0123456789abcdef.glb";
// Never written: a moved mesh's file is not read
const std::string k_movedMeshFile= "../shared/meshes/fedcba9876543210.glb";

// A throwaway recording folder with one shot folder, removed on destruction
struct FixtureDir
{
	std::filesystem::path root;
	std::filesystem::path shotFolder;

	FixtureDir()
	{
		root= std::filesystem::temp_directory_path() / "mikan_shot_matte_tests";
		std::error_code ignored;
		std::filesystem::remove_all(root, ignored);
		shotFolder= root / "take_20261214_120000" / "shot_01_Desk";
		std::filesystem::create_directories(shotFolder);
	}

	~FixtureDir()
	{
		std::error_code ignored;
		std::filesystem::remove_all(root, ignored);
	}

	std::filesystem::path manifestPath() const { return shotFolder / ShotExport::k_shotFileName; }
};

void writeText(const std::filesystem::path& path, const std::string& text)
{
	std::filesystem::create_directories(path.parent_path());
	std::ofstream file(path, std::ios::binary);
	file << text;
}

std::string readText(const std::filesystem::path& path)
{
	std::ifstream file(path, std::ios::binary);
	return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

bool readLabelImage(const std::filesystem::path& path, cv::Mat& outImage)
{
	const std::string bytes= readText(path);
	if (bytes.empty())
		return false;

	const std::vector<uint8_t> encoded(bytes.begin(), bytes.end());
	outImage= cv::imdecode(encoded, cv::IMREAD_UNCHANGED);
	return !outImage.empty();
}

float maxElementDifference(const glm::mat4& a, const glm::mat4& b)
{
	float maxDifference= 0.f;
	for (int column= 0; column < 4; ++column)
	{
		for (int row= 0; row < 4; ++row)
			maxDifference= std::max(maxDifference, std::fabs(a[column][row] - b[column][row]));
	}
	return maxDifference;
}

glm::mat4 makeCameraToWorld(size_t frameIndex)
{
	const glm::mat4 pose= glm::translate(glm::mat4(1.f), glm::vec3(0.05f * (float)frameIndex, 1.1f, 0.6f));
	return glm::rotate(pose, 0.1f * (float)frameIndex, glm::vec3(0.f, 1.f, 0.f));
}

glm::mat4 makeMeshToWorld()
{
	const glm::mat4 meshToWorld= glm::translate(glm::mat4(1.f), glm::vec3(0.4f, 0.75f, -0.3f));
	return glm::rotate(meshToWorld, glm::radians(20.f), glm::normalize(glm::vec3(0.2f, 1.f, 0.1f)));
}

// A shot folder as a take recorder writes it, as far as the matte reads it: the plate (bytes only, nothing decodes
// it here), the world space camera track, one mesh in the shared folder, and shot.json listing it. A moved mesh is
// listed with a track and no file.
bool writeSyntheticShot(const FixtureDir& fixture, bool bWithStillMesh, bool bWithMovedMesh)
{
	std::ofstream(fixture.shotFolder / "plate.mp4", std::ios::binary) << "not a movie";

	PoseTrackWriter cameraTrack(k_recordingId, k_imageWidth, k_imageHeight);
	for (size_t frameIndex= 0; frameIndex < k_frameCount; ++frameIndex)
	{
		cameraTrack.append((int64_t)frameIndex * k_framePeriodUs, 1000000 + (int64_t)frameIndex * k_framePeriodUs,
						   makeCameraToWorld(frameIndex), 60.0, 60.0, 31.5, 23.5);
	}
	if (!cameraTrack.writeToFile(fixture.shotFolder / ShotExport::k_cameraFileName))
		return false;

	const std::filesystem::path meshPath= (fixture.shotFolder / k_meshFile).lexically_normal();
	std::filesystem::create_directories(meshPath.parent_path());
	const std::vector<glm::vec3> vertices= {glm::vec3(0.f, 0.f, 0.f), glm::vec3(0.1f, 0.f, 0.f),
											glm::vec3(0.f, 0.1f, 0.f), glm::vec3(0.1f, 0.1f, 0.f)};
	const std::vector<uint32_t> indices= {0, 1, 2, 1, 3, 2};
	if (!GlbMeshWriter::write(meshPath, "Desk", vertices, {}, {}, indices))
		return false;

	ShotManifest manifest;
	manifest.recordingId= k_recordingId;
	manifest.sceneName= "Desk";
	manifest.imageWidth= k_imageWidth;
	manifest.imageHeight= k_imageHeight;
	manifest.frameCount= (int64_t)k_frameCount;
	manifest.frameRate= 30.0;
	manifest.plateFileName= "plate.mp4";
	if (bWithStillMesh)
	{
		ShotManifestMesh mesh;
		mesh.name= "STN_Desk";
		mesh.file= k_meshFile;
		mesh.worldTransform= makeMeshToWorld();
		manifest.meshes.push_back(mesh);
	}
	if (bWithMovedMesh)
	{
		ShotManifestMesh mesh;
		mesh.name= "STN_Ball";
		mesh.file= k_movedMeshFile;
		mesh.worldTransform= makeMeshToWorld();
		mesh.trackOffset= 0;
		manifest.meshes.push_back(mesh);
		manifest.trackFrameCount= (int64_t)k_frameCount;
	}

	std::string error;
	return ShotExport::writeJsonFileAtomically(fixture.manifestPath(), ShotExport::makeShotConfig(manifest), error);
}

MatteTrackHeader makeHeader(size_t recordCount)
{
	MatteTrackHeader header;
	header.sessionId= k_recordingId;
	header.imageWidth= k_matteWidth;
	header.imageHeight= k_matteHeight;
	header.matteWidth= k_matteWidth;
	header.matteHeight= k_matteHeight;
	header.bandPx= 4;
	header.recordCount= recordCount;
	header.model= "test-model";
	return header;
}
} // namespace ShotMatteTestsInternal

bool shot_matte_test_sources()
{
	using namespace ShotMatteTestsInternal;

	UNIT_TEST_BEGIN("a shot's matte renders its meshes at their manifest transforms from its world space camera track, "
					"and its sidecar sits beside the plate")
	FixtureDir fixture;
	success&= UNIT_TEST_CHECK(writeSyntheticShot(fixture, true, false));

	for (const std::filesystem::path& named : {fixture.shotFolder, fixture.manifestPath()})
	{
		ShotMatteSources sources;
		std::string error;
		success&= UNIT_TEST_CHECK(ShotMatteExport::loadShotMatteSources(named, sources, error));
		success&= UNIT_TEST_CHECK(sources.manifest.platePath == (fixture.shotFolder / "plate.mp4").lexically_normal());
		success&= UNIT_TEST_CHECK(sources.cameraTrack.getFrameCount() == k_frameCount);
		success&= UNIT_TEST_CHECK(sources.cameraTrack.getImageWidth() == k_imageWidth);
		success&= UNIT_TEST_CHECK(sources.cameraTrack.getSessionId() == k_recordingId);
		if (sources.cameraTrack.getFrameCount() == k_frameCount)
		{
			// The track's poses reach the builder as written, in the world, with no conversion here
			success&= UNIT_TEST_CHECK(
				maxElementDifference(sources.cameraTrack.getFrame(2).cameraToWorld, makeCameraToWorld(2)) < 1e-6f);
		}
		success&= UNIT_TEST_CHECK(sources.meshes.size() == 1 && sources.matteMeshes.size() == 1);
		if (sources.meshes.size() == 1 && sources.matteMeshes.size() == 1)
		{
			success&= UNIT_TEST_CHECK(sources.meshes[0].getTriangleCount() == 2);
			success&= UNIT_TEST_CHECK(sources.matteMeshes[0].mesh == &sources.meshes[0]);
			success&= UNIT_TEST_CHECK(sources.matteMeshes[0].name == "STN_Desk");
			success&= UNIT_TEST_CHECK(maxElementDifference(sources.matteMeshes[0].meshToTakeWorld, makeMeshToWorld())
									  < 1e-6f);
		}
		success&=
			UNIT_TEST_CHECK(sources.sidecarJsonPath == (fixture.shotFolder / "plate.matte.json").lexically_normal());
	}

	// A path that names no shot, a shot with no meshes, and a mesh whose file is gone are refused
	{
		ShotMatteSources sources;
		std::string error;
		success&= UNIT_TEST_CHECK(
			!ShotMatteExport::loadShotMatteSources(fixture.shotFolder / ShotExport::k_cameraFileName, sources, error));
	}
	std::filesystem::remove((fixture.shotFolder / k_meshFile).lexically_normal());
	{
		ShotMatteSources sources;
		std::string error;
		success&= UNIT_TEST_CHECK(!ShotMatteExport::loadShotMatteSources(fixture.shotFolder, sources, error));
		success&= UNIT_TEST_CHECK(error.find("STN_Desk") != std::string::npos);
	}
	success&= UNIT_TEST_CHECK(writeSyntheticShot(fixture, false, false));
	{
		ShotMatteSources sources;
		std::string error;
		success&= UNIT_TEST_CHECK(!ShotMatteExport::loadShotMatteSources(fixture.shotFolder, sources, error));
		success&= UNIT_TEST_CHECK(error.find("lists no meshes") != std::string::npos);
	}
	UNIT_TEST_COMPLETE()
}

bool shot_matte_test_moved_meshes()
{
	using namespace ShotMatteTestsInternal;

	UNIT_TEST_BEGIN("a mesh that moved during the shot is left out of the matte by name, and a shot whose meshes all "
					"moved is refused")
	FixtureDir fixture;

	// The still mesh is built against and the moved one is named, its missing file never asked for
	success&= UNIT_TEST_CHECK(writeSyntheticShot(fixture, true, true));
	{
		ShotMatteSources sources;
		std::string error;
		success&= UNIT_TEST_CHECK(ShotMatteExport::loadShotMatteSources(fixture.shotFolder, sources, error));
		success&= UNIT_TEST_CHECK(sources.manifest.meshes.size() == 1 && sources.matteMeshes.size() == 1);
		if (sources.manifest.meshes.size() == 1 && sources.matteMeshes.size() == 1)
		{
			success&= UNIT_TEST_CHECK(sources.manifest.meshes[0].name == "STN_Desk");
			success&= UNIT_TEST_CHECK(sources.matteMeshes[0].name == "STN_Desk");
		}
		success&= UNIT_TEST_CHECK(sources.manifest.movedMeshNames == std::vector<std::string>{"STN_Ball"});
	}

	// With only the moved mesh there is nothing to correct, and the error says why
	success&= UNIT_TEST_CHECK(writeSyntheticShot(fixture, false, true));
	{
		ShotMatteSources sources;
		std::string error;
		success&= UNIT_TEST_CHECK(!ShotMatteExport::loadShotMatteSources(fixture.shotFolder, sources, error));
		success&= UNIT_TEST_CHECK(error.find("every mesh moved") != std::string::npos);
	}
	UNIT_TEST_COMPLETE()
}

bool shot_matte_test_label_images()
{
	using namespace ShotMatteTestsInternal;

	UNIT_TEST_BEGIN("a shot's label images are one 8-bit single channel PNG per plate frame from frame 0, holding 0 "
					"where removed, 128 where kept and 255 where added, and a second run replaces the first whole")
	FixtureDir fixture;
	success&= UNIT_TEST_CHECK(ShotMatteExport::makeLabelFileName(0) == "label_000000.png");
	success&= UNIT_TEST_CHECK(ShotMatteExport::makeLabelFileName(42) == "label_000042.png");

	// Record 0 removes one pixel and adds another, record 1 is never written, record 2 adds everywhere
	const std::filesystem::path jsonPath= fixture.shotFolder / "plate.matte.json";
	cv::Mat first(k_matteHeight, k_matteWidth, CV_8UC1, cv::Scalar((int)eMatteLabel::keep));
	first.at<uint8_t>(0, 0)= (uint8_t)eMatteLabel::removed;
	first.at<uint8_t>(3, 7)= (uint8_t)eMatteLabel::added;
	const cv::Mat third(k_matteHeight, k_matteWidth, CV_8UC1, cv::Scalar((int)eMatteLabel::added));
	{
		MatteTrackWriter writer;
		success&= UNIT_TEST_CHECK(writer.open(jsonPath, makeHeader(3)));
		success&= UNIT_TEST_CHECK(writer.writeRecord(0, first));
		success&= UNIT_TEST_CHECK(writer.writeRecord(2, third));
		success&= UNIT_TEST_CHECK(writer.finish());
	}

	// An earlier, longer matte leaves nothing behind
	const std::filesystem::path matteFolder= fixture.shotFolder / ShotMatteExport::k_matteFolderName;
	writeText(matteFolder / ShotMatteExport::makeLabelFileName(99), "stale");

	MatteTrackReader reader;
	std::string error;
	success&= UNIT_TEST_CHECK(reader.open(jsonPath, k_recordingId, 3, error));
	success&= UNIT_TEST_CHECK(ShotMatteExport::writeLabelImages(reader, fixture.shotFolder, error));
	success&= UNIT_TEST_CHECK(!std::filesystem::exists(matteFolder / ShotMatteExport::makeLabelFileName(99)));
	success&= UNIT_TEST_CHECK(!std::filesystem::exists(fixture.shotFolder / ".matte_working"));

	cv::Mat image;
	success&= UNIT_TEST_CHECK(readLabelImage(matteFolder / "label_000000.png", image));
	success&= UNIT_TEST_CHECK(image.type() == CV_8UC1 && image.cols == k_matteWidth && image.rows == k_matteHeight);
	if (image.type() == CV_8UC1 && image.cols == k_matteWidth && image.rows == k_matteHeight)
	{
		success&= UNIT_TEST_CHECK(image.at<uint8_t>(0, 0) == 0);
		success&= UNIT_TEST_CHECK(image.at<uint8_t>(3, 7) == 255);
		success&= UNIT_TEST_CHECK(image.at<uint8_t>(1, 3) == 128);
		success&= UNIT_TEST_CHECK(cv::countNonZero(image == 128) == k_matteWidth * k_matteHeight - 2);
	}
	success&= UNIT_TEST_CHECK(readLabelImage(matteFolder / "label_000001.png", image));
	success&= UNIT_TEST_CHECK(!image.empty() && cv::countNonZero(image != 128) == 0);
	success&= UNIT_TEST_CHECK(readLabelImage(matteFolder / "label_000002.png", image));
	success&= UNIT_TEST_CHECK(!image.empty() && cv::countNonZero(image != 255) == 0);
	success&= UNIT_TEST_CHECK(!std::filesystem::exists(matteFolder / "label_000003.png"));

	// A second, shorter run leaves only its own frames
	{
		MatteTrackWriter writer;
		success&= UNIT_TEST_CHECK(writer.open(jsonPath, makeHeader(2)));
		success&= UNIT_TEST_CHECK(writer.writeRecord(1, third));
		success&= UNIT_TEST_CHECK(writer.finish());
	}
	success&= UNIT_TEST_CHECK(reader.open(jsonPath, k_recordingId, 2, error));
	success&= UNIT_TEST_CHECK(ShotMatteExport::writeLabelImages(reader, fixture.shotFolder, error));
	success&= UNIT_TEST_CHECK(readLabelImage(matteFolder / "label_000000.png", image));
	success&= UNIT_TEST_CHECK(!image.empty() && cv::countNonZero(image != 128) == 0);
	success&= UNIT_TEST_CHECK(readLabelImage(matteFolder / "label_000001.png", image));
	success&= UNIT_TEST_CHECK(!image.empty() && cv::countNonZero(image != 255) == 0);
	success&= UNIT_TEST_CHECK(!std::filesystem::exists(matteFolder / "label_000002.png"));
	UNIT_TEST_COMPLETE()
}

bool shot_matte_test_manifest_rewrite()
{
	using namespace ShotMatteTestsInternal;

	UNIT_TEST_BEGIN("writing the matte into shot.json keeps every other member in its place, members it does not know "
					"included, and a second write replaces the member where it stands")
	FixtureDir fixture;
	const std::filesystem::path manifestPath= fixture.manifestPath();

	// shot.json as the shot writer writes it, its numbers spelled from floats and from doubles, and last a member a
	// newer writer added
	ShotManifest manifest;
	manifest.recordingId= k_recordingId;
	manifest.frameRate= 30.119130774702494;
	manifest.plateFileName= "plate.mp4";
	ShotManifestMesh mesh;
	mesh.name= "STN_Desk";
	mesh.file= k_meshFile;
	mesh.worldTransform= makeMeshToWorld();
	manifest.meshes.push_back(mesh);
	configuru::Config written= ShotExport::makeShotConfig(manifest);
	configuru::Config newer= configuru::Config::object();
	newer["note"]= "kept";
	newer["scale"]= static_cast<double>(0.082976371f);
	written["from_a_newer_writer"]= newer;
	std::string error;
	success&= UNIT_TEST_CHECK(ShotExport::writeJsonFileAtomically(manifestPath, written, error));
	const std::string original= readText(manifestPath);
	const std::string originalMembers= original.substr(0, original.rfind("\n}"));

	ShotMatteInfo info;
	info.width= 1280;
	info.height= 720;
	info.frameCount= 95;
	info.bandPx= 64;
	success&= UNIT_TEST_CHECK(ShotMatteExport::writeMatteToShotManifest(manifestPath, info, error));

	configuru::Config pt;
	success&= UNIT_TEST_CHECK(ShotReader::parseShotManifest(manifestPath, pt, error));
	success&=
		UNIT_TEST_CHECK(pt.has_key("from_a_newer_writer") && pt["from_a_newer_writer"]["note"].as_string() == "kept");
	success&= UNIT_TEST_CHECK(pt["plate"].as_string() == "plate.mp4" && pt["meshes"].is_array());
	success&= UNIT_TEST_CHECK(pt.has_key("matte") && pt["matte"].is_object());
	if (pt.has_key("matte") && pt["matte"].is_object())
	{
		const configuru::Config& matte= pt["matte"];
		success&= UNIT_TEST_CHECK(matte["folder"].as_string() == "matte");
		success&= UNIT_TEST_CHECK(matte["pattern"].as_string() == "label_%06d.png");
		success&= UNIT_TEST_CHECK(matte["width"].as_integer<int>() == 1280);
		success&= UNIT_TEST_CHECK(matte["height"].as_integer<int>() == 720);
		success&= UNIT_TEST_CHECK(matte["frame_count"].as_integer<int>() == 95);
		success&= UNIT_TEST_CHECK(matte["band_px"].as_integer<int>() == 64);
	}

	// Every member the file had is written back as it was, in its place and in its digits, and the new one comes last
	std::string text= readText(manifestPath);
	success&= UNIT_TEST_CHECK(text.compare(0, originalMembers.size(), originalMembers) == 0);
	success&= UNIT_TEST_CHECK(text.find("\"matte\":") > originalMembers.size()
							  && text.find("\"matte\":") != std::string::npos);

	// Running again replaces the member in place
	info.bandPx= 32;
	success&= UNIT_TEST_CHECK(ShotMatteExport::writeMatteToShotManifest(manifestPath, info, error));
	text= readText(manifestPath);
	success&= UNIT_TEST_CHECK(text.compare(0, originalMembers.size(), originalMembers) == 0);
	success&= UNIT_TEST_CHECK(text.find("\"matte\":") == text.rfind("\"matte\":"));
	success&= UNIT_TEST_CHECK(ShotReader::parseShotManifest(manifestPath, pt, error));
	success&= UNIT_TEST_CHECK(pt["matte"]["band_px"].as_integer<int>() == 32);
	success&= UNIT_TEST_CHECK(pt.has_key("from_a_newer_writer"));

	// Anything but a shot manifest is left alone
	writeText(fixture.shotFolder / ShotExport::k_cameraFileName, "{\"format\": \"mikan-pose-track\", \"version\": 1}");
	success&= UNIT_TEST_CHECK(
		!ShotMatteExport::writeMatteToShotManifest(fixture.shotFolder / ShotExport::k_cameraFileName, info, error));
	success&=
		UNIT_TEST_CHECK(readText(fixture.shotFolder / ShotExport::k_cameraFileName).find("matte") == std::string::npos);
	UNIT_TEST_COMPLETE()
}

bool run_shot_matte_tests()
{
	UNIT_TEST_MODULE_BEGIN("shot_matte")
	UNIT_TEST_MODULE_CALL_TEST(shot_matte_test_sources);
	UNIT_TEST_MODULE_CALL_TEST(shot_matte_test_moved_meshes);
	UNIT_TEST_MODULE_CALL_TEST(shot_matte_test_label_images);
	UNIT_TEST_MODULE_CALL_TEST(shot_matte_test_manifest_rewrite);
	UNIT_TEST_MODULE_END()
}
