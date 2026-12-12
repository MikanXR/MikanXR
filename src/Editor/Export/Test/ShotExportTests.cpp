#include "ShotExportTests.h"
#include "unit_test.h"

#include "CaptureManifest.h"
#include "CapturePacker.h"
#include "PoseTrack.h"
#include "ShotExport.h"
#include "SphericalHarmonics.h"

#include "opencv2/core.hpp"
#include "opencv2/imgcodecs.hpp"

#include "glm/ext/matrix_transform.hpp"
#include "glm/geometric.hpp"
#include "glm/trigonometric.hpp"

#include <configuru.hpp>

#include <atomic>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

namespace ShotExportTestsInternal
{
const int k_imageWidth= 640;
const int k_imageHeight= 480;
const char* k_sessionId= "7b1d3d4f-3333-4c4c-9d9d-0123456789ab";
const char* k_timestamp= "20261212_120000";
const size_t k_frameCount= 4;
const int64_t k_framePeriodUs= 33333;

// A throwaway project folder holding the captures, removed on destruction
struct FixtureDir
{
	std::filesystem::path root;
	std::filesystem::path projectDir;

	FixtureDir()
	{
		root= std::filesystem::temp_directory_path() / "mikan_shot_export_tests";
		std::filesystem::remove_all(root);
		projectDir= root / "project";
		std::filesystem::create_directories(projectDir / "captures");
	}

	~FixtureDir()
	{
		std::error_code ignored;
		std::filesystem::remove_all(root, ignored);
	}

	std::filesystem::path exportsDir() const { return projectDir / ShotExporter::k_exportsFolderName; }
};

std::vector<uint8_t> makeMovieBytes()
{
	// More than one copy chunk, so the copy crosses a chunk boundary
	std::vector<uint8_t> bytes(5 * 1024 * 1024 + 123);
	uint32_t state= 12345u;
	for (uint8_t& byte : bytes)
	{
		state= state * 1664525u + 1013904223u;
		byte= (uint8_t)(state >> 24);
	}
	return bytes;
}

void writeBytes(const std::filesystem::path& path, const std::vector<uint8_t>& bytes)
{
	std::ofstream file(path, std::ios::binary);
	file.write(reinterpret_cast<const char*>(bytes.data()), (std::streamsize)bytes.size());
}

std::vector<uint8_t> readBytes(const std::filesystem::path& path)
{
	std::ifstream file(path, std::ios::binary);
	return std::vector<uint8_t>(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

glm::mat4 makeFramePose(size_t frameIndex)
{
	const float angle= 0.3f * (float)frameIndex;
	glm::mat4 pose= glm::translate(glm::mat4(1.f), glm::vec3(0.1f * (float)frameIndex, 1.2f, -0.4f));
	return glm::rotate(pose, angle, glm::normalize(glm::vec3(0.2f, 1.f, 0.1f)));
}

double makeFrameFocal(size_t frameIndex) { return 500.0 + 3.0 * (double)frameIndex; }

// Packs a capture of the given kind into the project's captures folder. A
// trackcamera's track is written out of time order, which the loader sorts.
bool packCapture(const FixtureDir& fixture, eCaptureKind kind, const std::vector<uint8_t>& movieBytes,
				 std::filesystem::path& outCapturePath)
{
	const std::filesystem::path workingDir=
		fixture.root / (std::string(".take_") + CaptureKindUtils::kindToString(kind));
	std::filesystem::create_directories(workingDir);
	writeBytes(workingDir / "movie.mp4", movieBytes);

	if (kind == eCaptureKind::trackcamera)
	{
		PoseTrackWriter movieTrack(k_sessionId, k_imageWidth, k_imageHeight);
		const size_t fileOrder[k_frameCount]= {2, 0, 3, 1};
		for (const size_t frameIndex : fileOrder)
		{
			movieTrack.append((int64_t)frameIndex * k_framePeriodUs, 1000000 + (int64_t)frameIndex * k_framePeriodUs,
							  makeFramePose(frameIndex), makeFrameFocal(frameIndex), makeFrameFocal(frameIndex) + 1.0,
							  0.5 * k_imageWidth, 0.5 * k_imageHeight + 2.0);
		}
		if (!movieTrack.writeToFile(workingDir / "movie.pose.json"))
			return false;
	}

	CapturePackRequest request;
	request.kind= kind;
	request.workingDir= workingDir;
	request.outputPath=
		fixture.projectDir / "captures" / (std::string("take") + CaptureKindUtils::kindToExtension(kind));
	request.sessionId= k_sessionId;
	request.poseSpace= eCapturePoseSpace::arkit_world;
	request.producer= CaptureManifest::makeEditorProducer();

	std::string error;
	if (!CapturePacker::pack(request, error))
		return false;

	outCapturePath= request.outputPath;
	return true;
}

glm::mat4 makeTakeToWorld()
{
	glm::mat4 takeToWorld= glm::translate(glm::mat4(1.f), glm::vec3(1.5f, -0.25f, 2.f));
	return glm::rotate(takeToWorld, glm::radians(35.f), glm::normalize(glm::vec3(0.3f, 1.f, -0.2f)));
}

ShotExportRequest makeRequest(const FixtureDir& fixture, const std::filesystem::path& capturePath)
{
	ShotExportRequest request;
	request.capturePath= capturePath;
	request.takeToWorld= makeTakeToWorld();
	request.outputDirectory= ShotExporter::makeOutputDirectory(fixture.projectDir, capturePath, k_timestamp);
	request.producer= CaptureManifest::makeEditorProducer();
	return request;
}

eShotExportState runExport(const ShotExportRequest& request, std::string& outError, bool bCancelled= false)
{
	std::atomic<bool> bCancel= bCancelled;
	std::atomic<float> progress= 0.f;
	return ShotExporter::run(request, bCancel, progress, outError);
}

bool parseJsonFile(const std::filesystem::path& path, configuru::Config& outConfig)
{
	if (!std::filesystem::is_regular_file(path))
		return false;

	try
	{
		outConfig= configuru::parse_file(path.string(), configuru::JSON);
		return true;
	}
	catch (std::exception&)
	{
		return false;
	}
}

glm::mat4 rowMajorConfigToMatrix(const configuru::Config& values)
{
	glm::mat4 matrix(1.f);
	const auto& array= values.as_array();
	for (int row= 0; row < 4; ++row)
	{
		for (int column= 0; column < 4; ++column)
		{
			matrix[column][row]= array[row * 4 + column].as_float();
		}
	}
	return matrix;
}

glm::vec3 configToVector(const configuru::Config& values)
{
	const auto& array= values.as_array();
	return glm::vec3(array[0].as_float(), array[1].as_float(), array[2].as_float());
}

float maxElementDifference(const glm::mat4& a, const glm::mat4& b)
{
	float maxDifference= 0.f;
	for (int column= 0; column < 4; ++column)
	{
		for (int row= 0; row < 4; ++row)
		{
			maxDifference= std::max(maxDifference, std::fabs(a[column][row] - b[column][row]));
		}
	}
	return maxDifference;
}

size_t countEntries(const std::filesystem::path& directory)
{
	std::error_code ec;
	if (!std::filesystem::is_directory(directory, ec))
		return 0;

	size_t count= 0;
	for (auto it= std::filesystem::directory_iterator(directory, ec); it != std::filesystem::directory_iterator(); ++it)
	{
		++count;
	}
	return count;
}

// One strong light along stageDirection over a dim ambient term: the projection
// of a narrow lobe onto the order-2 basis, which peaks along that direction
SHLightingEnvironment makeDirectionalEnvironment(const glm::vec3& stageDirection)
{
	float basis[k_shCoefficientCount];
	sh_eval_basis(stageDirection, basis);

	SHLightingEnvironment environment;
	for (int index= 0; index < k_shCoefficientCount; ++index)
	{
		environment.coefficients[index]= glm::vec3(2.f, 1.5f, 1.f) * basis[index];
	}
	environment.coefficients[0]+= glm::vec3(0.1f);
	return environment;
}
} // namespace ShotExportTestsInternal

bool run_shot_export_tests()
{
	UNIT_TEST_MODULE_BEGIN("shot_export")
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_output_directory_naming);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_camera_track_and_plate);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_shot_manifest_and_meshes);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_lighting_and_environment_map);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_refused_and_cancelled_exports_leave_nothing);
	UNIT_TEST_MODULE_END()
}

bool shot_export_test_output_directory_naming()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN("the shot folder is named after the capture and the time, and never reuses a folder")
	FixtureDir fixture;
	const std::filesystem::path capturePath= fixture.projectDir / "captures" / "take_1.trackcamera";

	const std::filesystem::path first= ShotExporter::makeOutputDirectory(fixture.projectDir, capturePath, k_timestamp);
	success&= UNIT_TEST_CHECK(first == fixture.exportsDir() / (std::string("take_1_") + k_timestamp));
	success&= UNIT_TEST_CHECK(ShotExporter::makeWorkingDirectory(first)
							  == fixture.exportsDir() / (std::string(".export_take_1_") + k_timestamp));

	// A folder of that name, finished or in progress, moves the next one aside
	std::filesystem::create_directories(first);
	const std::filesystem::path second= ShotExporter::makeOutputDirectory(fixture.projectDir, capturePath, k_timestamp);
	success&= UNIT_TEST_CHECK(second == fixture.exportsDir() / (std::string("take_1_") + k_timestamp + "_2"));

	std::filesystem::create_directories(ShotExporter::makeWorkingDirectory(second));
	const std::filesystem::path third= ShotExporter::makeOutputDirectory(fixture.projectDir, capturePath, k_timestamp);
	success&= UNIT_TEST_CHECK(third == fixture.exportsDir() / (std::string("take_1_") + k_timestamp + "_3"));
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_camera_track_and_plate()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN("the camera track carries every frame into the world and the plate is the movie byte for byte")
	FixtureDir fixture;
	const std::vector<uint8_t> movieBytes= makeMovieBytes();
	std::filesystem::path capturePath;
	success&= UNIT_TEST_CHECK(packCapture(fixture, eCaptureKind::trackcamera, movieBytes, capturePath));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	const ShotExportRequest request= makeRequest(fixture, capturePath);
	std::string error;
	success&= UNIT_TEST_CHECK(runExport(request, error) == eShotExportState::succeeded);
	success&= UNIT_TEST_CHECK(error.empty());
	success&= UNIT_TEST_CHECK(!std::filesystem::exists(ShotExporter::makeWorkingDirectory(request.outputDirectory)));

	configuru::Config cameraConfig;
	success&= UNIT_TEST_CHECK(parseJsonFile(request.outputDirectory / ShotExporter::k_cameraFileName, cameraConfig));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	PoseTrack cameraTrack;
	success&= UNIT_TEST_CHECK(cameraTrack.loadFromJSON(cameraConfig));
	success&= UNIT_TEST_CHECK(cameraTrack.getSessionId() == k_sessionId);
	success&= UNIT_TEST_CHECK(cameraTrack.getImageWidth() == k_imageWidth);
	success&= UNIT_TEST_CHECK(cameraTrack.getImageHeight() == k_imageHeight);
	success&= UNIT_TEST_CHECK(!cameraTrack.hasDepthTrack());
	success&= UNIT_TEST_CHECK(cameraTrack.getFrameCount() == k_frameCount);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	const glm::mat4 takeToWorld= makeTakeToWorld();
	for (size_t frameIndex= 0; frameIndex < k_frameCount; ++frameIndex)
	{
		const PoseTrackFrame& frame= cameraTrack.getFrame(frameIndex);
		// Written in time order, whatever order the capture's track was in
		success&= UNIT_TEST_CHECK(frame.fileIndex == frameIndex);
		success&= UNIT_TEST_CHECK(frame.timeUs == (int64_t)frameIndex * k_framePeriodUs);
		success&= UNIT_TEST_CHECK(frame.captureTimestampUs == 1000000 + (int64_t)frameIndex * k_framePeriodUs);
		success&= UNIT_TEST_CHECK(frame.fx == makeFrameFocal(frameIndex));
		success&= UNIT_TEST_CHECK(frame.fy == makeFrameFocal(frameIndex) + 1.0);
		success&= UNIT_TEST_CHECK(frame.cx == 0.5 * k_imageWidth);
		success&= UNIT_TEST_CHECK(frame.cy == 0.5 * k_imageHeight + 2.0);
		success&=
			UNIT_TEST_CHECK(maxElementDifference(frame.cameraToWorld, takeToWorld * makeFramePose(frameIndex)) < 1e-5f);
	}

	success&= UNIT_TEST_CHECK(readBytes(request.outputDirectory / "plate.mp4") == movieBytes);
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_shot_manifest_and_meshes()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN("shot.json describes the folder, a mesh round-trips, and no lighting means no lighting keys")
	FixtureDir fixture;
	std::filesystem::path capturePath;
	success&= UNIT_TEST_CHECK(packCapture(fixture, eCaptureKind::trackcamera, makeMovieBytes(), capturePath));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	ShotExportRequest request= makeRequest(fixture, capturePath);
	ShotExportMesh tableMesh;
	tableMesh.name= "Table/Top";
	tableMesh.glbBytes= {'g', 'l', 'T', 'F', 1, 2, 3, 4};
	tableMesh.worldTransform= glm::rotate(glm::translate(glm::mat4(1.f), glm::vec3(0.5f, 0.f, -1.f)),
										  glm::radians(20.f), glm::vec3(0.f, 1.f, 0.f));
	tableMesh.bClientHoldout= false;
	request.meshes.push_back(tableMesh);

	// Sanitizes to the same stem without regard to case, so it is made unique
	ShotExportMesh roomMesh;
	roomMesh.name= "table_top";
	roomMesh.glbBytes= {9, 8, 7};
	request.meshes.push_back(roomMesh);

	std::string error;
	success&= UNIT_TEST_CHECK(runExport(request, error) == eShotExportState::succeeded);

	configuru::Config shot;
	success&= UNIT_TEST_CHECK(parseJsonFile(request.outputDirectory / ShotExporter::k_shotFileName, shot));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	success&= UNIT_TEST_CHECK(shot["format"].as_string() == "mikan-shot");
	success&= UNIT_TEST_CHECK(shot["version"].as_integer<int>() == 1);
	success&= UNIT_TEST_CHECK(shot["producer"].as_string() == CaptureManifest::makeEditorProducer());
	success&= UNIT_TEST_CHECK(!shot["created_utc"].as_string().empty());
	success&= UNIT_TEST_CHECK(shot["source"]["capture"].as_string() == "take.trackcamera");
	success&= UNIT_TEST_CHECK(shot["source"]["session_id"].as_string() == k_sessionId);
	success&= UNIT_TEST_CHECK(shot["space"]["up"].as_string() == "+Y");
	success&= UNIT_TEST_CHECK(shot["space"]["forward"].as_string() == "-Z");
	success&= UNIT_TEST_CHECK(shot["space"]["handedness"].as_string() == "right");
	success&= UNIT_TEST_CHECK(shot["space"]["units"].as_string() == "meters");
	success&= UNIT_TEST_CHECK(shot["image_width"].as_integer<int>() == k_imageWidth);
	success&= UNIT_TEST_CHECK(shot["image_height"].as_integer<int>() == k_imageHeight);
	success&= UNIT_TEST_CHECK(shot["frame_count"].as_integer<int>() == (int)k_frameCount);
	success&= UNIT_TEST_CHECK(std::fabs(shot["frame_rate"].as_double() - 1.0e6 / (double)k_framePeriodUs) < 1e-6);
	success&= UNIT_TEST_CHECK(shot["duration_us"].as_integer<int64_t>() == 3 * k_framePeriodUs);
	success&= UNIT_TEST_CHECK(shot["plate"].as_string() == "plate.mp4");
	success&= UNIT_TEST_CHECK(shot["camera"].as_string() == "camera.json");
	success&= UNIT_TEST_CHECK(!shot.has_key("lighting"));
	success&= UNIT_TEST_CHECK(!shot.has_key("environment"));
	success&= UNIT_TEST_CHECK(!std::filesystem::exists(request.outputDirectory / ShotExporter::k_lightingFileName));
	success&= UNIT_TEST_CHECK(!std::filesystem::exists(request.outputDirectory / ShotExporter::k_environmentFileName));

	const auto& meshes= shot["meshes"].as_array();
	success&= UNIT_TEST_CHECK(meshes.size() == 2);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	success&= UNIT_TEST_CHECK(meshes[0]["name"].as_string() == "Table/Top");
	success&= UNIT_TEST_CHECK(meshes[0]["file"].as_string() == "meshes/Table_Top.glb");
	success&= UNIT_TEST_CHECK(meshes[0]["client_holdout"].as_bool() == false);
	success&= UNIT_TEST_CHECK(
		maxElementDifference(rowMajorConfigToMatrix(meshes[0]["transform"]), tableMesh.worldTransform) < 1e-6f);
	success&= UNIT_TEST_CHECK(readBytes(request.outputDirectory / meshes[0]["file"].as_string()) == tableMesh.glbBytes);

	success&= UNIT_TEST_CHECK(meshes[1]["name"].as_string() == "table_top");
	success&= UNIT_TEST_CHECK(meshes[1]["file"].as_string() == "meshes/table_top_2.glb");
	success&= UNIT_TEST_CHECK(meshes[1]["client_holdout"].as_bool() == true);
	success&= UNIT_TEST_CHECK(readBytes(request.outputDirectory / meshes[1]["file"].as_string()) == roomMesh.glbBytes);
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_lighting_and_environment_map()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN("the environment map's brightest pixel looks along the light carried from stage to world")
	FixtureDir fixture;
	std::filesystem::path capturePath;
	success&= UNIT_TEST_CHECK(packCapture(fixture, eCaptureKind::trackcamera, makeMovieBytes(), capturePath));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	// A stage turned and tilted in the world, and scaled, which the export ignores
	const glm::vec3 stageLight= glm::normalize(glm::vec3(0.3f, 0.5f, -0.8f));
	glm::mat4 stageToWorld= glm::translate(glm::mat4(1.f), glm::vec3(2.f, 0.f, -3.f));
	stageToWorld= glm::rotate(stageToWorld, glm::radians(90.f), glm::vec3(0.f, 1.f, 0.f));
	stageToWorld= glm::rotate(stageToWorld, glm::radians(30.f), glm::vec3(1.f, 0.f, 0.f));
	stageToWorld= glm::scale(stageToWorld, glm::vec3(2.f));
	const glm::vec3 worldLight= glm::normalize(glm::vec3(stageToWorld * glm::vec4(stageLight, 0.f)));
	const glm::vec3 keyLight= glm::normalize(glm::vec3(0.f, 1.f, 1.f));

	ShotExportRequest request= makeRequest(fixture, capturePath);
	request.lighting.bHasLighting= true;
	request.lighting.environment= makeDirectionalEnvironment(stageLight);
	request.lighting.directionality= 0.6f;
	request.lighting.keyLightDirection= keyLight;
	request.lighting.stageToWorld= stageToWorld;

	std::string error;
	success&= UNIT_TEST_CHECK(runExport(request, error) == eShotExportState::succeeded);

	configuru::Config shot;
	success&= UNIT_TEST_CHECK(parseJsonFile(request.outputDirectory / ShotExporter::k_shotFileName, shot));
	configuru::Config lighting;
	success&= UNIT_TEST_CHECK(parseJsonFile(request.outputDirectory / ShotExporter::k_lightingFileName, lighting));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	success&= UNIT_TEST_CHECK(shot["lighting"].as_string() == "lighting.json");
	success&= UNIT_TEST_CHECK(shot["environment"]["file"].as_string() == "environment.hdr");
	success&= UNIT_TEST_CHECK(shot["environment"]["projection"].as_string() == "equirectangular");
	success&= UNIT_TEST_CHECK(shot["environment"]["width"].as_integer<int>() == 128);
	success&= UNIT_TEST_CHECK(shot["environment"]["height"].as_integer<int>() == 64);
	success&= UNIT_TEST_CHECK(shot["environment"]["center"].as_string() == "-Z");
	success&= UNIT_TEST_CHECK(shot["environment"]["right"].as_string() == "+X");
	success&= UNIT_TEST_CHECK(shot["environment"]["top"].as_string() == "+Y");

	success&= UNIT_TEST_CHECK(lighting["format"].as_string() == "mikan-shot-lighting");
	success&= UNIT_TEST_CHECK(lighting["version"].as_integer<int>() == 1);
	success&= UNIT_TEST_CHECK(lighting["space"].as_string() == "stage");
	success&= UNIT_TEST_CHECK(std::fabs(lighting["directionality"].as_float() - 0.6f) < 1e-6f);
	const auto& coefficients= lighting["sh_coefficients"].as_array();
	success&= UNIT_TEST_CHECK(coefficients.size() == 27);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	for (int coefficientIndex= 0; coefficientIndex < k_shCoefficientCount; ++coefficientIndex)
	{
		for (int channel= 0; channel < 3; ++channel)
		{
			const float expected= request.lighting.environment.coefficients[coefficientIndex][channel];
			success&=
				UNIT_TEST_CHECK(std::fabs(coefficients[coefficientIndex * 3 + channel].as_float() - expected) < 1e-6f);
		}
	}
	success&= UNIT_TEST_CHECK(glm::length(configToVector(lighting["key_light_direction"]) - keyLight) < 1e-6f);
	const glm::vec3 keyLightWorld= glm::normalize(glm::vec3(stageToWorld * glm::vec4(keyLight, 0.f)));
	success&=
		UNIT_TEST_CHECK(glm::length(configToVector(lighting["key_light_direction_world"]) - keyLightWorld) < 1e-5f);
	success&=
		UNIT_TEST_CHECK(maxElementDifference(rowMajorConfigToMatrix(lighting["stage_to_world"]), stageToWorld) < 1e-6f);

	const std::vector<uint8_t> hdrBytes= readBytes(request.outputDirectory / ShotExporter::k_environmentFileName);
	const cv::Mat environment= cv::imdecode(hdrBytes, cv::IMREAD_UNCHANGED);
	success&= UNIT_TEST_CHECK(environment.cols == 128 && environment.rows == 64);
	success&= UNIT_TEST_CHECK(environment.type() == CV_32FC3);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	int brightestRow= 0, brightestColumn= 0;
	float brightest= -1.f;
	for (int row= 0; row < environment.rows; ++row)
	{
		for (int column= 0; column < environment.cols; ++column)
		{
			const cv::Vec3f& pixel= environment.at<cv::Vec3f>(row, column);
			const float sum= pixel[0] + pixel[1] + pixel[2];
			if (sum > brightest)
			{
				brightest= sum;
				brightestRow= row;
				brightestColumn= column;
			}
		}
	}

	// The radiance falls off slowly around its peak and the file stores an 8 bit
	// mantissa, so neighbours of the true peak can tie: a few pixels' slack
	const glm::vec3 brightestDirection= ShotExporter::environmentPixelDirection(brightestColumn, brightestRow);
	success&= UNIT_TEST_CHECK(glm::dot(brightestDirection, worldLight) > std::cos(glm::radians(8.f)));

	// BGR on disk: the light is reddest, so the third channel is the largest
	const cv::Vec3f& peak= environment.at<cv::Vec3f>(brightestRow, brightestColumn);
	success&= UNIT_TEST_CHECK(peak[2] > peak[1] && peak[1] > peak[0]);
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_refused_and_cancelled_exports_leave_nothing()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN("a capture that is not a track camera, a file that is no capture, and a cancel leave no folder")
	FixtureDir fixture;
	std::filesystem::path stillCameraPath;
	success&= UNIT_TEST_CHECK(packCapture(fixture, eCaptureKind::stillcamera, makeMovieBytes(), stillCameraPath));
	std::filesystem::path trackCameraPath;
	success&= UNIT_TEST_CHECK(packCapture(fixture, eCaptureKind::trackcamera, makeMovieBytes(), trackCameraPath));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	std::string error;
	ShotExportRequest stillRequest= makeRequest(fixture, stillCameraPath);
	success&= UNIT_TEST_CHECK(runExport(stillRequest, error) == eShotExportState::failed);
	success&= UNIT_TEST_CHECK(!error.empty());
	success&= UNIT_TEST_CHECK(countEntries(fixture.exportsDir()) == 0);

	const std::filesystem::path rawMoviePath= fixture.projectDir / "captures" / "raw.mp4";
	writeBytes(rawMoviePath, {1, 2, 3, 4});
	error.clear();
	success&= UNIT_TEST_CHECK(runExport(makeRequest(fixture, rawMoviePath), error) == eShotExportState::failed);
	success&= UNIT_TEST_CHECK(!error.empty());
	success&= UNIT_TEST_CHECK(countEntries(fixture.exportsDir()) == 0);

	error.clear();
	const ShotExportRequest trackRequest= makeRequest(fixture, trackCameraPath);
	success&= UNIT_TEST_CHECK(runExport(trackRequest, error, true) == eShotExportState::cancelled);
	success&= UNIT_TEST_CHECK(countEntries(fixture.exportsDir()) == 0);

	// The worker thread cleans up after a cancel the same way
	{
		ShotExporter exporter;
		ShotExportRequest request= trackRequest;
		success&= UNIT_TEST_CHECK(exporter.start(request));
		exporter.cancel();
		while (!exporter.isFinished())
		{
			std::this_thread::yield();
		}
		const eShotExportState state= exporter.getState();
		success&= UNIT_TEST_CHECK(state == eShotExportState::cancelled || state == eShotExportState::succeeded);
		if (state == eShotExportState::cancelled)
			success&= UNIT_TEST_CHECK(countEntries(fixture.exportsDir()) == 0);
	}
	UNIT_TEST_COMPLETE()
}
