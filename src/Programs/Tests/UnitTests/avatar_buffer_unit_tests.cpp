//-- includes -----
#include <stdio.h>
#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include "HttpDownloader.h"
#include "JsonDeserializer.h"
#include "JsonSerializer.h"
#include "MikanAPI.h"
#include "MikanAvatarRequests.h"
#include "MikanCameraRequests.h"
#include "MikanCoreCAPI.h"
#include "MikanCoreTypes.h"
#include "PathUtils.h"

#include "unit_test.h"

#include <nlohmann/json.hpp>

using json= nlohmann::json;

//-- private helpers -----
namespace
{
constexpr size_t k_avatarTrackPreambleBytes= 24;

// The buffer's file as the core names it. The test names carry no character the core replaces.
std::filesystem::path avatarBufferPath(const std::string& clientName, const std::string& recordingId,
									   int32_t shotIndex= 0)
{
	return std::filesystem::temp_directory_path()
		   / ("mikan_avatars_" + clientName + "_" + recordingId + "_" + std::to_string(shotIndex) + ".mkavtrk");
}

bool readAvatarTrackBytes(const std::filesystem::path& path, std::vector<uint8_t>& outBytes)
{
	std::ifstream in(path, std::ios::binary);
	if (!in)
		return false;

	outBytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
	return true;
}

template <typename t_value_type>
t_value_type readAvatarTrackValue(const std::vector<uint8_t>& bytes, size_t offset)
{
	t_value_type value= {};
	if (offset + sizeof(t_value_type) <= bytes.size())
	{
		std::memcpy(&value, bytes.data() + offset, sizeof(t_value_type));
	}

	return value;
}

struct AvatarTrackRecord
{
	int32_t avatarIndex= -1;
	int64_t clientFrameIndex= 0;
	std::vector<float> floats;
};

// Splits the file into its preamble fields, records and trailer. False when the layout does not hold.
bool parseAvatarTrackBytes(const std::vector<uint8_t>& bytes, uint64_t& outTrailerOffset,
						   std::vector<AvatarTrackRecord>& outRecords, json& outTrailer)
{
	if (bytes.size() < k_avatarTrackPreambleBytes)
		return false;
	if (std::memcmp(bytes.data(), "MKAVTRK\0", 8) != 0)
		return false;
	if (readAvatarTrackValue<uint32_t>(bytes, 8) != 2 || readAvatarTrackValue<uint32_t>(bytes, 12) != 0)
		return false;

	outTrailerOffset= readAvatarTrackValue<uint64_t>(bytes, 16);
	if (outTrailerOffset < k_avatarTrackPreambleBytes || outTrailerOffset > bytes.size())
		return false;

	size_t offset= k_avatarTrackPreambleBytes;
	while (offset < outTrailerOffset)
	{
		const uint32_t recordBytes= readAvatarTrackValue<uint32_t>(bytes, offset);
		const size_t recordStart= offset + sizeof(uint32_t);
		const size_t floatBytes= recordBytes - sizeof(int32_t) - sizeof(int64_t);
		if (recordBytes < sizeof(int32_t) + sizeof(int64_t) || recordStart + recordBytes > outTrailerOffset
			|| floatBytes % sizeof(float) != 0)
		{
			return false;
		}

		AvatarTrackRecord record;
		record.avatarIndex= readAvatarTrackValue<int32_t>(bytes, recordStart);
		record.clientFrameIndex= readAvatarTrackValue<int64_t>(bytes, recordStart + sizeof(int32_t));
		record.floats.resize(floatBytes / sizeof(float));
		std::memcpy(record.floats.data(), bytes.data() + recordStart + sizeof(int32_t) + sizeof(int64_t), floatBytes);
		outRecords.push_back(std::move(record));

		offset= recordStart + recordBytes;
	}

	const std::string trailerText(bytes.begin() + (std::ptrdiff_t)outTrailerOffset, bytes.end());
	outTrailer= json::parse(trailerText, nullptr, false);

	return !outTrailer.is_discarded();
}

std::vector<float> makeAvatarTestFloats(size_t count, float base)
{
	std::vector<float> values(count);
	for (size_t index= 0; index < count; ++index)
	{
		values[index]= base + (float)index * 0.25f;
	}

	return values;
}

// The floats a record holds: the root transform, then the joint poses, then the morph weights
std::vector<float> concatAvatarTestFloats(const std::vector<float>& a, const std::vector<float>& b,
										  const std::vector<float>& c)
{
	std::vector<float> result= a;
	result.insert(result.end(), b.begin(), b.end());
	result.insert(result.end(), c.begin(), c.end());

	return result;
}

// Refused by the uploader before it opens a connection, so an upload ends at once with no server
constexpr const char* k_unservedBaseUrl= "ftp://127.0.0.1";
constexpr const char* k_testModelSha256= "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

// What one upload's callback saw
struct TestUpload
{
	std::atomic<int> callCount= 0;
	std::atomic<int> result= -1;
	// Set on the upload whose callback shuts the client down, once allQueued is set
	MikanContext shutdownContext= nullptr;
	const std::atomic<bool>* allQueued= nullptr;
	std::atomic<int> shutdownResult= -1;
};

bool waitForTestCondition(const std::function<bool()>& condition)
{
	const auto deadline= std::chrono::steady_clock::now() + std::chrono::seconds(5);
	while (!condition())
	{
		if (std::chrono::steady_clock::now() > deadline)
			return false;
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}

	return true;
}

void MIKAN_CALLBACK onTestUploadCompleted(MikanCoreResult result, void* userdata)
{
	TestUpload* upload= static_cast<TestUpload*>(userdata);
	upload->result= (int)result;
	++upload->callCount;

	if (upload->shutdownContext != nullptr)
	{
		const std::atomic<bool>* allQueued= upload->allQueued;
		waitForTestCondition([allQueued]() { return allQueued->load(); });
		upload->shutdownResult= (int)Mikan_Shutdown(upload->shutdownContext);
	}
}
} // namespace

//-- public interface -----
bool run_avatar_buffer_unit_tests()
{
	UNIT_TEST_MODULE_BEGIN("avatar_buffer")
	UNIT_TEST_MODULE_CALL_TEST(avatar_buffer_test_c_api_round_trip);
	UNIT_TEST_MODULE_CALL_TEST(avatar_buffer_test_shots_upload_together);
	UNIT_TEST_MODULE_CALL_TEST(avatar_buffer_test_request_router);
	UNIT_TEST_MODULE_CALL_TEST(avatar_buffer_test_publish_client_frame_index);
	UNIT_TEST_MODULE_CALL_TEST(avatar_buffer_test_requests_after_shutdown);
	UNIT_TEST_MODULE_CALL_TEST(avatar_buffer_test_non_ascii_model_path);
	UNIT_TEST_MODULE_CALL_TEST(avatar_buffer_test_shutdown_from_upload_callback);
	UNIT_TEST_MODULE_END()
}

//-- tests -----
bool avatar_buffer_test_c_api_round_trip()
{
	UNIT_TEST_BEGIN("C API buffer round trip")

	const std::string clientName= "avatar_buffer_test";
	const std::string recordingId= "take-0001";
	const std::filesystem::path bufferPath= avatarBufferPath(clientName, recordingId);
	std::error_code ec;
	std::filesystem::remove(bufferPath, ec);

	MikanContext context= nullptr;
	success&= UNIT_TEST_CHECK(Mikan_Initialize(clientName.c_str(), MikanLogLevel_Fatal, nullptr, &context)
							  == MikanCoreResult_Success);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	// Avatar A: three joints and two morph targets
	const int32_t parentsA[]= {-1, 0, 1};
	const std::vector<float> restPoseA= makeAvatarTestFloats(21, 1.f);
	MikanAvatarDescriptor avatarA= {};
	avatarA.avatar_id= 7;
	avatarA.name= "Avatar A";
	avatarA.model_sha256= "aaaa";
	avatarA.joint_count= 3;
	avatarA.joint_names= "hips\nspine\nhead";
	avatarA.joint_parents= parentsA;
	avatarA.rest_pose= restPoseA.data();
	avatarA.morph_target_count= 2;
	avatarA.morph_target_names= "blink\nsmile";

	// Avatar B: one joint and no morph targets, then two joints once registered again
	const int32_t parentsB[]= {-1};
	const std::vector<float> restPoseB= makeAvatarTestFloats(7, 50.f);
	MikanAvatarDescriptor avatarB= {};
	avatarB.avatar_id= 12;
	avatarB.name= "Avatar B";
	avatarB.model_sha256= "bbbb";
	avatarB.joint_count= 1;
	avatarB.joint_names= "root";
	avatarB.joint_parents= parentsB;
	avatarB.rest_pose= restPoseB.data();

	const int32_t parentsB2[]= {-1, 0};
	const std::vector<float> restPoseB2= makeAvatarTestFloats(14, 80.f);
	MikanAvatarDescriptor avatarB2= avatarB;
	avatarB2.joint_count= 2;
	avatarB2.joint_names= "root\ntail";
	avatarB2.joint_parents= parentsB2;
	avatarB2.rest_pose= restPoseB2.data();

	const std::vector<float> rootTransform1= makeAvatarTestFloats(16, 100.f);
	const std::vector<float> rootTransform2= makeAvatarTestFloats(16, 200.f);
	const std::vector<float> jointsA1= makeAvatarTestFloats(21, 300.f);
	const std::vector<float> jointsA2= makeAvatarTestFloats(21, 400.f);
	const std::vector<float> morphsA1= {0.1f, 0.9f};
	const std::vector<float> morphsA2= {0.2f, 0.8f};
	const std::vector<float> jointsB1= makeAvatarTestFloats(7, 500.f);
	const std::vector<float> jointsB2= makeAvatarTestFloats(14, 600.f);
	const std::vector<float> noFloats;

	// Refused with no buffer open
	success&= UNIT_TEST_CHECK(
		Mikan_WriteAvatarPose(context, 7, 0, rootTransform1.data(), jointsA1.data(), 21, morphsA1.data(), 2)
		== MikanCoreResult_RequestFailed);
	success&= UNIT_TEST_CHECK(Mikan_RegisterAvatar(context, &avatarA) == MikanCoreResult_RequestFailed);
	success&= UNIT_TEST_CHECK(Mikan_CloseAvatarDataBuffer(context) == MikanCoreResult_RequestFailed);
	success&= UNIT_TEST_CHECK(
		Mikan_UploadAvatarDataBuffer(context, "http://127.0.0.1:1", recordingId.c_str(), nullptr, nullptr)
		== MikanCoreResult_NoData);
	success&= UNIT_TEST_CHECK(Mikan_UploadAvatarDataBuffer(context, "http://127.0.0.1:1", nullptr, nullptr, nullptr)
							  == MikanCoreResult_NullParam);
	success&=
		UNIT_TEST_CHECK(Mikan_OpenAvatarDataBuffer(context, recordingId.c_str(), -1) == MikanCoreResult_InvalidParam);

	success&= UNIT_TEST_CHECK(Mikan_OpenAvatarDataBuffer(context, recordingId.c_str(), 0) == MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(Mikan_OpenAvatarDataBuffer(context, "another-take", 0) == MikanCoreResult_RequestFailed);

	success&= UNIT_TEST_CHECK(Mikan_RegisterAvatar(context, &avatarA) == MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(Mikan_RegisterAvatar(context, &avatarB) == MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(Mikan_RegisterAvatar(context, &avatarA) == MikanCoreResult_InvalidParam);

	// Malformed registrations: a parent after its joint, and a name list short of its count
	const int32_t badParents[]= {-1, 2, 0};
	MikanAvatarDescriptor badParentAvatar= avatarA;
	badParentAvatar.avatar_id= 30;
	badParentAvatar.joint_parents= badParents;
	success&= UNIT_TEST_CHECK(Mikan_RegisterAvatar(context, &badParentAvatar) == MikanCoreResult_MalformedParameters);
	MikanAvatarDescriptor badNamesAvatar= avatarA;
	badNamesAvatar.avatar_id= 31;
	badNamesAvatar.joint_names= "hips\nspine";
	success&= UNIT_TEST_CHECK(Mikan_RegisterAvatar(context, &badNamesAvatar) == MikanCoreResult_MalformedParameters);

	// Refused poses: an unknown avatar and counts that differ from the registration
	success&= UNIT_TEST_CHECK(
		Mikan_WriteAvatarPose(context, 99, 100, rootTransform1.data(), jointsA1.data(), 21, morphsA1.data(), 2)
		== MikanCoreResult_InvalidParam);
	success&= UNIT_TEST_CHECK(
		Mikan_WriteAvatarPose(context, 7, 100, rootTransform1.data(), jointsA1.data(), 14, morphsA1.data(), 2)
		== MikanCoreResult_MalformedParameters);
	success&= UNIT_TEST_CHECK(
		Mikan_WriteAvatarPose(context, 7, 100, rootTransform1.data(), jointsA1.data(), 21, morphsA1.data(), 1)
		== MikanCoreResult_MalformedParameters);

	// Records 0 to 2
	success&= UNIT_TEST_CHECK(
		Mikan_WriteAvatarPose(context, 7, 100, rootTransform1.data(), jointsA1.data(), 21, morphsA1.data(), 2)
		== MikanCoreResult_Success);
	success&=
		UNIT_TEST_CHECK(Mikan_WriteAvatarPose(context, 12, 100, rootTransform2.data(), jointsB1.data(), 7, nullptr, 0)
						== MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(
		Mikan_WriteAvatarPose(context, 7, 101, rootTransform2.data(), jointsA2.data(), 21, morphsA2.data(), 2)
		== MikanCoreResult_Success);

	// B leaves, and comes back with a different skeleton as a third table entry
	success&= UNIT_TEST_CHECK(Mikan_UnregisterAvatar(context, 12) == MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(Mikan_UnregisterAvatar(context, 12) == MikanCoreResult_InvalidParam);
	success&=
		UNIT_TEST_CHECK(Mikan_WriteAvatarPose(context, 12, 101, rootTransform1.data(), jointsB1.data(), 7, nullptr, 0)
						== MikanCoreResult_InvalidParam);
	success&= UNIT_TEST_CHECK(Mikan_RegisterAvatar(context, &avatarB2) == MikanCoreResult_Success);

	// Record 3
	success&=
		UNIT_TEST_CHECK(Mikan_WriteAvatarPose(context, 12, 102, rootTransform1.data(), jointsB2.data(), 14, nullptr, 0)
						== MikanCoreResult_Success);

	// The open buffer's shot is not complete, so its recording cannot upload yet
	success&= UNIT_TEST_CHECK(
		Mikan_UploadAvatarDataBuffer(context, "http://127.0.0.1:1", recordingId.c_str(), nullptr, nullptr)
		== MikanCoreResult_RequestFailed);
	success&= UNIT_TEST_CHECK(Mikan_CloseAvatarDataBuffer(context) == MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(
		Mikan_WriteAvatarPose(context, 7, 103, rootTransform1.data(), jointsA1.data(), 21, morphsA1.data(), 2)
		== MikanCoreResult_RequestFailed);

	// A model upload with nothing to send fails before it starts
	success&= UNIT_TEST_CHECK(Mikan_UploadAvatarModel(context, "http://127.0.0.1:1", recordingId.c_str(), "aaaa",
													  nullptr, nullptr, 0, nullptr, nullptr)
							  == MikanCoreResult_NullParam);
	success&= UNIT_TEST_CHECK(
		Mikan_UploadAvatarModel(context, "", recordingId.c_str(), "aaaa", nullptr, "x", 1, nullptr, nullptr)
		== MikanCoreResult_InvalidParam);

	std::vector<uint8_t> bytes;
	success&= UNIT_TEST_CHECK(readAvatarTrackBytes(bufferPath, bytes));

	uint64_t trailerOffset= 0;
	std::vector<AvatarTrackRecord> records;
	json trailer;
	success&= UNIT_TEST_CHECK(parseAvatarTrackBytes(bytes, trailerOffset, records, trailer));
	success&= UNIT_TEST_CHECK(records.size() == 4);
	if (!success)
	{
		Mikan_Shutdown(context);
		std::filesystem::remove(bufferPath, ec);
		UNIT_TEST_COMPLETE()
	}

	success&= UNIT_TEST_CHECK(records[0].avatarIndex == 0 && records[0].clientFrameIndex == 100);
	success&= UNIT_TEST_CHECK(records[0].floats == concatAvatarTestFloats(rootTransform1, jointsA1, morphsA1));
	success&= UNIT_TEST_CHECK(records[1].avatarIndex == 1 && records[1].clientFrameIndex == 100);
	success&= UNIT_TEST_CHECK(records[1].floats == concatAvatarTestFloats(rootTransform2, jointsB1, noFloats));
	success&= UNIT_TEST_CHECK(records[2].avatarIndex == 0 && records[2].clientFrameIndex == 101);
	success&= UNIT_TEST_CHECK(records[2].floats == concatAvatarTestFloats(rootTransform2, jointsA2, morphsA2));
	success&= UNIT_TEST_CHECK(records[3].avatarIndex == 2 && records[3].clientFrameIndex == 102);
	success&= UNIT_TEST_CHECK(records[3].floats == concatAvatarTestFloats(rootTransform1, jointsB2, noFloats));

	success&= UNIT_TEST_CHECK(trailer.value("format", "") == "mikan-avatar-track");
	success&= UNIT_TEST_CHECK(trailer.value("version", 0) == 2);
	success&= UNIT_TEST_CHECK(trailer.value("recording_id", "") == recordingId);
	success&= UNIT_TEST_CHECK(trailer.value("shot_index", -1) == 0);
	success&= UNIT_TEST_CHECK(trailer.value("client_id", "") == clientName);
	success&= UNIT_TEST_CHECK(trailer.value("record_count", 0) == 4);

	const json avatars= trailer.value("avatars", json::array());
	success&= UNIT_TEST_CHECK(avatars.is_array() && avatars.size() == 3);
	if (success)
	{
		const json& entryA= avatars[0];
		success&= UNIT_TEST_CHECK(entryA.value("id", 0) == 7);
		success&= UNIT_TEST_CHECK(entryA.value("name", "") == "Avatar A");
		success&= UNIT_TEST_CHECK(entryA.value("model_sha256", "") == "aaaa");
		success&= UNIT_TEST_CHECK(entryA["joint_names"] == json({"hips", "spine", "head"}));
		success&= UNIT_TEST_CHECK(entryA["joint_parents"] == json({-1, 0, 1}));
		success&= UNIT_TEST_CHECK(entryA["rest_pose"].get<std::vector<float>>() == restPoseA);
		success&= UNIT_TEST_CHECK(entryA["morph_target_names"] == json({"blink", "smile"}));

		const json& entryB= avatars[1];
		success&= UNIT_TEST_CHECK(entryB.value("id", 0) == 12);
		success&= UNIT_TEST_CHECK(entryB["joint_names"] == json({"root"}));
		success&= UNIT_TEST_CHECK(entryB["joint_parents"] == json({-1}));
		success&= UNIT_TEST_CHECK(entryB["rest_pose"].get<std::vector<float>>() == restPoseB);
		success&= UNIT_TEST_CHECK(entryB["morph_target_names"] == json::array());

		const json& entryB2= avatars[2];
		success&= UNIT_TEST_CHECK(entryB2.value("id", 0) == 12);
		success&= UNIT_TEST_CHECK(entryB2["joint_names"] == json({"root", "tail"}));
		success&= UNIT_TEST_CHECK(entryB2["joint_parents"] == json({-1, 0}));
		success&= UNIT_TEST_CHECK(entryB2["rest_pose"].get<std::vector<float>>() == restPoseB2);
	}

	// Opening the next buffer keeps the closed one, which waits for its recording's upload
	const std::string nextRecordingId= "take-0002";
	const std::filesystem::path nextBufferPath= avatarBufferPath(clientName, nextRecordingId);
	success&=
		UNIT_TEST_CHECK(Mikan_OpenAvatarDataBuffer(context, nextRecordingId.c_str(), 0) == MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(std::filesystem::exists(bufferPath, ec));
	success&= UNIT_TEST_CHECK(std::filesystem::exists(nextBufferPath, ec));

	// Shutting down completes the open buffer, which an empty take leaves as a preamble and trailer
	success&= UNIT_TEST_CHECK(Mikan_Shutdown(context) == MikanCoreResult_Success);

	std::vector<uint8_t> nextBytes;
	std::vector<AvatarTrackRecord> nextRecords;
	json nextTrailer;
	success&= UNIT_TEST_CHECK(readAvatarTrackBytes(nextBufferPath, nextBytes));
	success&= UNIT_TEST_CHECK(parseAvatarTrackBytes(nextBytes, trailerOffset, nextRecords, nextTrailer));
	success&= UNIT_TEST_CHECK(trailerOffset == k_avatarTrackPreambleBytes && nextRecords.empty());
	success&= UNIT_TEST_CHECK(nextTrailer.value("record_count", -1) == 0);

	std::filesystem::remove(bufferPath, ec);
	std::filesystem::remove(nextBufferPath, ec);

	UNIT_TEST_COMPLETE()
}

bool avatar_buffer_test_shots_upload_together()
{
	UNIT_TEST_BEGIN("a recording's shots upload in one call, and a failed upload keeps them")

	const std::string clientName= "avatar_shots_test";
	const std::string recordingId= "take-shots";
	const std::string otherRecordingId= "take-other";
	const std::filesystem::path shotPath0= avatarBufferPath(clientName, recordingId, 0);
	const std::filesystem::path shotPath1= avatarBufferPath(clientName, recordingId, 1);
	const std::filesystem::path otherPath= avatarBufferPath(clientName, otherRecordingId, 0);
	std::error_code ec;
	std::filesystem::remove(shotPath0, ec);
	std::filesystem::remove(shotPath1, ec);
	std::filesystem::remove(otherPath, ec);

	MikanContext context= nullptr;
	success&= UNIT_TEST_CHECK(Mikan_Initialize(clientName.c_str(), MikanLogLevel_Fatal, nullptr, &context)
							  == MikanCoreResult_Success);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	const int32_t parents[]= {-1};
	const std::vector<float> restPose= makeAvatarTestFloats(7, 1.f);
	MikanAvatarDescriptor avatar= {};
	avatar.avatar_id= 5;
	avatar.name= "Shot Avatar";
	avatar.model_sha256= "dddd";
	avatar.joint_count= 1;
	avatar.joint_names= "root";
	avatar.joint_parents= parents;
	avatar.rest_pose= restPose.data();
	const std::vector<float> rootTransform= makeAvatarTestFloats(16, 10.f);
	const std::vector<float> joints= makeAvatarTestFloats(7, 20.f);

	// Shot 0 holds one record, shot 1 two, and another recording's shot one
	const auto writeShot= [&](const std::string& shotRecordingId, int32_t shotIndex, int recordCount) -> bool
	{
		bool bWritten=
			Mikan_OpenAvatarDataBuffer(context, shotRecordingId.c_str(), shotIndex) == MikanCoreResult_Success
			&& Mikan_RegisterAvatar(context, &avatar) == MikanCoreResult_Success;
		for (int recordIndex= 0; recordIndex < recordCount; ++recordIndex)
		{
			bWritten= bWritten
					  && Mikan_WriteAvatarPose(context, 5, 100 * shotIndex + recordIndex, rootTransform.data(),
											   joints.data(), 7, nullptr, 0)
							 == MikanCoreResult_Success;
		}
		return bWritten && Mikan_CloseAvatarDataBuffer(context) == MikanCoreResult_Success;
	};
	success&= UNIT_TEST_CHECK(writeShot(recordingId, 0, 1));
	success&= UNIT_TEST_CHECK(writeShot(recordingId, 1, 2));
	success&= UNIT_TEST_CHECK(writeShot(otherRecordingId, 0, 1));

	// Each shot is its own file, its trailer naming its shot
	const auto checkShotFile= [&](const std::filesystem::path& path, int32_t shotIndex, size_t recordCount) -> bool
	{
		std::vector<uint8_t> bytes;
		uint64_t trailerOffset= 0;
		std::vector<AvatarTrackRecord> records;
		json trailer;
		return readAvatarTrackBytes(path, bytes) && parseAvatarTrackBytes(bytes, trailerOffset, records, trailer)
			   && trailer.value("version", 0) == 2 && trailer.value("recording_id", "") == recordingId
			   && trailer.value("shot_index", -1) == shotIndex && records.size() == recordCount
			   && records[0].clientFrameIndex == 100 * shotIndex;
	};
	success&= UNIT_TEST_CHECK(checkShotFile(shotPath0, 0, 1));
	success&= UNIT_TEST_CHECK(checkShotFile(shotPath1, 1, 2));

	// One upload call takes every shot of the recording. With no server it fails, keeping both.
	TestUpload failedUpload;
	success&= UNIT_TEST_CHECK(Mikan_UploadAvatarDataBuffer(context, k_unservedBaseUrl, recordingId.c_str(),
														   onTestUploadCompleted, &failedUpload)
							  == MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(waitForTestCondition([&failedUpload]() { return failedUpload.callCount.load() == 1; }));
	success&= UNIT_TEST_CHECK(failedUpload.result.load() == (int)MikanCoreResult_SocketError);
	success&= UNIT_TEST_CHECK(std::filesystem::exists(shotPath0, ec) && std::filesystem::exists(shotPath1, ec));

	// The retry takes them again, and answers once for both
	TestUpload retryUpload;
	success&= UNIT_TEST_CHECK(Mikan_UploadAvatarDataBuffer(context, k_unservedBaseUrl, recordingId.c_str(),
														   onTestUploadCompleted, &retryUpload)
							  == MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(waitForTestCondition([&retryUpload]() { return retryUpload.callCount.load() == 1; }));
	std::this_thread::sleep_for(std::chrono::milliseconds(50));
	success&= UNIT_TEST_CHECK(retryUpload.callCount.load() == 1);
	success&= UNIT_TEST_CHECK(std::filesystem::exists(shotPath0, ec) && std::filesystem::exists(shotPath1, ec));

	// A recording with no closed shot has nothing to send, and the other recording is untouched
	success&= UNIT_TEST_CHECK(Mikan_UploadAvatarDataBuffer(context, k_unservedBaseUrl, "take-unknown", nullptr, nullptr)
							  == MikanCoreResult_NoData);
	success&= UNIT_TEST_CHECK(std::filesystem::exists(otherPath, ec));

	// Shot 0 opened again replaces its closed file
	success&= UNIT_TEST_CHECK(writeShot(recordingId, 0, 3));
	success&= UNIT_TEST_CHECK(checkShotFile(shotPath0, 0, 3));

	Mikan_Shutdown(context);
	std::filesystem::remove(shotPath0, ec);
	std::filesystem::remove(shotPath1, ec);
	std::filesystem::remove(otherPath, ec);

	UNIT_TEST_COMPLETE()
}

bool avatar_buffer_test_request_router()
{
	UNIT_TEST_BEGIN("request router")

	const std::string clientName= "avatar_router_test";
	const std::string recordingId= "take-router";
	const std::filesystem::path bufferPath= avatarBufferPath(clientName, recordingId, 2);
	std::error_code ec;
	std::filesystem::remove(bufferPath, ec);

	IMikanAPIPtr api= IMikanAPI::createMikanAPI();
	success&= UNIT_TEST_CHECK(api->init(clientName.c_str(), MikanLogLevel_Fatal, nullptr) == MikanAPIResult::Success);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	const auto sendAndFetch= [&api](MikanRequest& request) -> MikanAPIResult
	{
		MikanResponseFuture future= api->sendRequest(request);
		MikanResponsePtr response= future.fetchResponse(0);
		return response ? response->resultCode : MikanAPIResult::GeneralError;
	};

	OpenAvatarDataBuffer openRequest;
	openRequest.recording_id= recordingId.c_str();
	openRequest.shot_index= 2;
	success&= UNIT_TEST_CHECK(sendAndFetch(openRequest) == MikanAPIResult::Success);

	RegisterAvatar registerRequest;
	registerRequest.avatar_id= 3;
	registerRequest.name= "Router Avatar";
	registerRequest.model_sha256= "cccc";
	registerRequest.joint_names.push_back(Serialization::String("root"));
	registerRequest.joint_parents.push_back(-1);
	for (float value : makeAvatarTestFloats(7, 1.f))
	{
		registerRequest.rest_pose.push_back(value);
	}
	registerRequest.morph_target_names.push_back(Serialization::String("blink"));

	// A rest pose short of seven floats per joint is refused before it reaches the core
	RegisterAvatar shortRequest;
	shortRequest.avatar_id= 4;
	shortRequest.joint_names.push_back(Serialization::String("root"));
	shortRequest.joint_parents.push_back(-1);
	shortRequest.rest_pose.push_back(0.f);
	success&= UNIT_TEST_CHECK(sendAndFetch(shortRequest) == MikanAPIResult::MalformedParameters);
	success&= UNIT_TEST_CHECK(sendAndFetch(registerRequest) == MikanAPIResult::Success);

	// Columns hold x0..x3, y0..y3, z0..z3, w0..w3, so the row major record reads x0, y0, z0, w0 first
	WriteAvatarPose poseRequest;
	poseRequest.avatar_id= 3;
	poseRequest.client_frame_index= 42;
	MikanMatrix4f& m= poseRequest.root_transform;
	m.x0= 1.f;
	m.x1= 2.f;
	m.x2= 3.f;
	m.x3= 4.f;
	m.y0= 5.f;
	m.y1= 6.f;
	m.y2= 7.f;
	m.y3= 8.f;
	m.z0= 9.f;
	m.z1= 10.f;
	m.z2= 11.f;
	m.z3= 12.f;
	m.w0= 13.f;
	m.w1= 14.f;
	m.w2= 15.f;
	m.w3= 16.f;
	const std::vector<float> jointPoses= makeAvatarTestFloats(7, 20.f);
	for (float value : jointPoses)
	{
		poseRequest.joint_poses.push_back(value);
	}
	poseRequest.morph_weights.push_back(0.5f);
	success&= UNIT_TEST_CHECK(sendAndFetch(poseRequest) == MikanAPIResult::Success);

	// No connection means no HTTP base URL, so an upload fails at once
	UploadAvatarDataBuffer uploadRequest;
	uploadRequest.recording_id= recordingId.c_str();
	MikanResponseFuture uploadFuture= api->sendRequest(uploadRequest);
	success&= UNIT_TEST_CHECK(uploadFuture.isCompleted());
	MikanResponsePtr uploadResponse= uploadFuture.fetchResponse(0);
	success&= UNIT_TEST_CHECK(uploadResponse && uploadResponse->resultCode == MikanAPIResult::NotConnected);

	// A negative byte count is refused before anything else
	const uint8_t modelByte= 0;
	UploadAvatarModel negativeModelRequest;
	negativeModelRequest.model_data= &modelByte;
	negativeModelRequest.model_data_size= -1;
	success&= UNIT_TEST_CHECK(sendAndFetch(negativeModelRequest) == MikanAPIResult::MalformedParameters);

	CloseAvatarDataBuffer closeRequest;
	success&= UNIT_TEST_CHECK(sendAndFetch(closeRequest) == MikanAPIResult::Success);

	std::vector<uint8_t> bytes;
	uint64_t trailerOffset= 0;
	std::vector<AvatarTrackRecord> records;
	json trailer;
	success&= UNIT_TEST_CHECK(readAvatarTrackBytes(bufferPath, bytes));
	success&= UNIT_TEST_CHECK(parseAvatarTrackBytes(bytes, trailerOffset, records, trailer));
	success&= UNIT_TEST_CHECK(records.size() == 1);
	if (success)
	{
		const std::vector<float> rowMajor= {1.f, 5.f, 9.f,  13.f, 2.f, 6.f, 10.f, 14.f,
											3.f, 7.f, 11.f, 15.f, 4.f, 8.f, 12.f, 16.f};
		const std::vector<float> morphWeights= {0.5f};
		success&= UNIT_TEST_CHECK(records[0].avatarIndex == 0 && records[0].clientFrameIndex == 42);
		success&= UNIT_TEST_CHECK(records[0].floats == concatAvatarTestFloats(rowMajor, jointPoses, morphWeights));
		success&= UNIT_TEST_CHECK(trailer["avatars"][0].value("name", "") == "Router Avatar");
		success&= UNIT_TEST_CHECK(trailer["avatars"][0]["morph_target_names"] == json({"blink"}));
		success&= UNIT_TEST_CHECK(trailer.value("shot_index", -1) == 2);
	}

	api->shutdown();
	std::filesystem::remove(bufferPath, ec);

	UNIT_TEST_COMPLETE()
}

// A publish carries the client frame index the poses are written under, -1 when the client sets none
bool avatar_buffer_test_publish_client_frame_index()
{
	UNIT_TEST_BEGIN("publish with and without a client frame index")

	PublishCameraRenderTargetTextures unset;
	unset.camera_id= 4;
	unset.frame_index= 42;
	success&= UNIT_TEST_CHECK(unset.client_frame_index == -1);

	PublishCameraRenderTargetTextures freeRunning;
	freeRunning.camera_id= 4;
	freeRunning.frame_index= -1;
	freeRunning.client_frame_index= 17;

	std::string error;
	json unsetParams;
	json freeRunningParams;
	success&= UNIT_TEST_CHECK(Serialization::serializeToJson(unset, unsetParams, error));
	success&= UNIT_TEST_CHECK(Serialization::serializeToJson(freeRunning, freeRunningParams, error));
	success&=
		UNIT_TEST_CHECK(unsetParams.value("frame_index", 0) == 42 && unsetParams.value("client_frame_index", 0) == -1);
	success&= UNIT_TEST_CHECK(freeRunningParams.value("frame_index", 0) == -1
							  && freeRunningParams.value("client_frame_index", 0) == 17);

	PublishCameraRenderTargetTextures received;
	success&= UNIT_TEST_CHECK(Serialization::deserializeFromJson(freeRunningParams, received, error));
	success&=
		UNIT_TEST_CHECK(received.camera_id == 4 && received.frame_index == -1 && received.client_frame_index == 17);

	// The core takes the frame index alone, and a context that is not connected refuses the publish
	success&= UNIT_TEST_CHECK(Mikan_PublishCameraRenderTargetTextures(nullptr, 4, -1) == MikanCoreResult_Uninitialized);
	MikanContext context= nullptr;
	success&= UNIT_TEST_CHECK(Mikan_Initialize("avatar_publish_test", MikanLogLevel_Fatal, nullptr, &context)
							  == MikanCoreResult_Success);
	if (context != nullptr)
	{
		success&=
			UNIT_TEST_CHECK(Mikan_PublishCameraRenderTargetTextures(context, 4, -1) == MikanCoreResult_NotConnected);
		Mikan_Shutdown(context);
	}

	UNIT_TEST_COMPLETE()
}

bool avatar_buffer_test_requests_after_shutdown()
{
	UNIT_TEST_BEGIN("requests after shutdown")

	IMikanAPIPtr api= IMikanAPI::createMikanAPI();
	success&=
		UNIT_TEST_CHECK(api->init("avatar_shutdown_test", MikanLogLevel_Fatal, nullptr) == MikanAPIResult::Success);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	api->shutdown();

	// The core context is gone, so each request answers without reaching it
	const auto sendAndFetch= [&api](MikanRequest& request) -> MikanAPIResult
	{
		MikanResponseFuture future= api->sendRequest(request);
		MikanResponsePtr response= future.fetchResponse(0);
		return response ? response->resultCode : MikanAPIResult::GeneralError;
	};

	OpenAvatarDataBuffer openRequest;
	openRequest.recording_id= "take-after-shutdown";
	success&= UNIT_TEST_CHECK(sendAndFetch(openRequest) == MikanAPIResult::Uninitialized);
	WriteAvatarPose poseRequest;
	poseRequest.avatar_id= 1;
	success&= UNIT_TEST_CHECK(sendAndFetch(poseRequest) == MikanAPIResult::Uninitialized);
	CloseAvatarDataBuffer closeRequest;
	success&= UNIT_TEST_CHECK(sendAndFetch(closeRequest) == MikanAPIResult::Uninitialized);
	UploadAvatarDataBuffer uploadRequest;
	success&= UNIT_TEST_CHECK(sendAndFetch(uploadRequest) == MikanAPIResult::NotConnected);

	UNIT_TEST_COMPLETE()
}

bool avatar_buffer_test_non_ascii_model_path()
{
	UNIT_TEST_BEGIN("model upload from a non-ASCII path")

	// An e acute and a CJK character, written as UTF-8
	const std::filesystem::path tempDirectory= std::filesystem::temp_directory_path();
	const std::filesystem::path modelPath=
		tempDirectory / PathUtils::utf8ToPath("mikan_model_\xC3\xA9\xE4\xB8\xAD.vrm");
	const std::filesystem::path missingPath= tempDirectory / PathUtils::utf8ToPath("mikan_missing_\xC3\xA9.vrm");
	const std::string modelPathUtf8= PathUtils::pathToUtf8(modelPath);
	const std::string missingPathUtf8= PathUtils::pathToUtf8(missingPath);
	{
		std::ofstream modelFile(modelPath, std::ios::binary);
		modelFile << "model bytes";
	}
	std::error_code ec;
	success&= UNIT_TEST_CHECK(std::filesystem::is_regular_file(modelPath, ec));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	// The file opens, so the upload gets as far as the URL. A missing one is named in UTF-8.
	const HttpDownloader::Result openedResult= HttpDownloader::uploadFile(std::string(k_unservedBaseUrl), modelPath);
	success&= UNIT_TEST_CHECK(openedResult.errorMessage.rfind("not an http or https URL", 0) == 0);
	const HttpDownloader::Result missingResult= HttpDownloader::uploadFile(std::string(k_unservedBaseUrl), missingPath);
	success&= UNIT_TEST_CHECK(missingResult.errorMessage.find(missingPathUtf8) != std::string::npos);

	// The core turns the UTF-8 path back into the file
	MikanContext context= nullptr;
	success&= UNIT_TEST_CHECK(Mikan_Initialize("avatar_path_test", MikanLogLevel_Fatal, nullptr, &context)
							  == MikanCoreResult_Success);
	if (success)
	{
		TestUpload upload;
		success&=
			UNIT_TEST_CHECK(Mikan_UploadAvatarModel(context, k_unservedBaseUrl, "take", k_testModelSha256,
													modelPathUtf8.c_str(), nullptr, 0, onTestUploadCompleted, &upload)
							== MikanCoreResult_Success);
		success&=
			UNIT_TEST_CHECK(Mikan_UploadAvatarModel(context, k_unservedBaseUrl, "take", k_testModelSha256,
													missingPathUtf8.c_str(), nullptr, 0, onTestUploadCompleted, &upload)
							== MikanCoreResult_InvalidParam);
		// The accepted upload's callback has to have run before the record it writes goes away
		success&= UNIT_TEST_CHECK(waitForTestCondition([&upload]() { return upload.callCount.load() == 1; }));
		success&= UNIT_TEST_CHECK(upload.result.load() == (int)MikanCoreResult_SocketError);

		Mikan_Shutdown(context);
	}

	std::filesystem::remove(modelPath, ec);

	UNIT_TEST_COMPLETE()
}

bool avatar_buffer_test_shutdown_from_upload_callback()
{
	UNIT_TEST_BEGIN("shutdown from an upload callback cancels the queued uploads once")

	MikanContext context= nullptr;
	success&= UNIT_TEST_CHECK(Mikan_Initialize("avatar_worker_test", MikanLogLevel_Fatal, nullptr, &context)
							  == MikanCoreResult_Success);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	// The first upload's callback shuts the client down on the worker thread, which cannot join
	// itself, while the other two are still queued behind it
	std::atomic<bool> bAllQueued= false;
	TestUpload uploads[3];
	uploads[0].shutdownContext= context;
	uploads[0].allQueued= &bAllQueued;

	const uint8_t modelBytes[]= {1, 2, 3, 4};
	for (TestUpload& upload : uploads)
	{
		success&=
			UNIT_TEST_CHECK(Mikan_UploadAvatarModel(context, k_unservedBaseUrl, "take", k_testModelSha256, nullptr,
													modelBytes, sizeof(modelBytes), onTestUploadCompleted, &upload)
							== MikanCoreResult_Success);
	}
	bAllQueued= true;

	// The context is freed by the callback, so nothing here touches it again. The records live
	// until the callback has stored the shutdown's result.
	success&= UNIT_TEST_CHECK(waitForTestCondition(
		[&uploads]()
		{
			return uploads[0].shutdownResult.load() != -1 && uploads[1].callCount.load() > 0
				   && uploads[2].callCount.load() > 0;
		}));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	// A second call would have arrived by now
	std::this_thread::sleep_for(std::chrono::milliseconds(50));

	success&= UNIT_TEST_CHECK(uploads[0].shutdownResult.load() == (int)MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(uploads[0].callCount.load() == 1);
	success&= UNIT_TEST_CHECK(uploads[0].result.load() == (int)MikanCoreResult_SocketError);
	success&= UNIT_TEST_CHECK(uploads[1].callCount.load() == 1);
	success&= UNIT_TEST_CHECK(uploads[1].result.load() == (int)MikanCoreResult_Canceled);
	success&= UNIT_TEST_CHECK(uploads[2].callCount.load() == 1);
	success&= UNIT_TEST_CHECK(uploads[2].result.load() == (int)MikanCoreResult_Canceled);

	UNIT_TEST_COMPLETE()
}
