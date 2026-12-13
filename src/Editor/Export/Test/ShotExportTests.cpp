#include "ShotExportTests.h"
#include "unit_test.h"

#include "AudioIndex.h"
#include "AvatarTrack.h"
#include "CaptureManifest.h"
#include "CapturePacker.h"
#include "FrameMap.h"
#include "MikanCoreCAPI.h"
#include "PoseTrack.h"
#include "ShotAudioExport.h"
#include "ShotAvatarExport.h"
#include "ShotExport.h"
#include "ShotExportGather.h"
#include "SphericalHarmonics.h"

#include "opencv2/core.hpp"
#include "opencv2/imgcodecs.hpp"

#include "glm/ext/matrix_transform.hpp"
#include "glm/geometric.hpp"
#include "glm/trigonometric.hpp"

#include <configuru.hpp>

#include <atomic>
#include <cmath>
#include <cstring>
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
// The time slot of each pose track record in file order, which the loader sorts
const size_t k_fileOrder[k_frameCount]= {2, 0, 3, 1};
const char* k_avatarClientId= "Shot Export Test Client";
const char* k_avatarRecordingId= "5e1f2a3b-bbbb-4ccc-8ddd-0123456789ab";
const std::string k_shaA= "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
const std::string k_shaB= "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210";
const std::vector<uint8_t> k_modelABytes= {'g', 'l', 'T', 'F', 2, 0, 0, 0, 42};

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
		for (const size_t frameIndex : k_fileOrder)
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

// The compositor frame index the take holds in a time slot
int64_t makeCompositorFrameIndex(size_t timeSlot) { return 500 + 10 * (int64_t)timeSlot; }

// A frame map of recordCount records beside the capture, each record's frame index from its time slot
bool writeFrameMap(const std::filesystem::path& capturePath, size_t recordCount)
{
	FrameMapWriter writer(k_sessionId);
	for (size_t recordIndex= 0; recordIndex < recordCount; ++recordIndex)
		writer.append(makeCompositorFrameIndex(k_fileOrder[recordIndex % k_frameCount]));
	return writer.writeToFile(FrameMap::sidecarPathForCapture(capturePath));
}

glm::mat4 makeAvatarRoot(int variant)
{
	glm::mat4 root= glm::translate(glm::mat4(1.f), glm::vec3(0.2f * (float)variant, 0.f, -0.3f));
	return glm::rotate(root, 0.4f * (float)variant, glm::vec3(0.f, 1.f, 0.f));
}

struct RowMajorMatrix
{
	float values[16]= {};
};

RowMajorMatrix toRowMajor(const glm::mat4& matrix)
{
	RowMajorMatrix rowMajor= {};
	for (int row= 0; row < 4; ++row)
	{
		for (int column= 0; column < 4; ++column)
			rowMajor.values[row * 4 + column]= matrix[column][row];
	}
	return rowMajor;
}

// count floats starting at base: base, base + 1, ...
std::vector<float> makeFloats(float base, size_t count)
{
	std::vector<float> values(count);
	for (size_t index= 0; index < count; ++index)
		values[index]= base + (float)index;
	return values;
}

bool writeAvatarPose(MikanContext context, int32_t avatarId, size_t timeSlotOrUnmapped, int rootVariant,
					 float jointBase, size_t jointFloats, const std::vector<float>& morphs)
{
	const RowMajorMatrix root= toRowMajor(makeAvatarRoot(rootVariant));
	const std::vector<float> joints= makeFloats(jointBase, jointFloats);
	const int64_t frameIndex= timeSlotOrUnmapped < k_frameCount ? makeCompositorFrameIndex(timeSlotOrUnmapped)
																: 900 + (int64_t)timeSlotOrUnmapped;
	return Mikan_WriteAvatarPose(context, avatarId, frameIndex, root.values, joints.empty() ? nullptr : joints.data(),
								 (uint32_t)joints.size(), morphs.empty() ? nullptr : morphs.data(),
								 (uint32_t)morphs.size())
		   == MikanCoreResult_Success;
}

const size_t k_unmappedSlot= 99;

// One client's avatar track beside the capture, written through the client SDK:
//	Alice (two joints, one morph target, model A) at slots 1, 3, unmapped, 0, then 3 again
//	Bob (one joint, model B) at slot 2
//	a second Alice (one joint, model A) at slot 2
//	Dan (one joint, model B) only at an unmapped frame
// Model A's file is beside the capture and model B's is not.
bool writeAvatarSidecars(const std::filesystem::path& capturePath)
{
	MikanContext context= nullptr;
	if (Mikan_Initialize(k_avatarClientId, MikanLogLevel_Error, nullptr, &context) != MikanCoreResult_Success
		|| context == nullptr)
		return false;

	const int32_t parentsTwo[2]= {-1, 0};
	const int32_t parentsOne[1]= {-1};
	const std::vector<float> restTwo= makeFloats(0.5f, 14);
	const std::vector<float> restOne= makeFloats(0.25f, 7);

	MikanAvatarDescriptor alice= {};
	alice.avatar_id= 7;
	alice.name= "Alice";
	alice.model_sha256= k_shaA.c_str();
	alice.joint_count= 2;
	alice.joint_names= "hips\nspine";
	alice.joint_parents= parentsTwo;
	alice.rest_pose= restTwo.data();
	alice.morph_target_count= 1;
	alice.morph_target_names= "blink";

	MikanAvatarDescriptor bob= {};
	bob.avatar_id= 9;
	bob.name= "Bob";
	bob.model_sha256= k_shaB.c_str();
	bob.joint_count= 1;
	bob.joint_names= "root";
	bob.joint_parents= parentsOne;
	bob.rest_pose= restOne.data();

	MikanAvatarDescriptor secondAlice= bob;
	secondAlice.avatar_id= 11;
	secondAlice.name= "Alice";
	secondAlice.model_sha256= k_shaA.c_str();

	MikanAvatarDescriptor dan= bob;
	dan.avatar_id= 12;
	dan.name= "Dan";

	bool bSuccess= Mikan_OpenAvatarDataBuffer(context, k_avatarRecordingId) == MikanCoreResult_Success;
	bSuccess&= Mikan_RegisterAvatar(context, &alice) == MikanCoreResult_Success;
	bSuccess&= Mikan_RegisterAvatar(context, &bob) == MikanCoreResult_Success;
	bSuccess&= Mikan_RegisterAvatar(context, &secondAlice) == MikanCoreResult_Success;
	bSuccess&= Mikan_RegisterAvatar(context, &dan) == MikanCoreResult_Success;
	bSuccess&= writeAvatarPose(context, 7, 1, 1, 10.f, 14, {0.1f});
	bSuccess&= writeAvatarPose(context, 7, 3, 3, 30.f, 14, {0.3f});
	bSuccess&= writeAvatarPose(context, 7, k_unmappedSlot, 9, 90.f, 14, {0.9f});
	bSuccess&= writeAvatarPose(context, 7, 0, 0, 0.f, 14, {0.f});
	bSuccess&= writeAvatarPose(context, 7, 3, 4, 40.f, 14, {0.4f});
	bSuccess&= writeAvatarPose(context, 9, 2, 2, 20.f, 7, {});
	bSuccess&= writeAvatarPose(context, 11, 2, 5, 50.f, 7, {});
	bSuccess&= writeAvatarPose(context, 12, k_unmappedSlot + 1, 6, 60.f, 7, {});
	bSuccess&= Mikan_CloseAvatarDataBuffer(context) == MikanCoreResult_Success;
	Mikan_Shutdown(context);

	// The SDK names its buffer from the client name and the recording id, each sanitized
	const std::filesystem::path bufferPath=
		std::filesystem::temp_directory_path()
		/ ("mikan_avatars_" + AvatarTrack::sanitizeClientName(k_avatarClientId) + "_"
		   + AvatarTrack::sanitizeClientName(k_avatarRecordingId) + ".mkavtrk");
	std::error_code ec;
	if (bSuccess)
	{
		std::filesystem::copy_file(bufferPath, AvatarTrack::trackSidecarPathForCapture(capturePath, k_avatarClientId),
								   std::filesystem::copy_options::overwrite_existing, ec);
		bSuccess&= !ec;
	}
	std::filesystem::remove(bufferPath, ec);

	writeBytes(AvatarTrack::modelSidecarPathForCapture(capturePath, k_shaA), k_modelABytes);
	return bSuccess;
}

// One avatars.bin record as written: the time, the root row-major, then jointFloats and morphFloats floats
struct ShotAvatarRecord
{
	int64_t timeUs= 0;
	glm::mat4 rootToWorld= glm::mat4(1.f);
	std::vector<float> joints;
	std::vector<float> morphs;
};

size_t shotAvatarRecordBytes(size_t jointFloats, size_t morphFloats)
{
	return sizeof(int64_t) + sizeof(float) * (16 + jointFloats + morphFloats);
}

ShotAvatarRecord readShotAvatarRecord(const std::vector<uint8_t>& bytes, size_t offset, size_t jointFloats,
									  size_t morphFloats)
{
	ShotAvatarRecord record;
	std::memcpy(&record.timeUs, bytes.data() + offset, sizeof(int64_t));
	offset+= sizeof(int64_t);

	float rowMajor[16];
	std::memcpy(rowMajor, bytes.data() + offset, sizeof(rowMajor));
	offset+= sizeof(rowMajor);
	for (int row= 0; row < 4; ++row)
	{
		for (int column= 0; column < 4; ++column)
			record.rootToWorld[column][row]= rowMajor[row * 4 + column];
	}

	record.joints.resize(jointFloats);
	if (jointFloats > 0)
		std::memcpy(record.joints.data(), bytes.data() + offset, sizeof(float) * jointFloats);
	offset+= sizeof(float) * jointFloats;

	record.morphs.resize(morphFloats);
	if (morphFloats > 0)
		std::memcpy(record.morphs.data(), bytes.data() + offset, sizeof(float) * morphFloats);
	return record;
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
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_avatars);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_avatars_need_a_matching_frame_map);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_stencil_from_another_session_is_refused);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_audio_stems);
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
	// A take with no avatar sidecars
	success&= UNIT_TEST_CHECK(!shot.has_key("avatars"));
	success&= UNIT_TEST_CHECK(!std::filesystem::exists(request.outputDirectory / ShotAvatarExport::k_tableFileName));
	success&= UNIT_TEST_CHECK(!std::filesystem::exists(request.outputDirectory / ShotAvatarExport::k_recordsFileName));
	success&= UNIT_TEST_CHECK(!std::filesystem::exists(request.outputDirectory / ShotAvatarExport::k_modelsFolderName));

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

bool shot_export_test_avatars()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN("a recorded take's avatars join the pose track by frame index and go into the world")
	FixtureDir fixture;
	std::filesystem::path capturePath;
	success&= UNIT_TEST_CHECK(packCapture(fixture, eCaptureKind::trackcamera, makeMovieBytes(), capturePath));
	success&= UNIT_TEST_CHECK(success && writeFrameMap(capturePath, k_frameCount));
	success&= UNIT_TEST_CHECK(success && writeAvatarSidecars(capturePath));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	const ShotExportRequest request= makeRequest(fixture, capturePath);
	std::string error;
	success&= UNIT_TEST_CHECK(runExport(request, error) == eShotExportState::succeeded);

	configuru::Config shot;
	success&= UNIT_TEST_CHECK(parseJsonFile(request.outputDirectory / ShotExporter::k_shotFileName, shot));
	configuru::Config table;
	success&= UNIT_TEST_CHECK(parseJsonFile(request.outputDirectory / ShotAvatarExport::k_tableFileName, table));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	success&= UNIT_TEST_CHECK(shot["version"].as_integer<int>() == 1);
	success&= UNIT_TEST_CHECK(shot["avatars"].as_string() == "avatars.json");
	success&= UNIT_TEST_CHECK(table["format"].as_string() == "mikan-shot-avatars");
	success&= UNIT_TEST_CHECK(table["version"].as_integer<int>() == 1);

	// Dan has no record on a frame the take holds, so he is left out
	const auto& avatars= table["avatars"].as_array();
	success&= UNIT_TEST_CHECK(avatars.size() == 3);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	const configuru::Config& alice= avatars[0];
	const configuru::Config& bob= avatars[1];
	const configuru::Config& secondAlice= avatars[2];
	const size_t aliceRecordBytes= shotAvatarRecordBytes(14, 1);
	const size_t oneJointRecordBytes= shotAvatarRecordBytes(7, 0);

	success&= UNIT_TEST_CHECK(alice["name"].as_string() == "Alice");
	success&= UNIT_TEST_CHECK(alice["client_id"].as_string() == k_avatarClientId);
	success&= UNIT_TEST_CHECK(alice["model_sha256"].as_string() == k_shaA);
	success&= UNIT_TEST_CHECK(alice["model"].as_string() == "avatars/" + k_shaA + ".vrm");
	success&= UNIT_TEST_CHECK(alice["joint_names"].as_array().size() == 2);
	success&= UNIT_TEST_CHECK(alice["joint_names"][1].as_string() == "spine");
	success&= UNIT_TEST_CHECK(alice["joint_parents"].as_array().size() == 2);
	success&= UNIT_TEST_CHECK(alice["joint_parents"][0].as_integer<int>() == -1);
	success&= UNIT_TEST_CHECK(alice["joint_parents"][1].as_integer<int>() == 0);
	success&= UNIT_TEST_CHECK(alice["rest_pose"].as_array().size() == 14);
	success&= UNIT_TEST_CHECK(alice["rest_pose"][13].as_float() == 13.5f);
	success&= UNIT_TEST_CHECK(alice["morph_target_names"].as_array().size() == 1);
	success&= UNIT_TEST_CHECK(alice["morph_target_names"][0].as_string() == "blink");
	success&= UNIT_TEST_CHECK(alice["record_count"].as_integer<int>() == 3);
	success&= UNIT_TEST_CHECK(alice["record_offset"].as_integer<int64_t>() == 0);

	// Bob's model was never uploaded
	success&= UNIT_TEST_CHECK(bob["name"].as_string() == "Bob");
	success&= UNIT_TEST_CHECK(bob["model_sha256"].as_string() == k_shaB);
	success&= UNIT_TEST_CHECK(!bob.has_key("model"));
	success&= UNIT_TEST_CHECK(bob["morph_target_names"].as_array().empty());
	success&= UNIT_TEST_CHECK(bob["record_count"].as_integer<int>() == 1);
	success&= UNIT_TEST_CHECK(bob["record_offset"].as_integer<int64_t>() == (int64_t)(3 * aliceRecordBytes));

	success&= UNIT_TEST_CHECK(secondAlice["name"].as_string() == "Alice_2");
	success&= UNIT_TEST_CHECK(secondAlice["model"].as_string() == "avatars/" + k_shaA + ".vrm");
	success&= UNIT_TEST_CHECK(secondAlice["record_count"].as_integer<int>() == 1);
	success&= UNIT_TEST_CHECK(secondAlice["record_offset"].as_integer<int64_t>()
							  == (int64_t)(3 * aliceRecordBytes + oneJointRecordBytes));

	// Model A copied once, model B absent
	const std::filesystem::path modelsDir= request.outputDirectory / ShotAvatarExport::k_modelsFolderName;
	success&= UNIT_TEST_CHECK(countEntries(modelsDir) == 1);
	success&= UNIT_TEST_CHECK(readBytes(modelsDir / (k_shaA + ".vrm")) == k_modelABytes);

	const std::vector<uint8_t> records= readBytes(request.outputDirectory / ShotAvatarExport::k_recordsFileName);
	success&= UNIT_TEST_CHECK(records.size() == 3 * aliceRecordBytes + 2 * oneJointRecordBytes);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	// Alice in time order: slot 0, slot 1, then slot 3 from the later of the two records on it. The record
	// on an unmapped frame is gone.
	const glm::mat4 takeToWorld= makeTakeToWorld();
	const size_t aliceSlots[3]= {0, 1, 3};
	const int aliceRoots[3]= {0, 1, 4};
	const float aliceJointBases[3]= {0.f, 10.f, 40.f};
	const float aliceMorphs[3]= {0.f, 0.1f, 0.4f};
	for (size_t index= 0; index < 3; ++index)
	{
		const ShotAvatarRecord record= readShotAvatarRecord(records, index * aliceRecordBytes, 14, 1);
		success&= UNIT_TEST_CHECK(record.timeUs == (int64_t)aliceSlots[index] * k_framePeriodUs);
		success&= UNIT_TEST_CHECK(
			maxElementDifference(record.rootToWorld, takeToWorld * makeAvatarRoot(aliceRoots[index])) < 1e-5f);
		success&= UNIT_TEST_CHECK(record.joints == makeFloats(aliceJointBases[index], 14));
		success&= UNIT_TEST_CHECK(record.morphs.size() == 1 && record.morphs[0] == aliceMorphs[index]);
	}

	const ShotAvatarRecord bobRecord= readShotAvatarRecord(records, 3 * aliceRecordBytes, 7, 0);
	success&= UNIT_TEST_CHECK(bobRecord.timeUs == 2 * k_framePeriodUs);
	success&= UNIT_TEST_CHECK(maxElementDifference(bobRecord.rootToWorld, takeToWorld * makeAvatarRoot(2)) < 1e-5f);
	success&= UNIT_TEST_CHECK(bobRecord.joints == makeFloats(20.f, 7));

	const ShotAvatarRecord secondAliceRecord=
		readShotAvatarRecord(records, 3 * aliceRecordBytes + oneJointRecordBytes, 7, 0);
	success&= UNIT_TEST_CHECK(secondAliceRecord.timeUs == 2 * k_framePeriodUs);
	success&=
		UNIT_TEST_CHECK(maxElementDifference(secondAliceRecord.rootToWorld, takeToWorld * makeAvatarRoot(5)) < 1e-5f);
	success&= UNIT_TEST_CHECK(secondAliceRecord.joints == makeFloats(50.f, 7));
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_avatars_need_a_matching_frame_map()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN("avatars with no frame map, or one that does not match the pose track, are left out")
	FixtureDir fixture;
	std::filesystem::path capturePath;
	success&= UNIT_TEST_CHECK(packCapture(fixture, eCaptureKind::trackcamera, makeMovieBytes(), capturePath));
	success&= UNIT_TEST_CHECK(success && writeAvatarSidecars(capturePath));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	for (int attempt= 0; attempt < 2; ++attempt)
	{
		// First no frame map, then one a record short
		if (attempt == 1)
			success&= UNIT_TEST_CHECK(writeFrameMap(capturePath, k_frameCount - 1));

		const ShotExportRequest request= makeRequest(fixture, capturePath);
		std::string error;
		success&= UNIT_TEST_CHECK(runExport(request, error) == eShotExportState::succeeded);

		configuru::Config shot;
		success&= UNIT_TEST_CHECK(parseJsonFile(request.outputDirectory / ShotExporter::k_shotFileName, shot));
		if (!success)
		{
			UNIT_TEST_COMPLETE()
		}

		success&= UNIT_TEST_CHECK(!shot.has_key("avatars"));
		success&=
			UNIT_TEST_CHECK(!std::filesystem::exists(request.outputDirectory / ShotAvatarExport::k_tableFileName));
		success&=
			UNIT_TEST_CHECK(!std::filesystem::exists(request.outputDirectory / ShotAvatarExport::k_recordsFileName));
		success&=
			UNIT_TEST_CHECK(!std::filesystem::exists(request.outputDirectory / ShotAvatarExport::k_modelsFolderName));
	}
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_stencil_from_another_session_is_refused()
{
	UNIT_TEST_BEGIN("a stencil aligned to another session of the exported source refuses the export")
	const MikanVideoSourceID exportedSourceId= 3;
	const MikanVideoSourceID otherSourceId= 4;
	const std::string exportedSessionId= "session_a";

	// Aligned to another session of the exported source
	success&= UNIT_TEST_CHECK(
		isStencilAlignedToAnotherSession(exportedSourceId, "session_b", exportedSourceId, exportedSessionId));

	// Aligned to the session being exported
	success&= UNIT_TEST_CHECK(
		!isStencilAlignedToAnotherSession(exportedSourceId, exportedSessionId, exportedSourceId, exportedSessionId));

	// Aligned to no source, as a hand-placed or depth proxy stencil is
	success&=
		UNIT_TEST_CHECK(!isStencilAlignedToAnotherSession(INVALID_MIKAN_ID, "", exportedSourceId, exportedSessionId));

	// Aligned to another source
	success&= UNIT_TEST_CHECK(
		!isStencilAlignedToAnotherSession(otherSourceId, "session_b", exportedSourceId, exportedSessionId));

	// Aligned to the exported source with no session recorded
	success&=
		UNIT_TEST_CHECK(!isStencilAlignedToAnotherSession(exportedSourceId, "", exportedSourceId, exportedSessionId));
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_audio_stems()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN("the take's audio stems are copied under audio/ and described in shot.json, a missing one left out")
	FixtureDir fixture;
	std::filesystem::path capturePath;
	success&= UNIT_TEST_CHECK(packCapture(fixture, eCaptureKind::trackcamera, makeMovieBytes(), capturePath));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	// No audio index, no audio member
	{
		const ShotExportRequest request= makeRequest(fixture, capturePath);
		std::string error;
		success&= UNIT_TEST_CHECK(runExport(request, error) == eShotExportState::succeeded);
		configuru::Config shotConfig;
		success&= UNIT_TEST_CHECK(parseJsonFile(request.outputDirectory / ShotExporter::k_shotFileName, shotConfig));
		success&= UNIT_TEST_CHECK(!shotConfig.has_key("audio"));
		success&=
			UNIT_TEST_CHECK(!std::filesystem::exists(request.outputDirectory / ShotAudioExport::k_audioFolderName));
	}

	// More than one copy chunk, so the copy crosses a chunk boundary
	const std::vector<uint8_t> stemBytes= makeMovieBytes();
	writeBytes(AudioIndex::stemPathForCapture(capturePath, "mic"), stemBytes);

	AudioIndex index;
	index.setSessionId(k_sessionId);

	AudioStemRecord micStem;
	micStem.label= "mic";
	micStem.kind= eAudioStemKind::Input;
	micStem.deviceName= "Test Microphone";
	micStem.file= AudioIndex::stemPathForCapture(capturePath, "mic").filename().string();
	micStem.sampleRate= 96000;
	micStem.channelCount= 2;
	micStem.sampleKind= eAudioSampleKind::Float32;
	micStem.frameCount= 5760000;
	// Frame 0 a microsecond off plate zero, and an anchor that goes back in time, which the shot drops
	micStem.anchors= {{0, 1}, {96000, 1000021}, {192000, 900000}, {288000, 3000050}};
	index.addStem(micStem);

	AudioStemRecord deskStem= micStem;
	deskStem.label= "desk";
	deskStem.kind= eAudioStemKind::Loopback;
	deskStem.file= AudioIndex::stemPathForCapture(capturePath, "desk").filename().string();
	index.addStem(deskStem);
	success&= UNIT_TEST_CHECK(index.writeToFile(AudioIndex::sidecarPathForCapture(capturePath)));

	const ShotExportRequest request= makeRequest(fixture, capturePath);
	std::string error;
	success&= UNIT_TEST_CHECK(runExport(request, error) == eShotExportState::succeeded);
	success&= UNIT_TEST_CHECK(error.empty());

	configuru::Config shotConfig;
	success&= UNIT_TEST_CHECK(parseJsonFile(request.outputDirectory / ShotExporter::k_shotFileName, shotConfig));
	success&= UNIT_TEST_CHECK(shotConfig.has_key("audio") && shotConfig["audio"].has_key("stems"));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	// The loopback stem's file is missing, so only the input stem is in the shot
	const configuru::Config& stems= shotConfig["audio"]["stems"];
	success&= UNIT_TEST_CHECK(stems.is_array() && stems.array_size() == 1);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	const configuru::Config& stem= stems[0];
	success&= UNIT_TEST_CHECK(stem["label"].as_string() == "mic");
	success&= UNIT_TEST_CHECK(stem["kind"].as_string() == "input");
	success&= UNIT_TEST_CHECK(stem["file"].as_string() == "audio/mic.wav");
	success&= UNIT_TEST_CHECK(stem["sample_rate"].as_integer<int64_t>() == 96000);
	success&= UNIT_TEST_CHECK(stem["channel_count"].as_integer<int64_t>() == 2);
	success&= UNIT_TEST_CHECK(stem["sample_format"].as_string() == "f32");
	success&= UNIT_TEST_CHECK(stem["frame_count"].as_integer<int64_t>() == 5760000);

	const int64_t expectedAnchors[3][2]= {{0, 0}, {96000, 1000021}, {288000, 3000050}};
	const configuru::Config& anchors= stem["anchors"];
	success&= UNIT_TEST_CHECK(anchors.is_array() && anchors.array_size() == 3);
	if (success)
	{
		for (size_t anchorIndex= 0; anchorIndex < 3; ++anchorIndex)
		{
			const configuru::Config& anchor= anchors[anchorIndex];
			success&= UNIT_TEST_CHECK(anchor.is_array() && anchor.array_size() == 2);
			if (!success)
				break;
			success&= UNIT_TEST_CHECK(anchor[0].as_integer<int64_t>() == expectedAnchors[anchorIndex][0]);
			success&= UNIT_TEST_CHECK(anchor[1].as_integer<int64_t>() == expectedAnchors[anchorIndex][1]);
		}
	}

	const std::filesystem::path audioDir= request.outputDirectory / ShotAudioExport::k_audioFolderName;
	success&= UNIT_TEST_CHECK(readBytes(audioDir / "mic.wav") == stemBytes);
	success&= UNIT_TEST_CHECK(countEntries(audioDir) == 1);
	UNIT_TEST_COMPLETE()
}
