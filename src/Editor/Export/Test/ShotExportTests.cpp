#include "ShotExportTests.h"
#include "unit_test.h"

#include "AvatarTrack.h"
#include "FrameMap.h"
#include "HashUtils.h"
#include "MikanCoreCAPI.h"
#include "PoseTrack.h"
#include "RecordingRequestHandler.h"
#include "ShotAvatarExport.h"
#include "ShotAvatarJoiner.h"
#include "ShotExport.h"
#include "ShotMatteExport.h"
#include "ShotReader.h"
#include "SphericalHarmonics.h"
#include "TakeShotWriter.h"

#include "cgltf.h"

#include "opencv2/core.hpp"
#include "opencv2/imgcodecs.hpp"

#include "glm/ext/matrix_transform.hpp"
#include "glm/geometric.hpp"
#include "glm/trigonometric.hpp"

#include <configuru.hpp>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace ShotExportTestsInternal
{
const int k_imageWidth= 640;
const int k_imageHeight= 480;
const char* k_recordingId= "7b1d3d4f-3333-4c4c-9d9d-0123456789ab";
const size_t k_frameCount= 4;
const int64_t k_framePeriodUs= 33333;
// The time slot of each pose track record in file order, which the loader sorts
const size_t k_fileOrder[k_frameCount]= {2, 0, 3, 1};
const char* k_avatarClientId= "Shot Export Test Client";
const int32_t k_avatarShotIndex= 2;
const std::string k_shaA= "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
const std::string k_shaB= "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210";
const std::vector<uint8_t> k_modelABytes= {'g', 'l', 'T', 'F', 2, 0, 0, 0, 42};

// A throwaway recording folder, removed on destruction
struct FixtureDir
{
	std::filesystem::path root;
	std::filesystem::path recordingFolder;
	std::filesystem::path shotFolder;

	FixtureDir()
	{
		root= std::filesystem::temp_directory_path() / "mikan_shot_export_tests";
		std::filesystem::remove_all(root);
		recordingFolder= root / "take_20261212_120000";
		shotFolder= recordingFolder / "shot_03_Stage";
		std::filesystem::create_directories(shotFolder);
		std::filesystem::create_directories(sharedFolder());
	}

	~FixtureDir()
	{
		std::error_code ignored;
		std::filesystem::remove_all(root, ignored);
	}

	std::filesystem::path sharedFolder() const { return recordingFolder / ShotExport::k_sharedFolderName; }
};

void writeBytes(const std::filesystem::path& path, const std::vector<uint8_t>& bytes)
{
	std::filesystem::create_directories(path.parent_path());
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

glm::mat4 makeStageToWorld()
{
	glm::mat4 stageToWorld= glm::translate(glm::mat4(1.f), glm::vec3(1.5f, -0.25f, 2.f));
	return glm::rotate(stageToWorld, glm::radians(35.f), glm::normalize(glm::vec3(0.3f, 1.f, -0.2f)));
}

// A stage space track written out of time order, which the loader sorts
PoseTrack makeStageTrack()
{
	PoseTrackWriter writer(k_recordingId, k_imageWidth, k_imageHeight);
	for (const size_t frameIndex : k_fileOrder)
	{
		writer.append((int64_t)frameIndex * k_framePeriodUs, 1000000 + (int64_t)frameIndex * k_framePeriodUs,
					  makeFramePose(frameIndex), makeFrameFocal(frameIndex), makeFrameFocal(frameIndex) + 1.0,
					  0.5 * k_imageWidth, 0.5 * k_imageHeight + 2.0);
	}

	PoseTrack track;
	track.loadFromJSON(writer.toConfig());
	return track;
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

ShotManifest makeManifest()
{
	ShotManifest manifest;
	manifest.producer= "MikanXR test";
	manifest.createdUtc= "2026-12-12T12:00:00Z";
	manifest.recordingId= k_recordingId;
	manifest.shotIndex= 2;
	manifest.sceneName= "Stage";
	manifest.sceneId= 42;
	manifest.imageWidth= k_imageWidth;
	manifest.imageHeight= k_imageHeight;
	manifest.frameCount= (int64_t)k_frameCount;
	manifest.frameRate= 1.0e6 / (double)k_framePeriodUs;
	manifest.durationUs= 3 * k_framePeriodUs;
	manifest.plateFileName= "plate.mp4";
	return manifest;
}

// The compositor frame index the shot holds in a time slot
int64_t makeCompositorFrameIndex(size_t timeSlot) { return 500 + 10 * (int64_t)timeSlot; }

// A frame map of recordCount records, each record's frame index from its time slot in file order
FrameMap makeFrameMap(size_t recordCount)
{
	FrameMapWriter writer(k_recordingId);
	for (size_t recordIndex= 0; recordIndex < recordCount; ++recordIndex)
		writer.append(makeCompositorFrameIndex(k_fileOrder[recordIndex % k_frameCount]));

	FrameMap frameMap;
	frameMap.loadFromJSON(writer.toConfig());
	return frameMap;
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

// One client's avatar track for shot k_avatarShotIndex, written through the client SDK and placed in the shot
// folder where its upload lands:
//	Alice (two joints, one morph target, model A) at slots 1, 3, unmapped, 0, then 3 again
//	Bob (one joint, model B) at slot 2
//	a second Alice (one joint, model A) at slot 2
//	Dan (one joint, model B) only at an unmapped frame
bool writeShotAvatarTrack(const std::filesystem::path& shotFolder)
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

	bool bSuccess= Mikan_OpenAvatarDataBuffer(context, k_recordingId, k_avatarShotIndex) == MikanCoreResult_Success;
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

	// The SDK names its buffer from the client name, the recording id and the shot index
	const std::filesystem::path bufferPath=
		std::filesystem::temp_directory_path()
		/ ("mikan_avatars_" + AvatarTrack::sanitizeClientName(k_avatarClientId) + "_"
		   + AvatarTrack::sanitizeClientName(k_recordingId) + "_" + std::to_string(k_avatarShotIndex) + ".mkavtrk");
	std::error_code ec;
	if (bSuccess)
	{
		const std::filesystem::path trackPath= RecordingRequestHandler::makeAvatarTrackPath(
			shotFolder, k_recordingId, k_avatarShotIndex, k_avatarClientId);
		std::filesystem::create_directories(trackPath.parent_path(), ec);
		std::filesystem::copy_file(bufferPath, trackPath, std::filesystem::copy_options::overwrite_existing, ec);
		bSuccess&= !ec;
	}
	std::filesystem::remove(bufferPath, ec);
	// The client deletes its closed buffers as it shuts down, so the copy is taken first
	Mikan_Shutdown(context);
	return bSuccess;
}

// Model A as its upload lands in the recording's shared folder
void writeSharedModelA(const std::filesystem::path& sharedFolder)
{
	writeBytes(RecordingRequestHandler::makeAvatarModelPath(sharedFolder, k_shaA), k_modelABytes);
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

// Polls a shot writer until its worker has nothing left to do
bool waitForShotWriter(TakeShotWriter& writer)
{
	const auto deadline= std::chrono::steady_clock::now() + std::chrono::seconds(30);
	while (std::chrono::steady_clock::now() < deadline)
	{
		if (writer.getState() == eTakeShotState::encoding && writer.isEncoderDone())
		{
			writer.startWriting(TakeAudioStemsResult());
		}
		writer.update();
		if (writer.isSettled() && !writer.isWorkerRunning())
			return true;
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
	return false;
}

// One pose of a one-joint avatar, written under an index, whose joints start at jointBase so the record it lands
// on says which pose it was
struct IndexedPose
{
	int64_t index= 0;
	float jointBase= 0.f;
};

// A track of the test client holding one avatar, Solo, with the poses in the order given, placed where its upload
// lands in the shot folder
bool writeIndexedPoseTrack(const std::filesystem::path& shotFolder, const std::vector<IndexedPose>& poses)
{
	MikanContext context= nullptr;
	if (Mikan_Initialize(k_avatarClientId, MikanLogLevel_Error, nullptr, &context) != MikanCoreResult_Success
		|| context == nullptr)
		return false;

	const int32_t parents[1]= {-1};
	const std::vector<float> rest= makeFloats(0.25f, 7);
	MikanAvatarDescriptor solo= {};
	solo.avatar_id= 1;
	solo.name= "Solo";
	solo.model_sha256= k_shaB.c_str();
	solo.joint_count= 1;
	solo.joint_names= "root";
	solo.joint_parents= parents;
	solo.rest_pose= rest.data();

	const RowMajorMatrix root= toRowMajor(makeAvatarRoot(0));
	bool bSuccess= Mikan_OpenAvatarDataBuffer(context, k_recordingId, k_avatarShotIndex) == MikanCoreResult_Success;
	bSuccess&= Mikan_RegisterAvatar(context, &solo) == MikanCoreResult_Success;
	for (const IndexedPose& pose : poses)
	{
		const std::vector<float> joints= makeFloats(pose.jointBase, 7);
		bSuccess&= Mikan_WriteAvatarPose(context, 1, pose.index, root.values, joints.data(), 7, nullptr, 0)
				   == MikanCoreResult_Success;
	}
	bSuccess&= Mikan_CloseAvatarDataBuffer(context) == MikanCoreResult_Success;

	const std::filesystem::path bufferPath=
		std::filesystem::temp_directory_path()
		/ ("mikan_avatars_" + AvatarTrack::sanitizeClientName(k_avatarClientId) + "_"
		   + AvatarTrack::sanitizeClientName(k_recordingId) + "_" + std::to_string(k_avatarShotIndex) + ".mkavtrk");
	std::error_code ec;
	if (bSuccess)
	{
		const std::filesystem::path trackPath= RecordingRequestHandler::makeAvatarTrackPath(
			shotFolder, k_recordingId, k_avatarShotIndex, k_avatarClientId);
		std::filesystem::create_directories(trackPath.parent_path(), ec);
		std::filesystem::copy_file(bufferPath, trackPath, std::filesystem::copy_options::overwrite_existing, ec);
		bSuccess&= !ec;
	}
	std::filesystem::remove(bufferPath, ec);
	// The client deletes its closed buffers as it shuts down, so the copy is taken first
	Mikan_Shutdown(context);
	return bSuccess;
}

// A version 2 frame map whose records, in file order, name the client frame clientFrameBySlot gives their time slot
// for clientId
FrameMap makeClientFrameMap(const std::string& clientId, const std::vector<int64_t>& clientFrameBySlot)
{
	FrameMapWriter writer(k_recordingId);
	for (size_t recordIndex= 0; recordIndex < k_frameCount; ++recordIndex)
	{
		const size_t timeSlot= k_fileOrder[recordIndex];
		writer.append(makeCompositorFrameIndex(timeSlot), {{clientId, clientFrameBySlot[timeSlot]}});
	}

	FrameMap frameMap;
	frameMap.loadFromJSON(writer.toConfig());
	return frameMap;
}

// Joins Solo's poses through the frame map and reads back, per joined record in time order, its time slot and the
// joint base of the pose it took
bool joinIndexedPoses(const std::vector<IndexedPose>& poses, const FrameMap& frameMap,
					  std::vector<std::pair<size_t, float>>& outSlotPoses)
{
	outSlotPoses.clear();

	FixtureDir fixture;
	if (!writeIndexedPoseTrack(fixture.shotFolder, poses))
		return false;

	ShotAvatarExport avatarExport;
	avatarExport.gather(ShotAvatarExport::findShotTracks(fixture.shotFolder), frameMap, makeStageTrack());
	if (!avatarExport.hasAvatars())
		return true;

	std::string error;
	if (!avatarExport.write(makeStageToWorld(), fixture.shotFolder, fixture.sharedFolder(), error))
		return false;

	const std::vector<uint8_t> records= readBytes(fixture.shotFolder / ShotExport::k_avatarRecordsFileName);
	const size_t recordBytes= shotAvatarRecordBytes(7, 0);
	if (records.size() % recordBytes != 0)
		return false;

	for (size_t offset= 0; offset < records.size(); offset+= recordBytes)
	{
		const ShotAvatarRecord record= readShotAvatarRecord(records, offset, 7, 0);
		outSlotPoses.emplace_back((size_t)(record.timeUs / k_framePeriodUs), record.joints[0]);
	}
	return true;
}

// The record of plate frame frameIndex in the track at trackOffset of tracks.bin's bytes, identity when the bytes
// fall short
glm::mat4 readTrackRecord(const std::vector<uint8_t>& bytes, int64_t trackOffset, size_t frameIndex)
{
	glm::mat4 matrix(1.f);
	const size_t recordBytes= 16 * sizeof(float);
	const size_t offset= static_cast<size_t>(trackOffset) + frameIndex * recordBytes;
	if (trackOffset < 0 || offset + recordBytes > bytes.size())
		return matrix;

	for (int row= 0; row < 4; ++row)
	{
		for (int column= 0; column < 4; ++column)
		{
			float value= 0.f;
			std::memcpy(&value, bytes.data() + offset + (row * 4 + column) * sizeof(float), sizeof(float));
			matrix[column][row]= value;
		}
	}
	return matrix;
}
// A stage space track written in time order, as the encoder writes the stage track of a shot
PoseTrack makeTimeOrderedStageTrack()
{
	PoseTrackWriter writer(k_recordingId, k_imageWidth, k_imageHeight);
	for (size_t frameIndex= 0; frameIndex < k_frameCount; ++frameIndex)
	{
		writer.append((int64_t)frameIndex * k_framePeriodUs, 1000000 + (int64_t)frameIndex * k_framePeriodUs,
					  makeFramePose(frameIndex), makeFrameFocal(frameIndex), makeFrameFocal(frameIndex) + 1.0,
					  0.5 * k_imageWidth, 0.5 * k_imageHeight + 2.0);
	}

	PoseTrack track;
	track.loadFromJSON(writer.toConfig());
	return track;
}

// The frame map of the time ordered stage track, each record's frame index from its time slot
configuru::Config makeTimeOrderedFrameMapConfig()
{
	FrameMapWriter writer(k_recordingId);
	for (size_t timeSlot= 0; timeSlot < k_frameCount; ++timeSlot)
		writer.append(makeCompositorFrameIndex(timeSlot));
	return writer.toConfig();
}

// A written shot folder as the shot writer leaves it, as far as an avatar join reads it: frames.json, camera.json
// carried into the world, and shot.json with the camera's stage and a lens whose values are not whole, with the
// client's avatar track uploaded into it
bool writeJoinableShot(const std::filesystem::path& shotFolder)
{
	std::filesystem::create_directories(shotFolder);

	ShotManifest manifest= makeManifest();
	manifest.camera.bHasCamera= true;
	manifest.camera.cameraId= 3;
	manifest.camera.stageToWorld= makeStageToWorld();
	manifest.lens.focusDistance= 1.3f;
	manifest.lens.apertureDiameterMM= 2.7f;

	std::string error;
	return ShotExport::writeJsonFileAtomically(shotFolder / ShotExport::k_framesFileName,
											   makeTimeOrderedFrameMapConfig(), error)
		   && ShotExport::writeCameraTrack(makeTimeOrderedStageTrack(), makeStageToWorld(),
										   shotFolder / ShotExport::k_cameraFileName, error)
		   && ShotExport::writeJsonFileAtomically(shotFolder / ShotExport::k_shotFileName,
												  ShotExport::makeShotConfig(manifest), error)
		   && writeShotAvatarTrack(shotFolder);
}

std::string readText(const std::filesystem::path& path)
{
	const std::vector<uint8_t> bytes= readBytes(path);
	return std::string(bytes.begin(), bytes.end());
}

// The lines of a JSON text without a trailing comma, so a member added after the last keeps the others' lines
std::vector<std::string> readJsonLines(const std::string& text)
{
	std::vector<std::string> lines;
	size_t begin= 0;
	while (begin < text.size())
	{
		size_t end= text.find('\n', begin);
		if (end == std::string::npos)
			end= text.size();
		std::string line= text.substr(begin, end - begin);
		while (!line.empty() && (line.back() == ',' || line.back() == '\r'))
			line.pop_back();
		lines.push_back(line);
		begin= end + 1;
	}
	return lines;
}

size_t countShotAvatars(const std::filesystem::path& shotFolder)
{
	configuru::Config table;
	if (!parseJsonFile(shotFolder / ShotExport::k_avatarTableFileName, table) || !table.is_object()
		|| !table.has_key("avatars"))
		return 0;
	return table["avatars"].array_size();
}

bool hasAvatarsMember(const std::filesystem::path& shotFolder)
{
	configuru::Config shot;
	return parseJsonFile(shotFolder / ShotExport::k_shotFileName, shot) && shot.is_object()
		   && shot.has_key(ShotExport::k_avatarsKey)
		   && shot[ShotExport::k_avatarsKey].as_string() == ShotExport::k_avatarTableFileName;
}
} // namespace ShotExportTestsInternal

bool shot_export_test_folder_names()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN("a shot folder is its two digit shot number and its scene's name made file safe")
	success&= UNIT_TEST_CHECK(ShotExport::makeShotFolderName(0, "Living Room") == "shot_01_Living_Room");
	success&= UNIT_TEST_CHECK(ShotExport::makeShotFolderName(11, "") == "shot_12_scene");
	success&= UNIT_TEST_CHECK(ShotExport::makeShotFolderName(99, "caf\xC3\xA9") == "shot_100_caf__");
	success&= UNIT_TEST_CHECK(ShotExport::sanitizeFileStem("CON", "x") == "CON_");
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_camera_track()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN("the camera track carries every stage pose into the world through the stage, in time order")
	FixtureDir fixture;
	const PoseTrack stageTrack= makeStageTrack();
	success&= UNIT_TEST_CHECK(stageTrack.getFrameCount() == k_frameCount);

	const glm::mat4 stageToWorld= makeStageToWorld();
	const std::filesystem::path cameraPath= fixture.shotFolder / ShotExport::k_cameraFileName;
	std::string error;
	success&= UNIT_TEST_CHECK(ShotExport::writeCameraTrack(stageTrack, stageToWorld, cameraPath, error));
	success&= UNIT_TEST_CHECK(error.empty());

	configuru::Config cameraConfig;
	success&= UNIT_TEST_CHECK(parseJsonFile(cameraPath, cameraConfig));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	PoseTrack cameraTrack;
	success&= UNIT_TEST_CHECK(cameraTrack.loadFromJSON(cameraConfig));
	success&= UNIT_TEST_CHECK(cameraTrack.getSessionId() == k_recordingId);
	success&= UNIT_TEST_CHECK(cameraTrack.getImageWidth() == k_imageWidth);
	success&= UNIT_TEST_CHECK(cameraTrack.getImageHeight() == k_imageHeight);
	success&= UNIT_TEST_CHECK(cameraTrack.getFrameCount() == k_frameCount);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	for (size_t frameIndex= 0; frameIndex < k_frameCount; ++frameIndex)
	{
		const PoseTrackFrame& frame= cameraTrack.getFrame(frameIndex);
		// Written in time order, whatever order the stage track was in
		success&= UNIT_TEST_CHECK(frame.fileIndex == frameIndex);
		success&= UNIT_TEST_CHECK(frame.timeUs == (int64_t)frameIndex * k_framePeriodUs);
		success&= UNIT_TEST_CHECK(frame.captureTimestampUs == 1000000 + (int64_t)frameIndex * k_framePeriodUs);
		success&= UNIT_TEST_CHECK(frame.fx == makeFrameFocal(frameIndex));
		success&= UNIT_TEST_CHECK(frame.fy == makeFrameFocal(frameIndex) + 1.0);
		success&= UNIT_TEST_CHECK(frame.cx == 0.5 * k_imageWidth);
		success&= UNIT_TEST_CHECK(frame.cy == 0.5 * k_imageHeight + 2.0);
		success&= UNIT_TEST_CHECK(maxElementDifference(frame.cameraToWorld, stageToWorld * makeFramePose(frameIndex))
								  < 1e-5f);
	}
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_shot_manifest()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN("shot.json carries every version 1 key, the recording, the shot index and the scene, and "
					"recording.json lists the shots")
	ShotManifest manifest= makeManifest();
	ShotManifestMesh tableMesh;
	tableMesh.name= "Table/Top";
	tableMesh.file= "../shared/meshes/" + k_shaA + ".glb";
	tableMesh.worldTransform= glm::rotate(glm::translate(glm::mat4(1.f), glm::vec3(0.5f, 0.f, -1.f)),
										  glm::radians(20.f), glm::vec3(0.f, 1.f, 0.f));
	tableMesh.bClientHoldout= false;
	manifest.meshes.push_back(tableMesh);

	const configuru::Config shot= ShotExport::makeShotConfig(manifest);
	success&= UNIT_TEST_CHECK(shot["format"].as_string() == "mikan-shot");
	success&= UNIT_TEST_CHECK(shot["version"].as_integer<int>() == 2);
	success&= UNIT_TEST_CHECK(shot["producer"].as_string() == "MikanXR test");
	success&= UNIT_TEST_CHECK(shot["created_utc"].as_string() == "2026-12-12T12:00:00Z");
	success&= UNIT_TEST_CHECK(shot["recording"].as_string() == k_recordingId);
	success&= UNIT_TEST_CHECK(shot["shot_index"].as_integer<int>() == 2);
	success&= UNIT_TEST_CHECK(shot["scene"]["name"].as_string() == "Stage");
	success&= UNIT_TEST_CHECK(shot["scene"]["id"].as_integer<int>() == 42);
	success&= UNIT_TEST_CHECK(shot["source"]["session_id"].as_string() == k_recordingId);
	success&= UNIT_TEST_CHECK(!shot["source"].has_key("capture"));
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
	// A camera left at its defaults is focused at 1 meter with depth of field off
	success&= UNIT_TEST_CHECK(shot.has_key("lens") && shot["lens"].is_object());
	success&= UNIT_TEST_CHECK(std::fabs(shot["lens"]["focus_distance"].as_double() - 1.0) < 1e-6);
	success&= UNIT_TEST_CHECK(shot["lens"]["aperture_diameter_mm"].as_double() == 0.0);
	success&= UNIT_TEST_CHECK(!shot.has_key("lighting"));
	success&= UNIT_TEST_CHECK(!shot.has_key("environment"));
	success&= UNIT_TEST_CHECK(!shot.has_key("avatars"));
	success&= UNIT_TEST_CHECK(!shot.has_key("audio"));
	success&= UNIT_TEST_CHECK(!shot.has_key("textures"));
	success&= UNIT_TEST_CHECK(!shot.has_key("shapes"));
	success&= UNIT_TEST_CHECK(!shot.has_key("lights"));
	success&= UNIT_TEST_CHECK(!shot.has_key(ShotExport::k_cameraSetupKey));

	const auto& meshes= shot["meshes"].as_array();
	success&= UNIT_TEST_CHECK(meshes.size() == 1);
	if (meshes.size() == 1)
	{
		success&= UNIT_TEST_CHECK(meshes[0]["name"].as_string() == "Table/Top");
		success&= UNIT_TEST_CHECK(meshes[0]["file"].as_string() == tableMesh.file);
		success&= UNIT_TEST_CHECK(meshes[0]["client_holdout"].as_bool() == false);
		success&= UNIT_TEST_CHECK(
			maxElementDifference(rowMajorConfigToMatrix(meshes[0]["transform"]), tableMesh.worldTransform) < 1e-6f);
	}

	manifest.bHasLighting= true;
	manifest.lens.focusDistance= 2.75f;
	manifest.lens.apertureDiameterMM= 4.5f;
	const configuru::Config fullShot= ShotExport::makeShotConfig(manifest);
	success&= UNIT_TEST_CHECK(std::fabs(fullShot["lens"]["focus_distance"].as_double() - 2.75) < 1e-6);
	success&= UNIT_TEST_CHECK(std::fabs(fullShot["lens"]["aperture_diameter_mm"].as_double() - 4.5) < 1e-6);
	success&= UNIT_TEST_CHECK(fullShot["lighting"].as_string() == "lighting.json");
	success&= UNIT_TEST_CHECK(fullShot["environment"]["file"].as_string() == "environment.hdr");
	success&= UNIT_TEST_CHECK(fullShot["environment"]["projection"].as_string() == "equirectangular");
	success&= UNIT_TEST_CHECK(fullShot["environment"]["width"].as_integer<int>() == 128);
	success&= UNIT_TEST_CHECK(fullShot["environment"]["height"].as_integer<int>() == 64);
	success&= UNIT_TEST_CHECK(fullShot["environment"]["center"].as_string() == "-Z");
	success&= UNIT_TEST_CHECK(fullShot["environment"]["right"].as_string() == "+X");
	success&= UNIT_TEST_CHECK(fullShot["environment"]["top"].as_string() == "+Y");

	RecordingManifestShot first;
	first.folder= "shot_01_Stage";
	first.shotIndex= 0;
	first.sceneName= "Stage";
	first.sceneId= 42;
	first.frameCount= 120;
	first.frameRate= 29.97;
	first.durationUs= 3970000;
	RecordingManifestShot second= first;
	second.folder= "shot_02_Garden";
	second.shotIndex= 1;
	second.sceneName= "Garden";
	second.sceneId= 43;
	const configuru::Config recording=
		ShotExport::makeRecordingConfig(k_recordingId, "MikanXR test", "2026-12-12T12:00:00Z", {first, second});
	success&= UNIT_TEST_CHECK(recording["format"].as_string() == "mikan-recording");
	success&= UNIT_TEST_CHECK(recording["version"].as_integer<int>() == 1);
	success&= UNIT_TEST_CHECK(recording["producer"].as_string() == "MikanXR test");
	success&= UNIT_TEST_CHECK(recording["created_utc"].as_string() == "2026-12-12T12:00:00Z");
	success&= UNIT_TEST_CHECK(recording["recording_id"].as_string() == k_recordingId);
	success&= UNIT_TEST_CHECK(recording["shots"].array_size() == 2);
	if (recording["shots"].array_size() == 2)
	{
		const configuru::Config& entry= recording["shots"][1];
		success&= UNIT_TEST_CHECK(entry["folder"].as_string() == "shot_02_Garden");
		success&= UNIT_TEST_CHECK(entry["shot_index"].as_integer<int>() == 1);
		success&= UNIT_TEST_CHECK(entry["scene"]["name"].as_string() == "Garden");
		success&= UNIT_TEST_CHECK(entry["scene"]["id"].as_integer<int>() == 43);
		success&= UNIT_TEST_CHECK(entry["frame_count"].as_integer<int>() == 120);
		success&= UNIT_TEST_CHECK(std::fabs(entry["frame_rate"].as_double() - 29.97) < 1e-9);
		success&= UNIT_TEST_CHECK(entry["duration_us"].as_integer<int64_t>() == 3970000);
	}
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_shot_reader()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN("the shot reader resolves the plate and camera track, and reads the lens, the camera's stage and "
					"the rate, and refuses a shot without the camera's stage or of another format")
	FixtureDir fixture;
	std::string error;
	const glm::mat4 stageToWorld= makeStageToWorld();
	success&= UNIT_TEST_CHECK(ShotExport::writeCameraTrack(makeStageTrack(), stageToWorld,
														   fixture.shotFolder / ShotExport::k_cameraFileName, error));
	writeBytes(fixture.shotFolder / "plate.mp4", {0, 0, 0, 1});

	ShotManifest manifest= makeManifest();
	manifest.lens.focusDistance= 2.5f;
	manifest.lens.apertureDiameterMM= 3.25f;
	manifest.camera.bHasCamera= true;
	manifest.camera.cameraId= 77;
	manifest.camera.stageToWorld= stageToWorld;
	const std::filesystem::path shotPath= fixture.shotFolder / ShotExport::k_shotFileName;
	success&=
		UNIT_TEST_CHECK(ShotExport::writeJsonFileAtomically(shotPath, ShotExport::makeShotConfig(manifest), error));

	success&= UNIT_TEST_CHECK(ShotReader::isShotManifestPath(shotPath));
	success&= UNIT_TEST_CHECK(!ShotReader::isShotManifestPath(fixture.shotFolder / ShotExport::k_cameraFileName));

	ShotReplayManifest replay;
	success&= UNIT_TEST_CHECK(ShotReader::readShotReplayManifest(shotPath, replay, error));
	success&= UNIT_TEST_CHECK(replay.platePath == (fixture.shotFolder / "plate.mp4").lexically_normal());
	success&= UNIT_TEST_CHECK(replay.cameraTrackPath
							  == (fixture.shotFolder / ShotExport::k_cameraFileName).lexically_normal());
	success&= UNIT_TEST_CHECK(replay.lens.focusDistance == 2.5f && replay.lens.apertureDiameterMM == 3.25f);
	success&= UNIT_TEST_CHECK(replay.camera.bHasCamera && replay.camera.cameraId == 77);
	success&= UNIT_TEST_CHECK(maxElementDifference(replay.camera.stageToWorld, stageToWorld) < 1e-6f);
	success&= UNIT_TEST_CHECK(std::fabs(replay.frameRate - manifest.frameRate) < 1e-6);
	success&= UNIT_TEST_CHECK(replay.sceneName == "Stage");

	// A shot written before shot.json carried the camera's stage cannot place its camera
	manifest.camera= ShotCamera();
	success&=
		UNIT_TEST_CHECK(ShotExport::writeJsonFileAtomically(shotPath, ShotExport::makeShotConfig(manifest), error));
	error.clear();
	success&= UNIT_TEST_CHECK(!ShotReader::readShotReplayManifest(shotPath, replay, error));
	success&= UNIT_TEST_CHECK(error.find(ShotExport::k_cameraSetupKey) != std::string::npos);

	// Any other JSON, a missing plate, and a missing file are refused
	success&= UNIT_TEST_CHECK(
		!ShotReader::readShotReplayManifest(fixture.shotFolder / ShotExport::k_cameraFileName, replay, error));
	manifest.camera.bHasCamera= true;
	manifest.camera.stageToWorld= stageToWorld;
	manifest.plateFileName= "missing.mp4";
	success&=
		UNIT_TEST_CHECK(ShotExport::writeJsonFileAtomically(shotPath, ShotExport::makeShotConfig(manifest), error));
	success&= UNIT_TEST_CHECK(!ShotReader::readShotReplayManifest(shotPath, replay, error));
	success&= UNIT_TEST_CHECK(!ShotReader::readShotReplayManifest(fixture.shotFolder / "nothing.json", replay, error));
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_shapes_and_textures()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN("shot.json lists the texture movies and the quad shapes, a shape's transform round trips, and a "
					"shape without a texture carries no material, sampler or texture")
	ShotManifest manifest= makeManifest();

	ShotManifestTexture browser;
	browser.name= "SRC_Browser";
	browser.file= "textures/SRC_Browser.mp4";
	browser.width= 1024;
	browser.height= 768;
	browser.frameCount= (int64_t)k_frameCount;
	manifest.textures.push_back(browser);

	ShotShape tierList;
	tierList.name= "SHP_TierList";
	tierList.width= 0.128f;
	tierList.height= 0.072f;
	tierList.bDoubleSided= true;
	tierList.worldTransform= glm::rotate(glm::translate(glm::mat4(1.f), glm::vec3(0.25f, 1.5f, -2.f)),
										 glm::radians(-35.f), glm::vec3(0.f, 1.f, 0.f));
	tierList.materialName= "shapePT";
	tierList.samplerName= "rgbaTexture";
	tierList.textureName= "SRC_Browser";
	manifest.shapes.push_back(tierList);

	ShotShape blank;
	blank.name= "SHP_Blank";
	blank.width= 2.f;
	blank.height= 1.f;
	blank.bDoubleSided= false;
	blank.worldTransform= glm::translate(glm::mat4(1.f), glm::vec3(0.f, 0.f, -3.f));
	manifest.shapes.push_back(blank);

	const configuru::Config shot= ShotExport::makeShotConfig(manifest);
	success&= UNIT_TEST_CHECK(shot["version"].as_integer<int>() == 2);
	success&= UNIT_TEST_CHECK(shot["textures"].is_array() && shot["textures"].array_size() == 1);
	success&= UNIT_TEST_CHECK(shot["shapes"].is_array() && shot["shapes"].array_size() == 2);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	const configuru::Config& texture= shot["textures"][0];
	success&= UNIT_TEST_CHECK(texture["name"].as_string() == "SRC_Browser");
	success&= UNIT_TEST_CHECK(texture["file"].as_string() == "textures/SRC_Browser.mp4");
	success&= UNIT_TEST_CHECK(texture["width"].as_integer<int>() == 1024);
	success&= UNIT_TEST_CHECK(texture["height"].as_integer<int>() == 768);
	success&= UNIT_TEST_CHECK(texture["frame_count"].as_integer<int64_t>() == (int64_t)k_frameCount);
	// A movie no surface draws has the plain layout, which names none
	success&= UNIT_TEST_CHECK(!texture.has_key("layout"));
	success&= UNIT_TEST_CHECK(texture.object_size() == 5);

	const configuru::Config& bound= shot["shapes"][0];
	// A quad lists what it always did, and whether it casts a shadow
	success&= UNIT_TEST_CHECK(bound.object_size() == 10);
	success&= UNIT_TEST_CHECK(bound.has_key("casts_shadow") && !bound["casts_shadow"].as_bool());
	success&= UNIT_TEST_CHECK(!bound.has_key("mesh") && !bound.has_key("alpha_cutoff"));
	success&= UNIT_TEST_CHECK(bound["name"].as_string() == "SHP_TierList");
	success&= UNIT_TEST_CHECK(bound["kind"].as_string() == "quad");
	success&= UNIT_TEST_CHECK(std::fabs(bound["width"].as_float() - 0.128f) < 1e-6f);
	success&= UNIT_TEST_CHECK(std::fabs(bound["height"].as_float() - 0.072f) < 1e-6f);
	success&= UNIT_TEST_CHECK(bound["double_sided"].as_bool());
	success&= UNIT_TEST_CHECK(bound["transform"].array_size() == 16);
	success&= UNIT_TEST_CHECK(maxElementDifference(rowMajorConfigToMatrix(bound["transform"]), tierList.worldTransform)
							  < 1e-6f);
	// Element 3 of the row-major list is the translation's x
	success&= UNIT_TEST_CHECK(std::fabs(bound["transform"][3].as_float() - 0.25f) < 1e-6f);
	success&= UNIT_TEST_CHECK(bound["material"].as_string() == "shapePT");
	success&= UNIT_TEST_CHECK(bound["sampler"].as_string() == "rgbaTexture");
	success&= UNIT_TEST_CHECK(bound["texture"].as_string() == "SRC_Browser");

	const configuru::Config& unbound= shot["shapes"][1];
	success&= UNIT_TEST_CHECK(unbound["name"].as_string() == "SHP_Blank");
	success&= UNIT_TEST_CHECK(!unbound["double_sided"].as_bool());
	success&= UNIT_TEST_CHECK(maxElementDifference(rowMajorConfigToMatrix(unbound["transform"]), blank.worldTransform)
							  < 1e-6f);
	success&= UNIT_TEST_CHECK(!unbound.has_key("material"));
	success&= UNIT_TEST_CHECK(!unbound.has_key("sampler"));
	success&= UNIT_TEST_CHECK(!unbound.has_key("texture"));
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_surfaces_and_color_alpha()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN(
		"shot.json lists a surface with its mesh, cutoff and binding, and the color_alpha movie it draws; a "
		"surface without a mesh carries no mesh key")
	ShotManifest manifest= makeManifest();

	ShotManifestTexture character;
	character.name= "SRC_Character";
	character.file= "textures/SRC_Character.mp4";
	character.width= 640;
	character.height= 360;
	character.frameCount= (int64_t)k_frameCount;
	character.bColorAlpha= true;
	manifest.textures.push_back(character);

	ShotShape surface;
	surface.name= "SHP_Character";
	surface.kind= eShotShapeKind::surface;
	surface.bDoubleSided= true;
	surface.bCastsShadow= true;
	surface.alphaCutoff= 0.5f;
	surface.meshFile= "../shared/meshes/abc.glb";
	surface.worldTransform= glm::translate(glm::mat4(1.f), glm::vec3(0.5f, 0.f, -2.f));
	surface.materialName= "surfaceCutout";
	surface.samplerName= "rgbaTexture";
	surface.textureName= "SRC_Character";
	manifest.shapes.push_back(surface);

	ShotShape meshless= surface;
	meshless.name= "SHP_Meshless";
	meshless.meshFile.clear();
	meshless.bCastsShadow= false;
	meshless.materialName.clear();
	meshless.samplerName.clear();
	meshless.textureName.clear();
	manifest.shapes.push_back(meshless);

	const configuru::Config shot= ShotExport::makeShotConfig(manifest);
	success&= UNIT_TEST_CHECK(shot["version"].as_integer<int>() == 2);
	success&= UNIT_TEST_CHECK(shot["textures"].is_array() && shot["textures"].array_size() == 1);
	success&= UNIT_TEST_CHECK(shot["shapes"].is_array() && shot["shapes"].array_size() == 2);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	// The picture's size, not the movie's
	const configuru::Config& texture= shot["textures"][0];
	success&= UNIT_TEST_CHECK(texture["layout"].as_string() == "color_alpha");
	success&= UNIT_TEST_CHECK(texture["width"].as_integer<int>() == 640);
	success&= UNIT_TEST_CHECK(texture["height"].as_integer<int>() == 360);

	const configuru::Config& bound= shot["shapes"][0];
	success&= UNIT_TEST_CHECK(bound["name"].as_string() == "SHP_Character");
	success&= UNIT_TEST_CHECK(bound["kind"].as_string() == "surface");
	success&= UNIT_TEST_CHECK(bound["mesh"].as_string() == "../shared/meshes/abc.glb");
	success&= UNIT_TEST_CHECK(maxElementDifference(rowMajorConfigToMatrix(bound["transform"]), surface.worldTransform)
							  < 1e-6f);
	success&= UNIT_TEST_CHECK(std::fabs(bound["alpha_cutoff"].as_float() - 0.5f) < 1e-6f);
	success&= UNIT_TEST_CHECK(bound["casts_shadow"].as_bool());
	success&= UNIT_TEST_CHECK(bound["double_sided"].as_bool());
	success&= UNIT_TEST_CHECK(bound["material"].as_string() == "surfaceCutout");
	success&= UNIT_TEST_CHECK(bound["sampler"].as_string() == "rgbaTexture");
	success&= UNIT_TEST_CHECK(bound["texture"].as_string() == "SRC_Character");
	success&= UNIT_TEST_CHECK(!bound.has_key("width") && !bound.has_key("height"));

	// The flags are written whatever their values
	const configuru::Config& unbound= shot["shapes"][1];
	success&= UNIT_TEST_CHECK(unbound["kind"].as_string() == "surface");
	success&= UNIT_TEST_CHECK(!unbound.has_key("mesh"));
	success&= UNIT_TEST_CHECK(unbound.has_key("alpha_cutoff") && unbound.has_key("double_sided"));
	success&= UNIT_TEST_CHECK(unbound.has_key("casts_shadow") && !unbound["casts_shadow"].as_bool());
	success&= UNIT_TEST_CHECK(!unbound.has_key("material") && !unbound.has_key("texture"));
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_color_alpha_packing()
{
	UNIT_TEST_BEGIN("a color_alpha frame holds the straight color on the left and the alpha as grey on the right")
	// Premultiplied RGBA: a half alpha grey, a transparent pixel, an opaque red and a half alpha green
	cv::Mat rgba(1, 4, CV_8UC4);
	rgba.at<cv::Vec4b>(0, 0)= cv::Vec4b(128, 128, 128, 128);
	rgba.at<cv::Vec4b>(0, 1)= cv::Vec4b(0, 0, 0, 0);
	rgba.at<cv::Vec4b>(0, 2)= cv::Vec4b(200, 10, 20, 255);
	rgba.at<cv::Vec4b>(0, 3)= cv::Vec4b(0, 64, 0, 128);

	cv::Mat bgr;
	ShotExport::packColorAlphaPicture(rgba, bgr);
	success&= UNIT_TEST_CHECK(bgr.type() == CV_8UC3 && bgr.cols == 8 && bgr.rows == 1);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	// Full value color, alpha 128
	success&= UNIT_TEST_CHECK(bgr.at<cv::Vec3b>(0, 0) == cv::Vec3b(255, 255, 255));
	success&= UNIT_TEST_CHECK(bgr.at<cv::Vec3b>(0, 4) == cv::Vec3b(128, 128, 128));
	// Black, alpha 0
	success&= UNIT_TEST_CHECK(bgr.at<cv::Vec3b>(0, 1) == cv::Vec3b(0, 0, 0));
	success&= UNIT_TEST_CHECK(bgr.at<cv::Vec3b>(0, 5) == cv::Vec3b(0, 0, 0));
	// Opaque passes through, in BGR order
	success&= UNIT_TEST_CHECK(bgr.at<cv::Vec3b>(0, 2) == cv::Vec3b(20, 10, 200));
	success&= UNIT_TEST_CHECK(bgr.at<cv::Vec3b>(0, 6) == cv::Vec3b(255, 255, 255));
	// 64 / 0.5 rounds to 128
	success&= UNIT_TEST_CHECK(bgr.at<cv::Vec3b>(0, 3) == cv::Vec3b(0, 128, 0));
	success&= UNIT_TEST_CHECK(bgr.at<cv::Vec3b>(0, 7) == cv::Vec3b(128, 128, 128));

	// A premultiplied value above its alpha clamps to full value
	cv::Mat overRgba(1, 1, CV_8UC4);
	overRgba.at<cv::Vec4b>(0, 0)= cv::Vec4b(200, 40, 0, 100);
	ShotExport::packColorAlphaPicture(overRgba, bgr);
	success&= UNIT_TEST_CHECK(bgr.at<cv::Vec3b>(0, 0) == cv::Vec3b(0, 102, 255));
	success&= UNIT_TEST_CHECK(bgr.at<cv::Vec3b>(0, 1) == cv::Vec3b(100, 100, 100));

	// Every premultiplied value under every alpha divides out as (value * 255 + alpha / 2) / alpha, at most 255
	cv::Mat everyRgba(256, 256, CV_8UC4);
	for (int a= 0; a < 256; ++a)
	{
		for (int value= 0; value < 256; ++value)
		{
			everyRgba.at<cv::Vec4b>(a, value)= cv::Vec4b((uint8_t)value, (uint8_t)value, (uint8_t)value, (uint8_t)a);
		}
	}
	ShotExport::packColorAlphaPicture(everyRgba, bgr);
	int mismatches= 0;
	for (int a= 0; a < 256; ++a)
	{
		for (int value= 0; value < 256; ++value)
		{
			const int expected= a == 0 ? 0 : std::min(255, (value * 255 + a / 2) / a);
			const cv::Vec3b color= bgr.at<cv::Vec3b>(a, value);
			const cv::Vec3b alpha= bgr.at<cv::Vec3b>(a, 256 + value);
			if (color != cv::Vec3b((uint8_t)expected, (uint8_t)expected, (uint8_t)expected)
				|| alpha != cv::Vec3b((uint8_t)a, (uint8_t)a, (uint8_t)a))
			{
				++mismatches;
			}
		}
	}
	success&= UNIT_TEST_CHECK(mismatches == 0);

	// Anything but RGBA gives nothing
	cv::Mat notRgba(1, 2, CV_8UC3, cv::Scalar(1, 2, 3));
	ShotExport::packColorAlphaPicture(notRgba, bgr);
	success&= UNIT_TEST_CHECK(bgr.empty());
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_surface_mesh_placed()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN("a surface's mesh lands in the shared folder, its shot entry names it, and the GLB holds the "
					"picture's top at v=0 and its left edge at -X")
	FixtureDir fixture;
	TakeRecordingContext recording;
	recording.recordingId= k_recordingId;
	recording.recordingFolder= fixture.recordingFolder;
	recording.producer= "MikanXR test";
	recording.createdUtc= "2026-12-14T12:00:00Z";

	// A crop of the picture's left half: the mesh spans u 0 to 0.5, its top row at v 0
	const std::vector<glm::vec3> positions= {glm::vec3(-0.4f, 0.f, 0.f), glm::vec3(0.4f, 0.f, 0.f),
											 glm::vec3(-0.4f, 1.6f, 0.f), glm::vec3(0.4f, 1.6f, 0.f)};
	const std::vector<glm::vec3> normals(4, glm::vec3(0.f, 0.f, 1.f));
	const std::vector<glm::vec2> uvs= {glm::vec2(0.f, 1.f), glm::vec2(0.5f, 1.f), glm::vec2(0.f, 0.f),
									   glm::vec2(0.5f, 0.f)};
	const std::vector<uint32_t> indices= {0, 1, 3, 0, 3, 2};
	auto glbBytes= std::make_shared<std::vector<uint8_t>>();
	success&=
		UNIT_TEST_CHECK(ShotExport::makeSurfaceMeshGlb("SHP_Character", positions, normals, uvs, indices, *glbBytes));

	TakeShotSetup setup;
	setup.compositorId= 1;
	setup.sceneId= 42;
	setup.sceneName= "Stage";
	setup.cameraId= 3;
	setup.width= 64;
	setup.height= 48;
	setup.fx= 50.0;
	setup.fy= 50.0;
	setup.cx= 32.0;
	setup.cy= 24.0;
	setup.fps= 1.0e6 / (double)k_framePeriodUs;
	setup.stageToWorld= makeStageToWorld();
	setup.lens.focusDistance= 1.8f;
	setup.lens.apertureDiameterMM= 3.f;
	ShotShape surface;
	surface.name= "SHP_Character";
	surface.kind= eShotShapeKind::surface;
	surface.bDoubleSided= true;
	surface.bCastsShadow= true;
	surface.alphaCutoff= 0.5f;
	surface.glbBytes= glbBytes;
	setup.shapes.push_back(surface);

	TakeShotWriter writer(recording, 0, std::move(setup));
	std::string error;
	success&= UNIT_TEST_CHECK(writer.begin(error));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}
	for (size_t slot= 0; slot < k_frameCount; ++slot)
	{
		TakeFramePacket packet;
		packet.bgr= cv::Mat(48, 64, CV_8UC3, cv::Scalar(10.0, 20.0, 30.0));
		packet.captureTimestampUs= 1000000 + (int64_t)slot * k_framePeriodUs;
		packet.bHasPose= true;
		packet.cameraToStage= makeFramePose(slot);
		packet.sourceFrameIndex= makeCompositorFrameIndex(slot);
		success&= UNIT_TEST_CHECK(writer.pushFrame(std::move(packet)));
		std::this_thread::sleep_for(std::chrono::milliseconds(2));
	}
	writer.requestFinish();
	success&= UNIT_TEST_CHECK(waitForShotWriter(writer));
	success&= UNIT_TEST_CHECK(writer.getState() == eTakeShotState::finished);

	configuru::Config shot;
	success&= UNIT_TEST_CHECK(parseJsonFile(writer.getShotFolder() / ShotExport::k_shotFileName, shot));
	success&= UNIT_TEST_CHECK(shot["shapes"].is_array() && shot["shapes"].array_size() == 1);
	// The writer carries the setup's lens into shot.json
	success&= UNIT_TEST_CHECK(std::fabs(shot["lens"]["focus_distance"].as_double() - 1.8) < 1e-6);
	success&= UNIT_TEST_CHECK(std::fabs(shot["lens"]["aperture_diameter_mm"].as_double() - 3.0) < 1e-6);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}
	const configuru::Config& entry= shot["shapes"][0];
	success&= UNIT_TEST_CHECK(entry["kind"].as_string() == "surface" && entry.has_key("mesh"));
	const std::string meshFile= entry.has_key("mesh") ? entry["mesh"].as_string() : std::string();
	success&= UNIT_TEST_CHECK(meshFile.rfind("../shared/meshes/", 0) == 0);
	const std::filesystem::path meshPath= (writer.getShotFolder() / meshFile).lexically_normal();
	success&= UNIT_TEST_CHECK(std::filesystem::exists(meshPath));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	cgltf_options options;
	memset(&options, 0, sizeof(cgltf_options));
	cgltf_data* data= nullptr;
	const std::string meshPathString= meshPath.string();
	bool bLoaded= cgltf_parse_file(&options, meshPathString.c_str(), &data) == cgltf_result_success
				  && cgltf_load_buffers(&options, data, meshPathString.c_str()) == cgltf_result_success;
	success&= UNIT_TEST_CHECK(bLoaded && data->meshes_count == 1 && data->meshes[0].primitives_count == 1);
	if (bLoaded && success)
	{
		const cgltf_primitive* primitive= &data->meshes[0].primitives[0];
		const cgltf_accessor* positionAccessor= cgltf_find_accessor(primitive, cgltf_attribute_type_position, 0);
		const cgltf_accessor* uvAccessor= cgltf_find_accessor(primitive, cgltf_attribute_type_texcoord, 0);
		success&= UNIT_TEST_CHECK(positionAccessor && uvAccessor && positionAccessor->count == 4);
		for (cgltf_size vertex= 0; success && vertex < positionAccessor->count; ++vertex)
		{
			float position[3]= {};
			float uv[2]= {};
			cgltf_accessor_read_float(positionAccessor, vertex, position, 3);
			cgltf_accessor_read_float(uvAccessor, vertex, uv, 2);
			// The top row is v 0, the bottom v 1; the left edge u 0, the right the crop's 0.5
			const float expectedV= position[1] > 0.8f ? 0.f : 1.f;
			const float expectedU= position[0] < 0.f ? 0.f : 0.5f;
			success&= UNIT_TEST_CHECK(std::fabs(uv[1] - expectedV) < 1e-6f && std::fabs(uv[0] - expectedU) < 1e-6f);
		}
	}
	cgltf_free(data);
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_lights()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN("lights.json lists each spot light with its transform, cone and emitter spec, keys its bytes on "
					"frame 0 and on each frame they change, and shot.json names it")
	FixtureDir fixture;

	ShotLight key;
	key.name= "LIGHT_Key";
	key.worldTransform= glm::rotate(glm::translate(glm::mat4(1.f), glm::vec3(-0.5f, 2.f, 1.25f)), glm::radians(-60.f),
									glm::vec3(1.f, 0.f, 0.f));
	key.coneAngleDegrees= 90.f;
	key.coneRangeMeters= 0.3f;
	key.maxWattage= 0.3f;
	key.lumensPerWatt= 83.f;

	ShotLight fill;
	fill.name= "LIGHT_Fill";
	fill.worldTransform= glm::translate(glm::mat4(1.f), glm::vec3(2.f, 1.f, 0.f));
	fill.coneAngleDegrees= 45.f;
	fill.coneRangeMeters= 4.f;
	fill.maxWattage= 10.f;
	fill.lumensPerWatt= 100.f;

	// The key changes on frames 2 and 4 and back on 5, the fill holds one color, and frame 3 carries no bytes
	const std::vector<std::vector<uint8_t>> frameBytes= {
		{255, 180, 120, 10, 20, 30}, {255, 180, 120, 10, 20, 30}, {0, 0, 0, 10, 20, 30}, {},
		{9, 8, 7, 10, 20, 30},       {0, 0, 0, 10, 20, 30},
	};
	std::string error;
	const std::filesystem::path lightsPath= fixture.shotFolder / ShotExport::k_lightsFileName;
	success&= UNIT_TEST_CHECK(ShotExport::writeLights({key, fill}, {}, frameBytes, fixture.shotFolder, error));
	// A shot with no pixel grid has no lights folder
	success&= UNIT_TEST_CHECK(!std::filesystem::exists(fixture.shotFolder / ShotExport::k_lightsFolderName));

	configuru::Config lights;
	success&= UNIT_TEST_CHECK(parseJsonFile(lightsPath, lights));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	success&= UNIT_TEST_CHECK(lights["format"].as_string() == "mikan-shot-lights");
	success&= UNIT_TEST_CHECK(lights["version"].as_integer<int>() == 1);
	success&= UNIT_TEST_CHECK(lights["frame_count"].as_integer<int64_t>() == (int64_t)frameBytes.size());
	success&= UNIT_TEST_CHECK(lights["lights"].is_array() && lights["lights"].array_size() == 2);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	const configuru::Config& keyConfig= lights["lights"][0];
	success&= UNIT_TEST_CHECK(keyConfig["name"].as_string() == "LIGHT_Key");
	success&= UNIT_TEST_CHECK(keyConfig["kind"].as_string() == "spot");
	success&= UNIT_TEST_CHECK(keyConfig["transform"].array_size() == 16);
	success&= UNIT_TEST_CHECK(maxElementDifference(rowMajorConfigToMatrix(keyConfig["transform"]), key.worldTransform)
							  < 1e-6f);
	// Element 7 of the row-major list is the translation's y
	success&= UNIT_TEST_CHECK(std::fabs(keyConfig["transform"][7].as_float() - 2.f) < 1e-6f);
	success&= UNIT_TEST_CHECK(std::fabs(keyConfig["cone_angle_degrees"].as_float() - 90.f) < 1e-6f);
	success&= UNIT_TEST_CHECK(std::fabs(keyConfig["cone_range_meters"].as_float() - 0.3f) < 1e-6f);
	success&= UNIT_TEST_CHECK(std::fabs(keyConfig["max_wattage"].as_float() - 0.3f) < 1e-6f);
	success&= UNIT_TEST_CHECK(std::fabs(keyConfig["lumens_per_watt"].as_float() - 83.f) < 1e-6f);

	// Frame 3 had no bytes, so it reads as zeros, which frame 2 already held
	const std::vector<std::vector<int64_t>> expectedKeyKeys= {
		{0, 255, 180, 120}, {2, 0, 0, 0}, {4, 9, 8, 7}, {5, 0, 0, 0}};
	const configuru::Config& keyKeys= keyConfig["keys"];
	success&= UNIT_TEST_CHECK(keyKeys.is_array() && keyKeys.array_size() == expectedKeyKeys.size());
	for (size_t keyIndex= 0; success && keyIndex < expectedKeyKeys.size(); ++keyIndex)
	{
		success&= UNIT_TEST_CHECK(keyKeys[keyIndex].array_size() == 4);
		for (size_t element= 0; success && element < 4; ++element)
		{
			success&=
				UNIT_TEST_CHECK(keyKeys[keyIndex][element].as_integer<int64_t>() == expectedKeyKeys[keyIndex][element]);
		}
	}

	// The fill's one color gives one key on frame 0, then zeros on frame 3 and its color again on frame 4
	const std::vector<std::vector<int64_t>> expectedFillKeys= {{0, 10, 20, 30}, {3, 0, 0, 0}, {4, 10, 20, 30}};
	const configuru::Config& fillConfig= lights["lights"][1];
	success&= UNIT_TEST_CHECK(fillConfig["name"].as_string() == "LIGHT_Fill");
	success&= UNIT_TEST_CHECK(maxElementDifference(rowMajorConfigToMatrix(fillConfig["transform"]), fill.worldTransform)
							  < 1e-6f);
	const configuru::Config& fillKeys= fillConfig["keys"];
	success&= UNIT_TEST_CHECK(fillKeys.is_array() && fillKeys.array_size() == expectedFillKeys.size());
	for (size_t keyIndex= 0; success && keyIndex < expectedFillKeys.size(); ++keyIndex)
	{
		for (size_t element= 0; success && element < 4; ++element)
		{
			success&= UNIT_TEST_CHECK(fillKeys[keyIndex][element].as_integer<int64_t>()
									  == expectedFillKeys[keyIndex][element]);
		}
	}

	// A light that never lights still has its key on frame 0
	const configuru::Config dark= ShotExport::makeLightsConfig({key}, {}, {{0, 0, 0}, {0, 0, 0}});
	success&= UNIT_TEST_CHECK(dark["lights"][0]["keys"].array_size() == 1);
	success&= UNIT_TEST_CHECK(dark["lights"][0]["keys"][0][0].as_integer<int64_t>() == 0);

	// shot.json names the member only when the shot has lights
	ShotManifest manifest= makeManifest();
	success&= UNIT_TEST_CHECK(!ShotExport::makeShotConfig(manifest).has_key("lights"));
	manifest.bHasLights= true;
	const configuru::Config shot= ShotExport::makeShotConfig(manifest);
	success&= UNIT_TEST_CHECK(shot.has_key("lights") && shot["lights"].as_string() == "lights.json");
	success&= UNIT_TEST_CHECK(shot["version"].as_integer<int>() == 2);
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_tracks()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN("tracks.bin holds a record per plate frame of each item that moved and none of an item that stood "
					"still, the entries name their offsets, and a shot where nothing moved has no tracks")
	FixtureDir fixture;

	// The still item holds its place, the first mover steps on frame 2, the second turns on frame 1, and frame 3
	// carries no transforms, so each item repeats its frame 2 record
	const glm::mat4 still= glm::translate(glm::mat4(1.f), glm::vec3(0.f, 1.f, -2.f));
	const glm::mat4 firstBegin= glm::translate(glm::mat4(1.f), glm::vec3(1.f, 0.f, 0.f));
	const glm::mat4 firstMoved= glm::translate(glm::mat4(1.f), glm::vec3(1.5f, 0.25f, -0.5f));
	const glm::mat4 secondBegin= glm::translate(glm::mat4(1.f), glm::vec3(0.f, 2.f, 0.f));
	const glm::mat4 secondMoved= glm::rotate(secondBegin, glm::radians(40.f), glm::vec3(0.f, 1.f, 0.f));
	const std::vector<glm::mat4> beginTransforms= {still, firstBegin, secondBegin};
	const std::vector<std::vector<glm::mat4>> frameTransforms= {
		{still, firstBegin, secondBegin},
		{still, firstBegin, secondMoved},
		{still, firstMoved, secondMoved},
		{},
	};
	const std::filesystem::path tracksPath= fixture.shotFolder / ShotExport::k_tracksFileName;
	std::vector<int64_t> offsets;
	std::string error;
	success&= UNIT_TEST_CHECK(ShotExport::writeTracks(beginTransforms, frameTransforms, tracksPath, offsets, error));
	const int64_t trackBytes= static_cast<int64_t>(frameTransforms.size() * 16 * sizeof(float));
	success&= UNIT_TEST_CHECK(offsets == std::vector<int64_t>({-1, 0, trackBytes}));
	const std::vector<uint8_t> bytes= readBytes(tracksPath);
	success&= UNIT_TEST_CHECK(static_cast<int64_t>(bytes.size()) == 2 * trackBytes);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	const glm::mat4 expectedFirst[4]= {firstBegin, firstBegin, firstMoved, firstMoved};
	const glm::mat4 expectedSecond[4]= {secondBegin, secondMoved, secondMoved, secondMoved};
	for (size_t frameIndex= 0; frameIndex < frameTransforms.size(); ++frameIndex)
	{
		success&= UNIT_TEST_CHECK(readTrackRecord(bytes, offsets[1], frameIndex) == expectedFirst[frameIndex]);
		success&= UNIT_TEST_CHECK(readTrackRecord(bytes, offsets[2], frameIndex) == expectedSecond[frameIndex]);
	}
	// The record is row-major, so its fourth float is the translation's x
	float translationX= 0.f;
	std::memcpy(&translationX, bytes.data() + 2 * 16 * sizeof(float) + 3 * sizeof(float), sizeof(float));
	success&= UNIT_TEST_CHECK(translationX == 1.5f);

	// The manifest names the file and the offsets of the items that moved
	ShotManifest manifest= makeManifest();
	ShotShape stillShape;
	stillShape.name= "SHP_Still";
	stillShape.worldTransform= still;
	manifest.shapes.push_back(stillShape);
	ShotShape movedShape= stillShape;
	movedShape.name= "SHP_Moved";
	movedShape.worldTransform= firstBegin;
	movedShape.trackOffset= offsets[1];
	manifest.shapes.push_back(movedShape);
	ShotStencil movedStencil;
	movedStencil.name= "STN_Moved";
	movedStencil.trackOffset= offsets[2];
	manifest.stencils.push_back(movedStencil);
	manifest.trackFrameCount= static_cast<int64_t>(frameTransforms.size());
	const configuru::Config shot= ShotExport::makeShotConfig(manifest);
	success&= UNIT_TEST_CHECK(shot.has_key("tracks") && shot["tracks"]["file"].as_string() == "tracks.bin");
	success&= UNIT_TEST_CHECK(shot["tracks"]["frame_count"].as_integer<int64_t>() == 4);
	success&= UNIT_TEST_CHECK(!shot["shapes"][0].has_key("track"));
	success&= UNIT_TEST_CHECK(shot["shapes"][1]["track"]["offset"].as_integer<int64_t>() == 0);
	success&= UNIT_TEST_CHECK(shot["stencils"][0]["track"]["offset"].as_integer<int64_t>() == trackBytes);
	// The transform stays the one at the shot's start
	success&= UNIT_TEST_CHECK(maxElementDifference(rowMajorConfigToMatrix(shot["shapes"][1]["transform"]), firstBegin)
							  < 1e-6f);

	// lights.json names a light's and a grid's offset the same way, and only for those that moved
	ShotLight movedLight;
	movedLight.name= "LIGHT_Moved";
	movedLight.trackOffset= trackBytes;
	ShotLight stillLight;
	stillLight.name= "LIGHT_Still";
	ShotPixelGrid movedGrid;
	movedGrid.name= "GRID_Moved";
	movedGrid.columns= 1;
	movedGrid.rows= 1;
	movedGrid.wireIndices= {0};
	movedGrid.trackOffset= 0;
	const configuru::Config lights=
		ShotExport::makeLightsConfig({movedLight, stillLight}, {movedGrid}, {{1, 2, 3, 4, 5, 6, 7, 8, 9}});
	success&= UNIT_TEST_CHECK(lights["lights"][0]["track"]["offset"].as_integer<int64_t>() == trackBytes);
	success&= UNIT_TEST_CHECK(!lights["lights"][1].has_key("track"));
	success&= UNIT_TEST_CHECK(lights["lights"][2]["track"]["offset"].as_integer<int64_t>() == 0);

	// A shot where nothing moved writes no file and names no tracks
	const std::filesystem::path stillPath= fixture.shotFolder / "still" / ShotExport::k_tracksFileName;
	success&= UNIT_TEST_CHECK(
		ShotExport::writeTracks(beginTransforms, {beginTransforms, beginTransforms, {}}, stillPath, offsets, error));
	success&= UNIT_TEST_CHECK(offsets == std::vector<int64_t>({-1, -1, -1}));
	success&= UNIT_TEST_CHECK(!std::filesystem::exists(stillPath));
	success&= UNIT_TEST_CHECK(!ShotExport::makeShotConfig(makeManifest()).has_key("tracks"));
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_lens_keys()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN("the lens is keyed on frame 0 and on each frame its focus or aperture changes, and a lens that "
					"never changes has no keys")

	// The focus pulls on frame 2 and the aperture opens on frame 4
	const std::vector<ShotLensKey> keys=
		ShotExport::makeLensKeys({1.5f, 1.5f, 2.f, 2.f, 2.f, 2.f}, {4.f, 4.f, 4.f, 4.f, 5.6f, 5.6f});
	success&= UNIT_TEST_CHECK(keys.size() == 3);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}
	success&=
		UNIT_TEST_CHECK(keys[0].frameIndex == 0 && keys[0].focusDistance == 1.5f && keys[0].apertureDiameterMM == 4.f);
	success&=
		UNIT_TEST_CHECK(keys[1].frameIndex == 2 && keys[1].focusDistance == 2.f && keys[1].apertureDiameterMM == 4.f);
	success&=
		UNIT_TEST_CHECK(keys[2].frameIndex == 4 && keys[2].focusDistance == 2.f && keys[2].apertureDiameterMM == 5.6f);
	success&= UNIT_TEST_CHECK(ShotExport::makeLensKeys({1.5f, 1.5f, 1.5f}, {4.f, 4.f, 4.f}).empty());
	success&= UNIT_TEST_CHECK(ShotExport::makeLensKeys({}, {}).empty());

	// shot.json carries the keys beside the values taken when the shot began
	ShotManifest manifest= makeManifest();
	manifest.lens.focusDistance= 1.5f;
	manifest.lens.apertureDiameterMM= 4.f;
	success&= UNIT_TEST_CHECK(!ShotExport::makeShotConfig(manifest)["lens"].has_key("keys"));
	manifest.lens.keys= keys;
	const configuru::Config shot= ShotExport::makeShotConfig(manifest);
	const configuru::Config& lens= shot["lens"];
	success&= UNIT_TEST_CHECK(std::fabs(lens["focus_distance"].as_double() - 1.5) < 1e-6);
	success&= UNIT_TEST_CHECK(lens["keys"].is_array() && lens["keys"].array_size() == 3);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}
	success&= UNIT_TEST_CHECK(lens["keys"][1].array_size() == 3);
	success&= UNIT_TEST_CHECK(lens["keys"][1][0].as_integer<int64_t>() == 2);
	success&= UNIT_TEST_CHECK(std::fabs(lens["keys"][1][1].as_double() - 2.0) < 1e-6);
	success&= UNIT_TEST_CHECK(std::fabs(lens["keys"][2][2].as_double() - 5.6) < 1e-6);
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_shot_reader_malformed_lens_keys()
{
	using namespace ShotExportTestsInternal;
	using configuru::Config;

	UNIT_TEST_BEGIN("the shot reader reads the lens keys the writer lays out, and replays a shot whose lens keys are "
					"out of that shape with no keys and the lens as the shot began")
	FixtureDir fixture;
	std::string error;
	const glm::mat4 stageToWorld= makeStageToWorld();
	success&= UNIT_TEST_CHECK(ShotExport::writeCameraTrack(makeStageTrack(), stageToWorld,
														   fixture.shotFolder / ShotExport::k_cameraFileName, error));
	writeBytes(fixture.shotFolder / "plate.mp4", {0, 0, 0, 1});

	// The focus pulls on frame 2
	ShotManifest manifest= makeManifest();
	manifest.lens.focusDistance= 2.5f;
	manifest.lens.apertureDiameterMM= 3.25f;
	manifest.lens.keys= ShotExport::makeLensKeys({2.5f, 2.5f, 3.f}, {3.25f, 3.25f, 3.25f});
	manifest.camera.bHasCamera= true;
	manifest.camera.stageToWorld= stageToWorld;
	const std::filesystem::path shotPath= fixture.shotFolder / ShotExport::k_shotFileName;

	// Well formed keys are read, so a dropped list below is the reader refusing it
	ShotReplayManifest replay;
	success&=
		UNIT_TEST_CHECK(ShotExport::writeJsonFileAtomically(shotPath, ShotExport::makeShotConfig(manifest), error));
	success&= UNIT_TEST_CHECK(ShotReader::readShotReplayManifest(shotPath, replay, error));
	success&= UNIT_TEST_CHECK(replay.lens.keys.size() == 2);
	if (replay.lens.keys.size() == 2)
	{
		success&= UNIT_TEST_CHECK(replay.lens.keys[0].frameIndex == 0 && replay.lens.keys[0].focusDistance == 2.5f);
		success&= UNIT_TEST_CHECK(replay.lens.keys[1].frameIndex == 2 && replay.lens.keys[1].focusDistance == 3.f
								  && replay.lens.keys[1].apertureDiameterMM == 3.25f);
	}

	struct MalformedKeys
	{
		const char* label;
		Config keys;
	};
	const MalformedKeys cases[]= {
		{"not an array", Config::object({{"frame", 0}})},
		{"an entry of the wrong length", Config::array({Config::array({0, 2.5, 3.25}), Config::array({2, 3.0})})},
		{"a value that is not a number",
		 Config::array({Config::array({0, 2.5, 3.25}), Config::array({2, "far", 3.25})})},
		{"a first frame other than 0", Config::array({Config::array({1, 2.5, 3.25}), Config::array({2, 3.0, 3.25})})},
		{"equal frames",
		 Config::array({Config::array({0, 2.5, 3.25}), Config::array({2, 3.0, 3.25}), Config::array({2, 3.5, 3.25})})},
		{"falling frames",
		 Config::array({Config::array({0, 2.5, 3.25}), Config::array({4, 3.0, 3.25}), Config::array({2, 3.5, 3.25})})},
	};
	for (const MalformedKeys& malformed : cases)
	{
		Config shot= ShotExport::makeShotConfig(manifest);
		shot["lens"]["keys"]= malformed.keys;

		bool bCasePassed= UNIT_TEST_CHECK(ShotExport::writeJsonFileAtomically(shotPath, shot, error));
		bCasePassed&= UNIT_TEST_CHECK(ShotReader::readShotReplayManifest(shotPath, replay, error));
		bCasePassed&= UNIT_TEST_CHECK(replay.lens.keys.empty());
		bCasePassed&= UNIT_TEST_CHECK(replay.lens.focusDistance == 2.5f && replay.lens.apertureDiameterMM == 3.25f);
		if (!bCasePassed)
		{
			fprintf(stdout, "      case: lens keys with %s\n", malformed.label);
		}
		success&= bCasePassed;
	}
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_scene_content_manifest()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN("shot.json lists a box and a model shape beside the quads, the quad and box stencils in their own "
					"block, and a model stencil's cull mode")
	ShotManifest manifest= makeManifest();
	success&= UNIT_TEST_CHECK(!ShotExport::makeShotConfig(manifest).has_key("stencils"));

	ShotManifestMesh occluder;
	occluder.name= "STN_Occluder";
	occluder.file= "../shared/meshes/" + k_shaA + ".glb";
	occluder.cullMode= "yAxis";
	manifest.meshes.push_back(occluder);

	ShotShape box;
	box.name= "SHP_Box";
	box.kind= eShotShapeKind::box;
	box.boxSize= glm::vec3(0.2f, 0.3f, 0.4f);
	box.bCastsShadow= true;
	box.worldTransform= glm::rotate(glm::translate(glm::mat4(1.f), glm::vec3(-0.5f, 1.f, -1.5f)), glm::radians(30.f),
									glm::vec3(0.f, 1.f, 0.f));
	box.materialName= "shapePT";
	box.samplerName= "rgbaTexture";
	box.textureName= "SRC_Browser";
	manifest.shapes.push_back(box);

	ShotShape model;
	model.name= "SHP_Model";
	model.kind= eShotShapeKind::model;
	model.meshFile= "../shared/meshes/" + k_shaB + ".glb";
	model.worldTransform= glm::translate(glm::mat4(1.f), glm::vec3(0.75f, 0.f, -2.f));
	manifest.shapes.push_back(model);

	ShotStencil quadStencil;
	quadStencil.name= "STN_Window";
	quadStencil.kind= eShotStencilKind::quad;
	quadStencil.width= 1.2f;
	quadStencil.height= 0.8f;
	quadStencil.bDoubleSided= true;
	quadStencil.cullMode= "zAxis";
	quadStencil.worldTransform= glm::translate(glm::mat4(1.f), glm::vec3(0.f, 1.5f, -3.f));
	manifest.stencils.push_back(quadStencil);

	ShotStencil boxStencil;
	boxStencil.name= "STN_Desk";
	boxStencil.kind= eShotStencilKind::box;
	boxStencil.boxSize= glm::vec3(1.5f, 0.75f, 0.6f);
	boxStencil.worldTransform= glm::rotate(glm::translate(glm::mat4(1.f), glm::vec3(0.f, 0.375f, -1.f)),
										   glm::radians(-15.f), glm::vec3(0.f, 1.f, 0.f));
	manifest.stencils.push_back(boxStencil);

	const configuru::Config shot= ShotExport::makeShotConfig(manifest);
	success&= UNIT_TEST_CHECK(shot["version"].as_integer<int>() == 2);
	success&= UNIT_TEST_CHECK(shot["meshes"].array_size() == 1 && shot["shapes"].array_size() == 2);
	success&= UNIT_TEST_CHECK(shot["stencils"].is_array() && shot["stencils"].array_size() == 2);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	success&= UNIT_TEST_CHECK(shot["meshes"][0]["cull_mode"].as_string() == "yAxis");

	const configuru::Config& boxConfig= shot["shapes"][0];
	success&= UNIT_TEST_CHECK(boxConfig.object_size() == 10);
	success&= UNIT_TEST_CHECK(boxConfig["kind"].as_string() == "box");
	success&= UNIT_TEST_CHECK(std::fabs(boxConfig["size_x"].as_float() - 0.2f) < 1e-6f);
	success&= UNIT_TEST_CHECK(std::fabs(boxConfig["size_y"].as_float() - 0.3f) < 1e-6f);
	success&= UNIT_TEST_CHECK(std::fabs(boxConfig["size_z"].as_float() - 0.4f) < 1e-6f);
	success&= UNIT_TEST_CHECK(boxConfig["casts_shadow"].as_bool());
	success&= UNIT_TEST_CHECK(maxElementDifference(rowMajorConfigToMatrix(boxConfig["transform"]), box.worldTransform)
							  < 1e-6f);
	success&= UNIT_TEST_CHECK(boxConfig["material"].as_string() == "shapePT");
	success&= UNIT_TEST_CHECK(boxConfig["sampler"].as_string() == "rgbaTexture");
	success&= UNIT_TEST_CHECK(boxConfig["texture"].as_string() == "SRC_Browser");
	success&= UNIT_TEST_CHECK(!boxConfig.has_key("width") && !boxConfig.has_key("double_sided"));

	// A model with no texture source bound carries no binding
	const configuru::Config& modelConfig= shot["shapes"][1];
	success&= UNIT_TEST_CHECK(modelConfig.object_size() == 5);
	success&= UNIT_TEST_CHECK(modelConfig["kind"].as_string() == "model");
	success&= UNIT_TEST_CHECK(modelConfig["mesh"].as_string() == model.meshFile);
	success&= UNIT_TEST_CHECK(!modelConfig["casts_shadow"].as_bool());
	success&= UNIT_TEST_CHECK(
		maxElementDifference(rowMajorConfigToMatrix(modelConfig["transform"]), model.worldTransform) < 1e-6f);
	success&= UNIT_TEST_CHECK(!modelConfig.has_key("material") && !modelConfig.has_key("texture"));

	const configuru::Config& quadConfig= shot["stencils"][0];
	success&= UNIT_TEST_CHECK(quadConfig.object_size() == 7);
	success&= UNIT_TEST_CHECK(quadConfig["name"].as_string() == "STN_Window");
	success&= UNIT_TEST_CHECK(quadConfig["kind"].as_string() == "quad");
	success&= UNIT_TEST_CHECK(std::fabs(quadConfig["width"].as_float() - 1.2f) < 1e-6f);
	success&= UNIT_TEST_CHECK(std::fabs(quadConfig["height"].as_float() - 0.8f) < 1e-6f);
	success&= UNIT_TEST_CHECK(quadConfig["double_sided"].as_bool());
	success&= UNIT_TEST_CHECK(quadConfig["cull_mode"].as_string() == "zAxis");
	success&= UNIT_TEST_CHECK(
		maxElementDifference(rowMajorConfigToMatrix(quadConfig["transform"]), quadStencil.worldTransform) < 1e-6f);

	const configuru::Config& boxStencilConfig= shot["stencils"][1];
	success&= UNIT_TEST_CHECK(boxStencilConfig.object_size() == 7);
	success&= UNIT_TEST_CHECK(boxStencilConfig["kind"].as_string() == "box");
	success&= UNIT_TEST_CHECK(std::fabs(boxStencilConfig["size_x"].as_float() - 1.5f) < 1e-6f);
	success&= UNIT_TEST_CHECK(std::fabs(boxStencilConfig["size_y"].as_float() - 0.75f) < 1e-6f);
	success&= UNIT_TEST_CHECK(std::fabs(boxStencilConfig["size_z"].as_float() - 0.6f) < 1e-6f);
	success&= UNIT_TEST_CHECK(!boxStencilConfig.has_key("double_sided"));
	success&= UNIT_TEST_CHECK(boxStencilConfig["cull_mode"].as_string() == "none");
	success&= UNIT_TEST_CHECK(
		maxElementDifference(rowMajorConfigToMatrix(boxStencilConfig["transform"]), boxStencil.worldTransform) < 1e-6f);
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_pixel_grids()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN(
		"lights.json lists each pixel grid after the spot lights with its layout and image, the image holds "
		"a column per pixel and a row per frame from the bytes after the spot lights', and two grids whose "
		"names sanitize alike get their own images")
	FixtureDir fixture;

	ShotLight key;
	key.name= "LIGHT_Key";
	key.maxWattage= 0.3f;
	key.lumensPerWatt= 83.f;

	ShotPixelGrid panel;
	panel.name= "Panel A";
	panel.worldTransform= glm::translate(glm::mat4(1.f), glm::vec3(0.f, 2.f, -1.f));
	panel.columns= 2;
	panel.rows= 2;
	panel.pixelSizeMM= glm::vec3(30.f, 30.f, 10.f);
	panel.pixelSeparationMM= glm::vec2(40.f, 45.f);
	panel.maxWattage= 0.3f;
	panel.lumensPerWatt= 83.f;

	ShotPixelGrid strip= panel;
	strip.name= "Panel_A";
	strip.columns= 3;
	strip.rows= 1;

	// Frame 0 has every byte, frame 1 lacks the strip's
	const std::vector<std::vector<uint8_t>> frameBytes= {
		{1, 2, 3, 10, 11, 12, 20, 21, 22, 30, 31, 32, 40, 41, 42, 50, 51, 52, 60, 61, 62, 70, 71, 72},
		{1, 2, 3, 110, 111, 112, 120, 121, 122, 130, 131, 132, 140, 141, 142},
	};
	std::string error;
	success&= UNIT_TEST_CHECK(ShotExport::writeLights({key}, {panel, strip}, frameBytes, fixture.shotFolder, error));

	configuru::Config lights;
	success&= UNIT_TEST_CHECK(parseJsonFile(fixture.shotFolder / ShotExport::k_lightsFileName, lights));
	success&= UNIT_TEST_CHECK(lights["lights"].is_array() && lights["lights"].array_size() == 3);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	success&= UNIT_TEST_CHECK(lights["lights"][0]["kind"].as_string() == "spot");
	const configuru::Config& panelConfig= lights["lights"][1];
	success&= UNIT_TEST_CHECK(panelConfig.object_size() == 10);
	success&= UNIT_TEST_CHECK(panelConfig["name"].as_string() == "Panel A");
	success&= UNIT_TEST_CHECK(panelConfig["kind"].as_string() == "pixel_grid");
	success&= UNIT_TEST_CHECK(
		maxElementDifference(rowMajorConfigToMatrix(panelConfig["transform"]), panel.worldTransform) < 1e-6f);
	success&=
		UNIT_TEST_CHECK(panelConfig["columns"].as_integer<int>() == 2 && panelConfig["rows"].as_integer<int>() == 2);
	success&= UNIT_TEST_CHECK(panelConfig["pixel_size_mm"].array_size() == 3);
	success&= UNIT_TEST_CHECK(std::fabs(panelConfig["pixel_size_mm"][2].as_float() - 10.f) < 1e-6f);
	success&= UNIT_TEST_CHECK(panelConfig["pixel_separation_mm"].array_size() == 2);
	success&= UNIT_TEST_CHECK(std::fabs(panelConfig["pixel_separation_mm"][1].as_float() - 45.f) < 1e-6f);
	success&= UNIT_TEST_CHECK(std::fabs(panelConfig["max_wattage"].as_float() - 0.3f) < 1e-6f);
	success&= UNIT_TEST_CHECK(std::fabs(panelConfig["lumens_per_watt"].as_float() - 83.f) < 1e-6f);
	success&= UNIT_TEST_CHECK(!panelConfig.has_key("keys"));
	success&= UNIT_TEST_CHECK(panelConfig["pixels"].as_string() == "lights/Panel_A.png");
	success&= UNIT_TEST_CHECK(lights["lights"][2]["pixels"].as_string() == "lights/Panel_A_2.png");

	const std::vector<uint8_t> panelBytes= readBytes(fixture.shotFolder / "lights" / "Panel_A.png");
	const std::vector<uint8_t> stripBytes= readBytes(fixture.shotFolder / "lights" / "Panel_A_2.png");
	const cv::Mat panelImage= cv::imdecode(panelBytes, cv::IMREAD_UNCHANGED);
	const cv::Mat stripImage= cv::imdecode(stripBytes, cv::IMREAD_UNCHANGED);
	success&= UNIT_TEST_CHECK(panelImage.type() == CV_8UC3 && panelImage.cols == 4 && panelImage.rows == 2);
	success&= UNIT_TEST_CHECK(stripImage.type() == CV_8UC3 && stripImage.cols == 3 && stripImage.rows == 2);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	// OpenCV hands the pixels back BGR
	success&= UNIT_TEST_CHECK(panelImage.at<cv::Vec3b>(0, 0) == cv::Vec3b(12, 11, 10));
	success&= UNIT_TEST_CHECK(panelImage.at<cv::Vec3b>(0, 3) == cv::Vec3b(42, 41, 40));
	success&= UNIT_TEST_CHECK(panelImage.at<cv::Vec3b>(1, 2) == cv::Vec3b(132, 131, 130));
	success&= UNIT_TEST_CHECK(stripImage.at<cv::Vec3b>(0, 0) == cv::Vec3b(52, 51, 50));
	success&= UNIT_TEST_CHECK(stripImage.at<cv::Vec3b>(0, 2) == cv::Vec3b(72, 71, 70));
	// A frame short of a grid's bytes is black in its image
	success&= UNIT_TEST_CHECK(stripImage.at<cv::Vec3b>(1, 0) == cv::Vec3b(0, 0, 0));
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_texture_file_stems()
{
	UNIT_TEST_BEGIN("texture movie stems are the source names made file safe and unique in the shot, ignoring case")
	const std::vector<std::string> stems= ShotExport::makeUniqueFileStems(
		{"SRC Browser", "SRC/Browser", "src_browser", "", "CON", "SRC_Other"}, "texture");
	success&= UNIT_TEST_CHECK(stems.size() == 6);
	if (stems.size() == 6)
	{
		success&= UNIT_TEST_CHECK(stems[0] == "SRC_Browser");
		success&= UNIT_TEST_CHECK(stems[1] == "SRC_Browser_2");
		success&= UNIT_TEST_CHECK(stems[2] == "src_browser_3");
		success&= UNIT_TEST_CHECK(stems[3] == "texture");
		success&= UNIT_TEST_CHECK(stems[4] == "CON_");
		success&= UNIT_TEST_CHECK(stems[5] == "SRC_Other");
	}
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_texture_names()
{
	UNIT_TEST_BEGIN("two texture sources with one name get unique manifest names, and each name's stem follows it")
	const std::vector<std::string> names=
		ShotExport::makeUniqueNames({"SRC Browser", "SRC Browser", "src browser", "SRC Browser_2"});
	success&= UNIT_TEST_CHECK(names.size() == 4);
	if (names.size() == 4)
	{
		success&= UNIT_TEST_CHECK(names[0] == "SRC Browser");
		success&= UNIT_TEST_CHECK(names[1] == "SRC Browser_2");
		// A name that differs only in case is already a different name
		success&= UNIT_TEST_CHECK(names[2] == "src browser");
		success&= UNIT_TEST_CHECK(names[3] == "SRC Browser_2_2");

		const std::vector<std::string> stems= ShotExport::makeUniqueFileStems(names, "texture");
		success&= UNIT_TEST_CHECK(stems.size() == 4);
		if (stems.size() == 4)
		{
			success&= UNIT_TEST_CHECK(stems[0] == "SRC_Browser");
			success&= UNIT_TEST_CHECK(stems[1] == "SRC_Browser_2");
			success&= UNIT_TEST_CHECK(stems[2] == "src_browser_3");
			success&= UNIT_TEST_CHECK(stems[3] == "SRC_Browser_2_2");
		}
	}
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_shared_meshes()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN("a mesh is written once into the shared folder under the hash of its bytes, whichever shot asks, "
					"and when two ask at once")
	FixtureDir fixture;
	const std::vector<uint8_t> tableBytes= {'g', 'l', 'T', 'F', 1, 2, 3, 4};
	const std::vector<uint8_t> roomBytes= {9, 8, 7};

	// Two shots of the same scene name the same file
	std::string firstFile, secondFile, roomFile, error;
	success&= UNIT_TEST_CHECK(ShotExport::writeSharedMesh(tableBytes, fixture.sharedFolder(), firstFile, error));
	success&= UNIT_TEST_CHECK(ShotExport::writeSharedMesh(tableBytes, fixture.sharedFolder(), secondFile, error));
	success&= UNIT_TEST_CHECK(ShotExport::writeSharedMesh(roomBytes, fixture.sharedFolder(), roomFile, error));
	success&= UNIT_TEST_CHECK(firstFile == secondFile);
	success&= UNIT_TEST_CHECK(firstFile != roomFile);
	success&= UNIT_TEST_CHECK(firstFile.rfind("../shared/meshes/", 0) == 0);

	const std::filesystem::path meshesFolder= fixture.sharedFolder() / ShotExport::k_meshesFolderName;
	success&= UNIT_TEST_CHECK(countEntries(meshesFolder) == 2);

	// The file name is the hash of the bytes in it, and the path resolves from a shot folder
	const std::filesystem::path tablePath= (fixture.shotFolder / firstFile).lexically_normal();
	success&= UNIT_TEST_CHECK(readBytes(tablePath) == tableBytes);
	success&= UNIT_TEST_CHECK(tablePath.stem().string() == HashUtils::sha256File(tablePath));
	success&= UNIT_TEST_CHECK(tablePath.extension() == ".glb");
	success&= UNIT_TEST_CHECK(readBytes((fixture.shotFolder / roomFile).lexically_normal()) == roomBytes);

	// Two shot workers placing one new hash at once both succeed, and one file holds it
	const std::vector<uint8_t> chairBytes= {'c', 'h', 'a', 'i', 'r'};
	const int k_racers= 4;
	bool racerSucceeded[k_racers]= {};
	std::string racerFiles[k_racers];
	{
		std::vector<std::thread> racers;
		for (int racer= 0; racer < k_racers; ++racer)
		{
			racers.emplace_back(
				[&, racer]()
				{
					std::string racerError;
					racerSucceeded[racer]=
						ShotExport::writeSharedMesh(chairBytes, fixture.sharedFolder(), racerFiles[racer], racerError);
				});
		}
		for (std::thread& racer : racers)
			racer.join();
	}
	for (int racer= 0; racer < k_racers; ++racer)
	{
		success&= UNIT_TEST_CHECK(racerSucceeded[racer]);
		success&= UNIT_TEST_CHECK(racerFiles[racer] == racerFiles[0]);
	}
	success&= UNIT_TEST_CHECK(countEntries(meshesFolder) == 3);
	success&= UNIT_TEST_CHECK(readBytes((fixture.shotFolder / racerFiles[0]).lexically_normal()) == chairBytes);
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_lighting_and_environment_map()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN("the environment map's brightest pixel looks along the light carried from stage to world")
	FixtureDir fixture;

	// A stage turned and tilted in the world, and scaled, which the writers ignore
	const glm::vec3 stageLight= glm::normalize(glm::vec3(0.3f, 0.5f, -0.8f));
	glm::mat4 stageToWorld= glm::translate(glm::mat4(1.f), glm::vec3(2.f, 0.f, -3.f));
	stageToWorld= glm::rotate(stageToWorld, glm::radians(90.f), glm::vec3(0.f, 1.f, 0.f));
	stageToWorld= glm::rotate(stageToWorld, glm::radians(30.f), glm::vec3(1.f, 0.f, 0.f));
	stageToWorld= glm::scale(stageToWorld, glm::vec3(2.f));
	const glm::vec3 worldLight= glm::normalize(glm::vec3(stageToWorld * glm::vec4(stageLight, 0.f)));
	const glm::vec3 keyLight= glm::normalize(glm::vec3(0.f, 1.f, 1.f));

	ShotLighting shotLighting;
	shotLighting.bHasLighting= true;
	shotLighting.environment= makeDirectionalEnvironment(stageLight);
	shotLighting.directionality= 0.6f;
	shotLighting.keyLightDirection= keyLight;
	shotLighting.stageToWorld= stageToWorld;

	const std::filesystem::path lightingPath= fixture.shotFolder / ShotExport::k_lightingFileName;
	const std::filesystem::path environmentPath= fixture.shotFolder / ShotExport::k_environmentFileName;
	std::string error;
	success&= UNIT_TEST_CHECK(ShotExport::writeLighting(shotLighting, lightingPath, error));
	success&= UNIT_TEST_CHECK(ShotExport::writeEnvironmentMap(shotLighting, environmentPath, error));

	configuru::Config lighting;
	success&= UNIT_TEST_CHECK(parseJsonFile(lightingPath, lighting));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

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
			const float expected= shotLighting.environment.coefficients[coefficientIndex][channel];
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

	const std::vector<uint8_t> hdrBytes= readBytes(environmentPath);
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
	const glm::vec3 brightestDirection= ShotExport::environmentPixelDirection(brightestColumn, brightestRow);
	success&= UNIT_TEST_CHECK(glm::dot(brightestDirection, worldLight) > std::cos(glm::radians(8.f)));

	// BGR on disk: the light is reddest, so the third channel is the largest
	const cv::Vec3f& peak= environment.at<cv::Vec3f>(brightestRow, brightestColumn);
	success&= UNIT_TEST_CHECK(peak[2] > peak[1] && peak[1] > peak[0]);
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_audio_config()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN("a stem is listed with its format and its anchors, starting at plate zero and only moving forward")
	ShotAudioStem stem;
	stem.label= "mic";
	stem.kind= eAudioStemKind::Input;
	stem.sampleRate= 96000;
	stem.channelCount= 2;
	stem.sampleKind= eAudioSampleKind::Float32;
	stem.frameCount= 5760000;
	// Frame 0 a microsecond off plate zero, and an anchor that goes back in time, which the shot drops
	stem.anchors= {{0, 1}, {96000, 1000021}, {192000, 900000}, {288000, 3000050}};

	ShotManifest manifest= makeManifest();
	manifest.audioStems.push_back(stem);
	const configuru::Config shot= ShotExport::makeShotConfig(manifest);
	success&= UNIT_TEST_CHECK(shot.has_key("audio") && shot["audio"]["stems"].array_size() == 1);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	const configuru::Config& stemConfig= shot["audio"]["stems"][0];
	success&= UNIT_TEST_CHECK(stemConfig["label"].as_string() == "mic");
	success&= UNIT_TEST_CHECK(stemConfig["kind"].as_string() == "input");
	success&= UNIT_TEST_CHECK(stemConfig["file"].as_string() == "audio/mic.wav");
	success&= UNIT_TEST_CHECK(stemConfig["sample_rate"].as_integer<int64_t>() == 96000);
	success&= UNIT_TEST_CHECK(stemConfig["channel_count"].as_integer<int64_t>() == 2);
	success&= UNIT_TEST_CHECK(stemConfig["sample_format"].as_string() == "f32");
	success&= UNIT_TEST_CHECK(stemConfig["frame_count"].as_integer<int64_t>() == 5760000);

	const int64_t expectedAnchors[3][2]= {{0, 0}, {96000, 1000021}, {288000, 3000050}};
	const configuru::Config& anchors= stemConfig["anchors"];
	success&= UNIT_TEST_CHECK(anchors.is_array() && anchors.array_size() == 3);
	if (success)
	{
		for (size_t anchorIndex= 0; anchorIndex < 3; ++anchorIndex)
		{
			const configuru::Config& anchor= anchors[anchorIndex];
			success&= UNIT_TEST_CHECK(anchor[0].as_integer<int64_t>() == expectedAnchors[anchorIndex][0]);
			success&= UNIT_TEST_CHECK(anchor[1].as_integer<int64_t>() == expectedAnchors[anchorIndex][1]);
		}
	}
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_avatars()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN("a shot's avatar tracks join its camera records through its frame map and go into the world")
	FixtureDir fixture;
	success&= UNIT_TEST_CHECK(writeShotAvatarTrack(fixture.shotFolder));
	writeSharedModelA(fixture.sharedFolder());
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	const std::vector<std::filesystem::path> trackPaths= ShotAvatarExport::findShotTracks(fixture.shotFolder);
	success&= UNIT_TEST_CHECK(trackPaths.size() == 1);
	// The track's name carries the shot it was recorded in
	success&=
		UNIT_TEST_CHECK(trackPaths.size() == 1
						&& trackPaths[0].filename().string().find("_" + std::to_string(k_avatarShotIndex) + ".mkavtrk")
							   != std::string::npos);

	ShotAvatarExport avatarExport;
	avatarExport.gather(trackPaths, makeFrameMap(k_frameCount), makeStageTrack());
	success&= UNIT_TEST_CHECK(avatarExport.hasAvatars());
	const glm::mat4 stageToWorld= makeStageToWorld();
	std::string error;
	success&= UNIT_TEST_CHECK(avatarExport.write(stageToWorld, fixture.shotFolder, fixture.sharedFolder(), error));

	configuru::Config table;
	success&= UNIT_TEST_CHECK(parseJsonFile(fixture.shotFolder / ShotExport::k_avatarTableFileName, table));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	success&= UNIT_TEST_CHECK(table["format"].as_string() == "mikan-shot-avatars");
	success&= UNIT_TEST_CHECK(table["version"].as_integer<int>() == 1);

	// Dan has no record on a frame the shot holds, so he is left out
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
	const std::string sharedModelA= "../shared/avatars/" + k_shaA + ".vrm";

	success&= UNIT_TEST_CHECK(alice["name"].as_string() == "Alice");
	success&= UNIT_TEST_CHECK(alice["client_id"].as_string() == k_avatarClientId);
	success&= UNIT_TEST_CHECK(alice["model_sha256"].as_string() == k_shaA);
	success&= UNIT_TEST_CHECK(alice["model"].as_string() == sharedModelA);
	success&= UNIT_TEST_CHECK(readBytes((fixture.shotFolder / sharedModelA).lexically_normal()) == k_modelABytes);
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
	success&= UNIT_TEST_CHECK(secondAlice["model"].as_string() == sharedModelA);
	success&= UNIT_TEST_CHECK(secondAlice["record_count"].as_integer<int>() == 1);
	success&= UNIT_TEST_CHECK(secondAlice["record_offset"].as_integer<int64_t>()
							  == (int64_t)(3 * aliceRecordBytes + oneJointRecordBytes));

	const std::vector<uint8_t> records= readBytes(fixture.shotFolder / ShotExport::k_avatarRecordsFileName);
	success&= UNIT_TEST_CHECK(records.size() == 3 * aliceRecordBytes + 2 * oneJointRecordBytes);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	// Alice in time order: slot 0, slot 1, then slot 3 from the later of the two records on it. The record
	// on an unmapped frame is gone.
	const size_t aliceSlots[3]= {0, 1, 3};
	const int aliceRoots[3]= {0, 1, 4};
	const float aliceJointBases[3]= {0.f, 10.f, 40.f};
	const float aliceMorphs[3]= {0.f, 0.1f, 0.4f};
	for (size_t index= 0; index < 3; ++index)
	{
		const ShotAvatarRecord record= readShotAvatarRecord(records, index * aliceRecordBytes, 14, 1);
		success&= UNIT_TEST_CHECK(record.timeUs == (int64_t)aliceSlots[index] * k_framePeriodUs);
		success&= UNIT_TEST_CHECK(
			maxElementDifference(record.rootToWorld, stageToWorld * makeAvatarRoot(aliceRoots[index])) < 1e-5f);
		success&= UNIT_TEST_CHECK(record.joints == makeFloats(aliceJointBases[index], 14));
		success&= UNIT_TEST_CHECK(record.morphs.size() == 1 && record.morphs[0] == aliceMorphs[index]);
	}

	const ShotAvatarRecord bobRecord= readShotAvatarRecord(records, 3 * aliceRecordBytes, 7, 0);
	success&= UNIT_TEST_CHECK(bobRecord.timeUs == 2 * k_framePeriodUs);
	success&= UNIT_TEST_CHECK(maxElementDifference(bobRecord.rootToWorld, stageToWorld * makeAvatarRoot(2)) < 1e-5f);
	success&= UNIT_TEST_CHECK(bobRecord.joints == makeFloats(20.f, 7));

	const ShotAvatarRecord secondAliceRecord=
		readShotAvatarRecord(records, 3 * aliceRecordBytes + oneJointRecordBytes, 7, 0);
	success&= UNIT_TEST_CHECK(secondAliceRecord.timeUs == 2 * k_framePeriodUs);
	success&=
		UNIT_TEST_CHECK(maxElementDifference(secondAliceRecord.rootToWorld, stageToWorld * makeAvatarRoot(5)) < 1e-5f);
	success&= UNIT_TEST_CHECK(secondAliceRecord.joints == makeFloats(50.f, 7));
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_avatars_need_a_matching_frame_map()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN("avatars whose frame map does not match the camera track are left out")
	FixtureDir fixture;
	success&= UNIT_TEST_CHECK(writeShotAvatarTrack(fixture.shotFolder));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	ShotAvatarExport avatarExport;
	avatarExport.gather(ShotAvatarExport::findShotTracks(fixture.shotFolder), makeFrameMap(k_frameCount - 1),
						makeStageTrack());
	success&= UNIT_TEST_CHECK(!avatarExport.hasAvatars());

	// A shot with no tracks has none either
	ShotAvatarExport emptyExport;
	emptyExport.gather(ShotAvatarExport::findShotTracks(fixture.recordingFolder), makeFrameMap(k_frameCount),
					   makeStageTrack());
	success&= UNIT_TEST_CHECK(!emptyExport.hasAvatars());
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_avatars_join_free_running_client()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN(
		"a client free running at twice the plate rate joins each plate record to the client frame it served")

	// The client publishes every frame 0..7 under its own index, and the plate took every second one
	std::vector<IndexedPose> poses;
	for (int64_t clientFrame= 0; clientFrame < 8; ++clientFrame)
		poses.push_back({clientFrame, 100.f + (float)clientFrame});

	std::vector<std::pair<size_t, float>> slotPoses;
	const FrameMap frameMap= makeClientFrameMap(k_avatarClientId, {1, 3, 5, 7});
	success&= UNIT_TEST_CHECK(joinIndexedPoses(poses, frameMap, slotPoses));
	const std::vector<std::pair<size_t, float>> expected= {{0, 101.f}, {1, 103.f}, {2, 105.f}, {3, 107.f}};
	success&= UNIT_TEST_CHECK(slotPoses == expected);
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_avatars_join_slow_client()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN("a client slower than the plate gives one pose to every plate record that served its frame")

	// Frame 10 is written twice, and the later pose wins both records that served it
	const std::vector<IndexedPose> poses= {{10, 10.f}, {10, 110.f}, {11, 11.f}};

	std::vector<std::pair<size_t, float>> slotPoses;
	const FrameMap frameMap= makeClientFrameMap(k_avatarClientId, {10, 10, 11, 11});
	success&= UNIT_TEST_CHECK(joinIndexedPoses(poses, frameMap, slotPoses));
	const std::vector<std::pair<size_t, float>> expected= {{0, 110.f}, {1, 110.f}, {2, 11.f}, {3, 11.f}};
	success&= UNIT_TEST_CHECK(slotPoses == expected);
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_avatars_skip_uncomposited_client_frames()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN("a pose whose client frame was never composited is left out, as is a record with no picture")

	std::vector<IndexedPose> poses;
	for (int64_t clientFrame= 20; clientFrame <= 24; ++clientFrame)
		poses.push_back({clientFrame, (float)clientFrame});

	// Slot 2 had no picture from the client, and frames 21 and 23 never reached a plate record
	std::vector<std::pair<size_t, float>> slotPoses;
	const FrameMap frameMap= makeClientFrameMap(k_avatarClientId, {20, 22, -1, 24});
	success&= UNIT_TEST_CHECK(joinIndexedPoses(poses, frameMap, slotPoses));
	const std::vector<std::pair<size_t, float>> expected= {{0, 20.f}, {1, 22.f}, {3, 24.f}};
	success&= UNIT_TEST_CHECK(slotPoses == expected);
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_avatars_join_falls_back_to_frame_indices()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN("a frame map with no array for the track's client joins by frame index, version 1 included")

	// The client published under the editor's frame indices, as an older client does
	std::vector<IndexedPose> poses;
	for (size_t timeSlot= 0; timeSlot < k_frameCount; ++timeSlot)
		poses.push_back({makeCompositorFrameIndex(timeSlot), 200.f + (float)timeSlot});
	const std::vector<std::pair<size_t, float>> expected= {{0, 200.f}, {1, 201.f}, {2, 202.f}, {3, 203.f}};

	// A version 1 map
	configuru::Config versionOne= configuru::Config::object();
	versionOne["format"]= FrameMap::k_formatName;
	versionOne["version"]= static_cast<int64_t>(1);
	versionOne["session_id"]= k_recordingId;
	configuru::Config frameIndices= configuru::Config::array();
	for (const size_t timeSlot : k_fileOrder)
		frameIndices.push_back(makeCompositorFrameIndex(timeSlot));
	versionOne["frame_indices"]= frameIndices;
	FrameMap versionOneMap;
	success&= UNIT_TEST_CHECK(versionOneMap.loadFromJSON(versionOne));

	std::vector<std::pair<size_t, float>> slotPoses;
	success&= UNIT_TEST_CHECK(joinIndexedPoses(poses, versionOneMap, slotPoses));
	success&= UNIT_TEST_CHECK(slotPoses == expected);

	// A version 2 map that holds another client's array only
	const FrameMap frameMap= makeClientFrameMap("Another Client", {0, 1, 2, 3});
	success&= UNIT_TEST_CHECK(joinIndexedPoses(poses, frameMap, slotPoses));
	success&= UNIT_TEST_CHECK(slotPoses == expected);
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_late_avatar_upload()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN("a track uploaded after the writer wrote the shot joins into shot.json from the folder, keeping a "
					"matte written meanwhile, and a model is named only once its shared file is there")
	FixtureDir fixture;
	TakeRecordingContext recording;
	recording.recordingId= k_recordingId;
	recording.recordingFolder= fixture.recordingFolder;
	recording.producer= "MikanXR test";
	recording.createdUtc= "2026-12-12T12:00:00Z";

	TakeShotSetup setup;
	setup.compositorId= 1;
	setup.sceneId= 42;
	setup.sceneName= "Stage";
	setup.cameraId= 3;
	setup.width= 64;
	setup.height= 48;
	setup.fx= 50.0;
	setup.fy= 50.0;
	setup.cx= 32.0;
	setup.cy= 24.0;
	setup.fps= 1.0e6 / (double)k_framePeriodUs;
	setup.stageToWorld= makeStageToWorld();

	TakeShotWriter writer(recording, k_avatarShotIndex, std::move(setup));
	std::string error;
	success&= UNIT_TEST_CHECK(writer.begin(error));
	success&= UNIT_TEST_CHECK(writer.getShotFolder() == fixture.recordingFolder / "shot_03_Stage");
	success&= UNIT_TEST_CHECK(std::filesystem::is_directory(writer.getShotFolder()));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	// One frame per time slot, in time order
	for (size_t slot= 0; slot < k_frameCount; ++slot)
	{
		TakeFramePacket packet;
		packet.bgr= cv::Mat(48, 64, CV_8UC3, cv::Scalar(10.0 * (double)slot, 20.0, 30.0));
		packet.captureTimestampUs= 1000000 + (int64_t)slot * k_framePeriodUs;
		packet.bHasPose= true;
		packet.cameraToStage= makeFramePose(slot);
		packet.sourceFrameIndex= makeCompositorFrameIndex(slot);
		success&= UNIT_TEST_CHECK(writer.pushFrame(std::move(packet)));
		std::this_thread::sleep_for(std::chrono::milliseconds(2));
	}
	writer.requestFinish();
	success&= UNIT_TEST_CHECK(waitForShotWriter(writer));
	success&= UNIT_TEST_CHECK(writer.getState() == eTakeShotState::finished);

	const std::filesystem::path shotPath= writer.getShotFolder() / ShotExport::k_shotFileName;
	configuru::Config shot;
	success&= UNIT_TEST_CHECK(parseJsonFile(shotPath, shot));
	success&= UNIT_TEST_CHECK(shot.is_object() && !shot.has_key("avatars"));
	success&= UNIT_TEST_CHECK(std::filesystem::exists(writer.getShotFolder() / ShotExport::k_framesFileName));
	success&= UNIT_TEST_CHECK(!std::filesystem::exists(writer.getShotFolder() / TakeShotWriter::k_workingFolderName));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	// A matte build writes its member into shot.json before the track lands
	ShotMatteInfo matteInfo;
	matteInfo.width= 64;
	matteInfo.height= 48;
	matteInfo.frameCount= (int64_t)k_frameCount;
	matteInfo.bandPx= 16;
	success&= UNIT_TEST_CHECK(ShotMatteExport::writeMatteToShotManifest(shotPath, matteInfo, error));
	const std::string matteText= configuru::dump_string(ShotMatteExport::makeMatteConfig(matteInfo), configuru::JSON);

	// The track lands, and its upload joins it from the shot folder
	success&= UNIT_TEST_CHECK(writeShotAvatarTrack(writer.getShotFolder()));
	success&= UNIT_TEST_CHECK(ShotAvatarJoiner::joinShot(writer.getShotFolder(), fixture.sharedFolder(), error));
	success&= UNIT_TEST_CHECK(parseJsonFile(shotPath, shot));
	success&= UNIT_TEST_CHECK(shot["avatars"].as_string() == "avatars.json");
	success&=
		UNIT_TEST_CHECK(shot.has_key(ShotMatteExport::k_matteKey)
						&& configuru::dump_string(shot[ShotMatteExport::k_matteKey], configuru::JSON) == matteText);

	configuru::Config table;
	success&= UNIT_TEST_CHECK(parseJsonFile(writer.getShotFolder() / ShotExport::k_avatarTableFileName, table));
	success&= UNIT_TEST_CHECK(table["avatars"].array_size() == 3);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}
	success&= UNIT_TEST_CHECK(!table["avatars"][0].has_key("model"));

	// Model A lands in the shared folder, and its upload joins the shot again
	writeSharedModelA(fixture.sharedFolder());
	success&= UNIT_TEST_CHECK(ShotAvatarJoiner::joinShot(writer.getShotFolder(), fixture.sharedFolder(), error));
	success&= UNIT_TEST_CHECK(parseJsonFile(writer.getShotFolder() / ShotExport::k_avatarTableFileName, table));
	success&= UNIT_TEST_CHECK(table["avatars"][0]["model"].as_string() == "../shared/avatars/" + k_shaA + ".vrm");
	success&= UNIT_TEST_CHECK(!table["avatars"][1].has_key("model"));
	success&= UNIT_TEST_CHECK(parseJsonFile(shotPath, shot));
	success&=
		UNIT_TEST_CHECK(shot.has_key(ShotMatteExport::k_matteKey)
						&& configuru::dump_string(shot[ShotMatteExport::k_matteKey], configuru::JSON) == matteText);
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_avatar_join_from_the_shot_folder()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN("a join from a written shot folder alone writes the avatars a join with the stage track does")
	FixtureDir fixture;
	success&= UNIT_TEST_CHECK(writeJoinableShot(fixture.shotFolder));
	writeSharedModelA(fixture.sharedFolder());
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	std::string error;
	success&= UNIT_TEST_CHECK(ShotAvatarJoiner::joinShot(fixture.shotFolder, fixture.sharedFolder(), error));
	success&= UNIT_TEST_CHECK(hasAvatarsMember(fixture.shotFolder));

	// The same track joined through the stage track and the frame map in memory, into a folder of its own
	const std::filesystem::path referenceFolder= fixture.recordingFolder / "shot_04_Reference";
	const std::vector<std::filesystem::path> trackPaths= ShotAvatarExport::findShotTracks(fixture.shotFolder);
	success&= UNIT_TEST_CHECK(trackPaths.size() == 1);
	FrameMap frameMap;
	success&= UNIT_TEST_CHECK(frameMap.loadFromJSON(makeTimeOrderedFrameMapConfig()));
	ShotAvatarExport avatarExport;
	avatarExport.gather(trackPaths, frameMap, makeTimeOrderedStageTrack());
	success&= UNIT_TEST_CHECK(avatarExport.hasAvatars());
	std::filesystem::create_directories(referenceFolder);
	success&= UNIT_TEST_CHECK(avatarExport.write(makeStageToWorld(), referenceFolder, fixture.sharedFolder(), error));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	const std::string joinedTable= readText(fixture.shotFolder / ShotExport::k_avatarTableFileName);
	success&= UNIT_TEST_CHECK(!joinedTable.empty());
	success&= UNIT_TEST_CHECK(joinedTable == readText(referenceFolder / ShotExport::k_avatarTableFileName));
	const std::vector<uint8_t> joinedRecords= readBytes(fixture.shotFolder / ShotExport::k_avatarRecordsFileName);
	success&= UNIT_TEST_CHECK(!joinedRecords.empty());
	success&= UNIT_TEST_CHECK(joinedRecords == readBytes(referenceFolder / ShotExport::k_avatarRecordsFileName));
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_avatar_join_keeps_shot_json()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN("a join adds the avatars member and leaves every other member of shot.json in its digits and "
					"place, the matte included, and a join with nothing new leaves shot.json untouched")
	FixtureDir fixture;
	success&= UNIT_TEST_CHECK(writeJoinableShot(fixture.shotFolder));
	const std::filesystem::path shotPath= fixture.shotFolder / ShotExport::k_shotFileName;
	ShotMatteInfo matteInfo;
	matteInfo.width= 64;
	matteInfo.height= 48;
	matteInfo.frameCount= (int64_t)k_frameCount;
	matteInfo.bandPx= 16;
	std::string error;
	success&= UNIT_TEST_CHECK(ShotMatteExport::writeMatteToShotManifest(shotPath, matteInfo, error));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	const std::string textBefore= readText(shotPath);
	success&= UNIT_TEST_CHECK(ShotAvatarJoiner::joinShot(fixture.shotFolder, fixture.sharedFolder(), error));
	const std::string textAfter= readText(shotPath);
	success&= UNIT_TEST_CHECK(hasAvatarsMember(fixture.shotFolder));

	// The text is the text before with the avatars line added last
	std::vector<std::string> linesAfter= readJsonLines(textAfter);
	const auto avatarsLine=
		std::find_if(linesAfter.begin(), linesAfter.end(), [](const std::string& line)
					 { return line.find("\"" + ShotExport::k_avatarsKey + "\"") != std::string::npos; });
	success&= UNIT_TEST_CHECK(avatarsLine != linesAfter.end());
	if (avatarsLine != linesAfter.end())
		linesAfter.erase(avatarsLine);
	success&= UNIT_TEST_CHECK(linesAfter == readJsonLines(textBefore));
	success&= UNIT_TEST_CHECK(textBefore.find("1.3,") != std::string::npos);

	// Nothing new: the bytes and the write time stay
	const auto writeTime= std::filesystem::last_write_time(shotPath);
	std::this_thread::sleep_for(std::chrono::milliseconds(20));
	success&= UNIT_TEST_CHECK(ShotAvatarJoiner::joinShot(fixture.shotFolder, fixture.sharedFolder(), error));
	success&= UNIT_TEST_CHECK(readText(shotPath) == textAfter);
	success&= UNIT_TEST_CHECK(std::filesystem::last_write_time(shotPath) == writeTime);
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_avatar_join_requested_during_its_join()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN("a track landing while its shot's join runs is joined by another join")
	FixtureDir fixture;
	success&= UNIT_TEST_CHECK(writeJoinableShot(fixture.shotFolder));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	// The first join holds the worker once it has read the folder and written, until the test lets it go
	std::mutex mutex;
	std::condition_variable changed;
	int joinsRun= 0;
	bool bReleased= false;
	ShotAvatarJoiner joiner;
	joiner.setJoinFunction(
		[&](const std::filesystem::path& shotFolder, const std::filesystem::path& sharedFolder, std::string& outError)
		{
			const bool bJoined= ShotAvatarJoiner::joinShot(shotFolder, sharedFolder, outError);
			std::unique_lock<std::mutex> lock(mutex);
			++joinsRun;
			changed.notify_all();
			changed.wait(lock, [&]() { return bReleased; });
			return bJoined;
		});

	joiner.requestJoin(fixture.shotFolder, fixture.sharedFolder());
	{
		std::unique_lock<std::mutex> lock(mutex);
		success&= UNIT_TEST_CHECK(changed.wait_for(lock, std::chrono::seconds(10), [&]() { return joinsRun == 1; }));
	}
	success&= UNIT_TEST_CHECK(countShotAvatars(fixture.shotFolder) == 3);

	// A second track lands while the first join holds the worker, and its upload asks for the shot again
	const std::vector<std::filesystem::path> trackPaths= ShotAvatarExport::findShotTracks(fixture.shotFolder);
	std::error_code ec;
	if (trackPaths.size() == 1)
	{
		std::filesystem::copy_file(trackPaths[0],
								   trackPaths[0].parent_path() / ("second" + ShotAvatarExport::k_trackExtension), ec);
	}
	success&= UNIT_TEST_CHECK(trackPaths.size() == 1 && !ec);
	joiner.requestJoin(fixture.shotFolder, fixture.sharedFolder());
	{
		std::lock_guard<std::mutex> lock(mutex);
		bReleased= true;
	}
	changed.notify_all();
	joiner.finish();

	success&= UNIT_TEST_CHECK(!joiner.isThreadRunning());
	success&= UNIT_TEST_CHECK(joiner.getJoinCount() == 2 && joiner.getFailedJoinCount() == 0);
	success&= UNIT_TEST_CHECK(countShotAvatars(fixture.shotFolder) == 6);
	UNIT_TEST_COMPLETE()
}

bool shot_export_test_avatar_join_failure_does_not_stop_the_next()
{
	using namespace ShotExportTestsInternal;

	UNIT_TEST_BEGIN("a join that fails, or throws, is logged and the next shot's join still runs")
	FixtureDir fixture;
	const std::filesystem::path brokenFolder= fixture.recordingFolder / "shot_04_Broken";
	success&= UNIT_TEST_CHECK(writeJoinableShot(brokenFolder));
	success&= UNIT_TEST_CHECK(writeJoinableShot(fixture.shotFolder));
	writeBytes(brokenFolder / ShotExport::k_framesFileName, {'{', 'n', 'o', 't'});
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	ShotAvatarJoiner joiner;
	joiner.requestJoin(brokenFolder, fixture.sharedFolder());
	joiner.requestJoin(fixture.shotFolder, fixture.sharedFolder());
	joiner.finish();
	success&= UNIT_TEST_CHECK(joiner.getJoinCount() == 2 && joiner.getFailedJoinCount() == 1);
	success&= UNIT_TEST_CHECK(!hasAvatarsMember(brokenFolder));
	success&= UNIT_TEST_CHECK(hasAvatarsMember(fixture.shotFolder));

	// A join that throws ends neither the worker nor the process
	const std::filesystem::path secondFolder= fixture.recordingFolder / "shot_05_Second";
	success&= UNIT_TEST_CHECK(writeJoinableShot(secondFolder));
	ShotAvatarJoiner throwingJoiner;
	throwingJoiner.setJoinFunction(
		[&](const std::filesystem::path& shotFolder, const std::filesystem::path& sharedFolder, std::string& outError)
		{
			if (shotFolder == brokenFolder)
				throw std::runtime_error("broken");
			return ShotAvatarJoiner::joinShot(shotFolder, sharedFolder, outError);
		});
	throwingJoiner.requestJoin(brokenFolder, fixture.sharedFolder());
	throwingJoiner.requestJoin(secondFolder, fixture.sharedFolder());
	throwingJoiner.finish();
	success&= UNIT_TEST_CHECK(throwingJoiner.getJoinCount() == 2 && throwingJoiner.getFailedJoinCount() == 1);
	success&= UNIT_TEST_CHECK(hasAvatarsMember(secondFolder));
	UNIT_TEST_COMPLETE()
}

bool run_shot_export_tests()
{
	UNIT_TEST_MODULE_BEGIN("shot_export")
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_folder_names);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_camera_track);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_shot_manifest);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_shot_reader);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_shapes_and_textures);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_surfaces_and_color_alpha);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_color_alpha_packing);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_surface_mesh_placed);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_lights);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_tracks);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_lens_keys);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_shot_reader_malformed_lens_keys);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_scene_content_manifest);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_pixel_grids);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_texture_file_stems);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_texture_names);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_shared_meshes);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_lighting_and_environment_map);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_audio_config);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_avatars);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_avatars_need_a_matching_frame_map);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_avatars_join_free_running_client);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_avatars_join_slow_client);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_avatars_skip_uncomposited_client_frames);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_avatars_join_falls_back_to_frame_indices);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_late_avatar_upload);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_avatar_join_from_the_shot_folder);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_avatar_join_keeps_shot_json);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_avatar_join_requested_during_its_join);
	UNIT_TEST_MODULE_CALL_TEST(shot_export_test_avatar_join_failure_does_not_stop_the_next);
	UNIT_TEST_MODULE_END()
}
