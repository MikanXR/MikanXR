#include "AvatarTrackTests.h"
#include "unit_test.h"

#include "AvatarTrack.h"
#include "MikanCoreCAPI.h"

#include <nlohmann/json.hpp>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdio.h>
#include <string>
#include <vector>

namespace
{
const char* k_recordingId= "0b3c7c2e-aaaa-4bbb-8ccc-0123456789ab";
const char* k_clientId= "Avatar Test Client";
const std::string k_shaA= "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
const std::string k_shaB= "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210";

struct TestAvatar
{
	int id= 0;
	std::string name;
	std::string sha256;
	std::vector<std::string> jointNames;
	std::vector<int> jointParents;
	std::vector<float> restPose;
	std::vector<std::string> morphTargetNames;

	size_t recordBytes() const { return 12 + 4 * (16 + 7 * jointNames.size() + morphTargetNames.size()); }
};

// Avatar A has two joints and a morph target, avatar B one joint and none
std::vector<TestAvatar> makeTestAvatars()
{
	TestAvatar avatarA;
	avatarA.id= 7;
	avatarA.name= "Alice";
	avatarA.sha256= k_shaA;
	avatarA.jointNames= {"hips", "spine"};
	avatarA.jointParents= {-1, 0};
	avatarA.restPose= {0.f, 0.f, 0.f, 1.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.2f, 0.f};
	avatarA.morphTargetNames= {"blink"};

	TestAvatar avatarB;
	avatarB.id= 9;
	avatarB.name= "Bob";
	avatarB.sha256= k_shaB;
	avatarB.jointNames= {"root"};
	avatarB.jointParents= {-1};
	avatarB.restPose= {0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f};

	return {avatarA, avatarB};
}

// A recognizable value per record and float slot
float recordFloat(int recordIndex, size_t slot) { return (float)(recordIndex * 100) + (float)slot * 0.5f; }

// Writes a track file byte by byte, the way the format describes it
struct TrackFileBuilder
{
	std::vector<uint8_t> bytes;

	void putBytes(const void* data, size_t size)
	{
		const uint8_t* source= static_cast<const uint8_t*>(data);
		bytes.insert(bytes.end(), source, source + size);
	}
	void putU32(uint32_t value) { putBytes(&value, sizeof(value)); }
	void putI32(int32_t value) { putBytes(&value, sizeof(value)); }
	void putI64(int64_t value) { putBytes(&value, sizeof(value)); }
	void putU64(uint64_t value) { putBytes(&value, sizeof(value)); }
	void putF32(float value) { putBytes(&value, sizeof(value)); }

	void begin()
	{
		const char magic[8]= {'M', 'K', 'A', 'V', 'T', 'R', 'K', '\0'};
		putBytes(magic, sizeof(magic));
		putU32(1);
		putU32(0);
		putU64(0);
	}

	// A record whose body is laid out for the given avatar, filed under avatarIndex
	void addRecord(int recordIndex, int32_t avatarIndex, int64_t frameIndex, const TestAvatar& layout)
	{
		putU32((uint32_t)layout.recordBytes());
		putI32(avatarIndex);
		putI64(frameIndex);
		const size_t floatCount= 16 + 7 * layout.jointNames.size() + layout.morphTargetNames.size();
		for (size_t slot= 0; slot < floatCount; ++slot)
			putF32(recordFloat(recordIndex, slot));
	}

	void finish(const std::vector<TestAvatar>& avatars, uint64_t recordCount)
	{
		nlohmann::json avatarTable= nlohmann::json::array();
		for (const TestAvatar& avatar : avatars)
		{
			avatarTable.push_back({{"id", avatar.id},
								   {"name", avatar.name},
								   {"model_sha256", avatar.sha256},
								   {"joint_names", avatar.jointNames},
								   {"joint_parents", avatar.jointParents},
								   {"rest_pose", avatar.restPose},
								   {"morph_target_names", avatar.morphTargetNames}});
		}

		nlohmann::json trailer;
		trailer["format"]= "mikan-avatar-track";
		trailer["version"]= 1;
		trailer["recording_id"]= k_recordingId;
		trailer["client_id"]= k_clientId;
		trailer["record_count"]= recordCount;
		trailer["avatars"]= avatarTable;

		const uint64_t trailerOffset= bytes.size();
		const std::string trailerText= trailer.dump();
		putBytes(trailerText.data(), trailerText.size());
		std::memcpy(bytes.data() + 16, &trailerOffset, sizeof(trailerOffset));
	}
};

// Three records: A and B at frame 10, then A at frame 11
std::vector<uint8_t> makeValidTrackBytes()
{
	const std::vector<TestAvatar> avatars= makeTestAvatars();

	TrackFileBuilder builder;
	builder.begin();
	builder.addRecord(0, 0, 10, avatars[0]);
	builder.addRecord(1, 1, 10, avatars[1]);
	builder.addRecord(2, 0, 11, avatars[0]);
	builder.finish(avatars, 3);
	return builder.bytes;
}

void patchU32(std::vector<uint8_t>& bytes, size_t offset, uint32_t value)
{
	std::memcpy(bytes.data() + offset, &value, sizeof(value));
}

void patchU64(std::vector<uint8_t>& bytes, size_t offset, uint64_t value)
{
	std::memcpy(bytes.data() + offset, &value, sizeof(value));
}

// Whether a load of the bytes is refused and leaves the track empty
bool isRefused(const std::vector<uint8_t>& bytes)
{
	AvatarTrack track;
	const bool bLoaded= track.loadFromBytes(bytes);
	return !bLoaded && !track.isLoaded() && track.getRecordCount() == 0 && track.getAvatars().empty();
}

// A throwaway folder, removed on destruction
struct FixtureDir
{
	std::filesystem::path root;

	FixtureDir()
	{
		root= std::filesystem::temp_directory_path() / "mikan_avatar_track_tests";
		std::filesystem::remove_all(root);
		std::filesystem::create_directories(root);
	}

	~FixtureDir()
	{
		std::error_code ignored;
		std::filesystem::remove_all(root, ignored);
	}

	void touch(const char* fileName) const { std::ofstream(root / fileName, std::ios::binary) << "x"; }
};
} // namespace

bool avatar_track_test_sidecar_paths()
{
	UNIT_TEST_BEGIN("sidecar paths sit beside the capture by stem and the scan finds every client's track")

	FixtureDir fixture;
	const std::filesystem::path capturePath= fixture.root / "take_20261212_120000.trackcamera";

	success&= UNIT_TEST_CHECK(AvatarTrack::sanitizeClientName("Unity Client/1:x") == "Unity_Client_1_x");
	success&= UNIT_TEST_CHECK(AvatarTrack::sanitizeClientName("a.B-c_9") == "a.B-c_9");
	// Each byte of a multibyte character becomes its own underscore
	success&= UNIT_TEST_CHECK(AvatarTrack::sanitizeClientName("caf\xC3\xA9") == "caf__");

	success&= UNIT_TEST_CHECK(AvatarTrack::trackSidecarPathForCapture(capturePath, "Unity Client")
							  == fixture.root / "take_20261212_120000.avatars.Unity_Client.bin");
	success&= UNIT_TEST_CHECK(AvatarTrack::modelSidecarPathForCapture(capturePath, k_shaA)
							  == fixture.root / ("take_20261212_120000.avatar." + k_shaA + ".vrm"));

	fixture.touch("take_20261212_120000.trackcamera");
	fixture.touch("take_20261212_120000.frames.json");
	fixture.touch("take_20261212_120000.avatars.Warudo.bin");
	fixture.touch("take_20261212_120000.avatars.Unity_Client.bin");
	fixture.touch(("take_20261212_120000.avatar." + k_shaA + ".vrm").c_str());
	// No client name, another take's track, and a track with the wrong extension
	fixture.touch("take_20261212_120000.avatars..bin");
	fixture.touch("take_20261212_130000.avatars.Warudo.bin");
	fixture.touch("take_20261212_120000.avatars.Warudo.json");

	const std::vector<std::filesystem::path> sidecars= AvatarTrack::findTrackSidecarsForCapture(capturePath);
	success&= UNIT_TEST_CHECK(sidecars.size() == 2);
	if (sidecars.size() == 2)
	{
		success&= UNIT_TEST_CHECK(sidecars[0].filename() == "take_20261212_120000.avatars.Unity_Client.bin");
		success&= UNIT_TEST_CHECK(sidecars[1].filename() == "take_20261212_120000.avatars.Warudo.bin");
	}

	// A capture whose folder is gone has no sidecars
	success&=
		UNIT_TEST_CHECK(AvatarTrack::findTrackSidecarsForCapture(fixture.root / "gone" / "x.trackcamera").empty());

	UNIT_TEST_COMPLETE()
}

bool avatar_track_test_reads_two_layouts()
{
	UNIT_TEST_BEGIN("the reader takes two avatars of different layouts and every record's pose")

	FixtureDir fixture;
	const std::filesystem::path trackPath= fixture.root / "take.avatars.client.bin";
	{
		const std::vector<uint8_t> bytes= makeValidTrackBytes();
		std::ofstream file(trackPath, std::ios::binary);
		file.write(reinterpret_cast<const char*>(bytes.data()), (std::streamsize)bytes.size());
	}

	AvatarTrack track;
	success&= UNIT_TEST_CHECK(track.loadFromFile(trackPath));
	success&= UNIT_TEST_CHECK(track.isLoaded() && track.getAvatars().size() == 2 && track.getRecordCount() == 3);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	success&= UNIT_TEST_CHECK(track.getRecordingId() == k_recordingId);
	success&= UNIT_TEST_CHECK(track.getClientId() == k_clientId);

	const std::vector<TestAvatar> expected= makeTestAvatars();
	for (size_t avatarIndex= 0; avatarIndex < expected.size(); ++avatarIndex)
	{
		const AvatarTrackAvatar& avatar= track.getAvatars()[avatarIndex];
		success&= UNIT_TEST_CHECK(avatar.clientAvatarId == expected[avatarIndex].id);
		success&= UNIT_TEST_CHECK(avatar.name == expected[avatarIndex].name);
		success&= UNIT_TEST_CHECK(avatar.modelSha256 == expected[avatarIndex].sha256);
		success&= UNIT_TEST_CHECK(avatar.jointNames == expected[avatarIndex].jointNames);
		success&= UNIT_TEST_CHECK(avatar.jointParents == expected[avatarIndex].jointParents);
		success&= UNIT_TEST_CHECK(avatar.restPose == expected[avatarIndex].restPose);
		success&= UNIT_TEST_CHECK(avatar.morphTargetNames == expected[avatarIndex].morphTargetNames);
	}

	const int expectedAvatarIndices[3]= {0, 1, 0};
	const int64_t expectedFrameIndices[3]= {10, 10, 11};
	for (int recordIndex= 0; recordIndex < 3; ++recordIndex)
	{
		const AvatarTrackRecord& record= track.getRecord(recordIndex);
		success&= UNIT_TEST_CHECK(record.avatarIndex == expectedAvatarIndices[recordIndex]);
		success&= UNIT_TEST_CHECK(record.frameIndex == expectedFrameIndices[recordIndex]);

		// The file's row-major element (row, column) is glm's [column][row]
		bool bRootMatches= true;
		for (int row= 0; row < 4; ++row)
		{
			for (int column= 0; column < 4; ++column)
				bRootMatches&= (record.rootTransform[column][row] == recordFloat(recordIndex, row * 4 + column));
		}
		success&= UNIT_TEST_CHECK(bRootMatches);

		const TestAvatar& layout= expected[record.avatarIndex];
		const size_t jointFloats= 7 * layout.jointNames.size();
		bool bPoseMatches= true;
		for (size_t slot= 0; slot < jointFloats; ++slot)
			bPoseMatches&= (record.jointPoses[slot] == recordFloat(recordIndex, 16 + slot));
		for (size_t slot= 0; slot < layout.morphTargetNames.size(); ++slot)
			bPoseMatches&= (record.morphWeights[slot] == recordFloat(recordIndex, 16 + jointFloats + slot));
		success&= UNIT_TEST_CHECK(bPoseMatches);
	}

	// The records still point at the buffer once the track has moved
	AvatarTrack moved= std::move(track);
	success&= UNIT_TEST_CHECK(moved.getRecordCount() == 3 && moved.getRecord(2).jointPoses[0] == recordFloat(2, 16));

	UNIT_TEST_COMPLETE()
}

bool avatar_track_test_rejections()
{
	UNIT_TEST_BEGIN("the reader refuses each structural error and is left empty")

	const std::vector<TestAvatar> avatars= makeTestAvatars();
	const std::vector<uint8_t> validBytes= makeValidTrackBytes();
	success&= UNIT_TEST_CHECK(!isRefused(validBytes));

	std::vector<uint8_t> badMagic= validBytes;
	badMagic[0]= 'X';
	success&= UNIT_TEST_CHECK(isRefused(badMagic));

	std::vector<uint8_t> badVersion= validBytes;
	patchU32(badVersion, 8, 2);
	success&= UNIT_TEST_CHECK(isRefused(badVersion));

	// A buffer the client never closed
	std::vector<uint8_t> noTrailer= validBytes;
	patchU64(noTrailer, 16, 0);
	success&= UNIT_TEST_CHECK(isRefused(noTrailer));

	std::vector<uint8_t> trailerPastEnd= validBytes;
	patchU64(trailerPastEnd, 16, validBytes.size() + 10);
	success&= UNIT_TEST_CHECK(isRefused(trailerPastEnd));

	std::vector<uint8_t> trailerInPreamble= validBytes;
	patchU64(trailerInPreamble, 16, 8);
	success&= UNIT_TEST_CHECK(isRefused(trailerInPreamble));

	// The first record claims more bytes than lie before the trailer
	std::vector<uint8_t> overrun= validBytes;
	patchU32(overrun, 24, 100000);
	success&= UNIT_TEST_CHECK(isRefused(overrun));

	// A record filed under avatar B but laid out for avatar A
	{
		TrackFileBuilder builder;
		builder.begin();
		builder.addRecord(0, 1, 10, avatars[0]);
		builder.finish(avatars, 1);
		success&= UNIT_TEST_CHECK(isRefused(builder.bytes));
	}

	// A record naming an avatar past the table
	{
		TrackFileBuilder builder;
		builder.begin();
		builder.addRecord(0, 0, 10, avatars[0]);
		builder.addRecord(1, 2, 10, avatars[0]);
		builder.finish(avatars, 2);
		success&= UNIT_TEST_CHECK(isRefused(builder.bytes));
	}

	// A trailer counting a record the file does not hold
	{
		TrackFileBuilder builder;
		builder.begin();
		builder.addRecord(0, 0, 10, avatars[0]);
		builder.addRecord(1, 1, 10, avatars[1]);
		builder.finish(avatars, 3);
		success&= UNIT_TEST_CHECK(isRefused(builder.bytes));
	}

	// A trailer that is not JSON
	std::vector<uint8_t> badTrailer= validBytes;
	badTrailer.back()= '#';
	success&= UNIT_TEST_CHECK(isRefused(badTrailer));

	success&= UNIT_TEST_CHECK(isRefused(std::vector<uint8_t>()));

	AvatarTrack missing;
	success&=
		UNIT_TEST_CHECK(!missing.loadFromFile(std::filesystem::temp_directory_path() / "mikan_no_such.avatars.bin"));

	UNIT_TEST_COMPLETE()
}

bool avatar_track_test_sdk_round_trip()
{
	UNIT_TEST_BEGIN("a buffer the client SDK writes reads back through the reader")

	MikanContext context= nullptr;
	success&= UNIT_TEST_CHECK(Mikan_Initialize(k_clientId, MikanLogLevel_Error, nullptr, &context)
							  == MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(context != nullptr);
	if (context == nullptr)
	{
		UNIT_TEST_COMPLETE()
	}

	const int32_t parentsA[2]= {-1, 0};
	const float restA[14]= {0.f, 0.f, 0.f, 1.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.2f, 0.f};
	MikanAvatarDescriptor avatarA= {};
	avatarA.avatar_id= 7;
	avatarA.name= "Alice";
	avatarA.model_sha256= k_shaA.c_str();
	avatarA.joint_count= 2;
	avatarA.joint_names= "hips\nspine";
	avatarA.joint_parents= parentsA;
	avatarA.rest_pose= restA;
	avatarA.morph_target_count= 1;
	avatarA.morph_target_names= "blink";

	const int32_t parentsB[1]= {-1};
	const float restB[7]= {0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f};
	MikanAvatarDescriptor avatarB= {};
	avatarB.avatar_id= 9;
	avatarB.name= "Bob";
	avatarB.model_sha256= k_shaB.c_str();
	avatarB.joint_count= 1;
	avatarB.joint_names= "root";
	avatarB.joint_parents= parentsB;
	avatarB.rest_pose= restB;

	// Bob registered again with no joints and two morph targets takes a third table entry
	MikanAvatarDescriptor avatarBAgain= {};
	avatarBAgain.avatar_id= 9;
	avatarBAgain.name= "Bob";
	avatarBAgain.model_sha256= k_shaB.c_str();
	avatarBAgain.morph_target_count= 2;
	avatarBAgain.morph_target_names= "smile\nfrown";

	float root[16];
	for (int i= 0; i < 16; ++i)
		root[i]= (float)i;
	float jointsA[14];
	for (int i= 0; i < 14; ++i)
		jointsA[i]= 100.f + (float)i;
	const float morphA[1]= {0.25f};
	const float jointsB[7]= {0.f, 0.f, 0.f, 1.f, 1.f, 2.f, 3.f};
	const float morphBAgain[2]= {0.5f, 0.75f};

	success&= UNIT_TEST_CHECK(Mikan_OpenAvatarDataBuffer(context, k_recordingId) == MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(Mikan_RegisterAvatar(context, &avatarA) == MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(Mikan_RegisterAvatar(context, &avatarB) == MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(Mikan_WriteAvatarPose(context, 7, 100, root, jointsA, 14, morphA, 1)
							  == MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(Mikan_WriteAvatarPose(context, 9, 100, root, jointsB, 7, nullptr, 0)
							  == MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(Mikan_UnregisterAvatar(context, 9) == MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(Mikan_RegisterAvatar(context, &avatarBAgain) == MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(Mikan_WriteAvatarPose(context, 9, 101, root, nullptr, 0, morphBAgain, 2)
							  == MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(Mikan_CloseAvatarDataBuffer(context) == MikanCoreResult_Success);

	// The SDK names its buffer from the client name and the recording id, each sanitized
	const std::filesystem::path bufferPath= std::filesystem::temp_directory_path()
											/ ("mikan_avatars_" + AvatarTrack::sanitizeClientName(k_clientId) + "_"
											   + AvatarTrack::sanitizeClientName(k_recordingId) + ".mkavtrk");

	AvatarTrack track;
	success&= UNIT_TEST_CHECK(track.loadFromFile(bufferPath));
	const bool bShapeMatches= track.isLoaded() && track.getAvatars().size() == 3 && track.getRecordCount() == 3;
	success&= UNIT_TEST_CHECK(bShapeMatches);
	if (bShapeMatches)
	{
		success&= UNIT_TEST_CHECK(track.getRecordingId() == k_recordingId);
		success&= UNIT_TEST_CHECK(track.getClientId() == k_clientId);

		const AvatarTrackAvatar& tableA= track.getAvatars()[0];
		success&= UNIT_TEST_CHECK(tableA.clientAvatarId == 7 && tableA.name == "Alice" && tableA.modelSha256 == k_shaA);
		success&= UNIT_TEST_CHECK(tableA.jointNames == std::vector<std::string>({"hips", "spine"}));
		success&= UNIT_TEST_CHECK(tableA.jointParents == std::vector<int>({-1, 0}));
		success&= UNIT_TEST_CHECK(tableA.restPose == std::vector<float>(restA, restA + 14));
		success&= UNIT_TEST_CHECK(tableA.morphTargetNames == std::vector<std::string>({"blink"}));
		success&=
			UNIT_TEST_CHECK(track.getAvatars()[1].clientAvatarId == 9 && track.getAvatars()[1].jointNames.size() == 1);
		success&= UNIT_TEST_CHECK(track.getAvatars()[2].clientAvatarId == 9 && track.getAvatars()[2].jointNames.empty()
								  && track.getAvatars()[2].morphTargetNames.size() == 2);

		const AvatarTrackRecord& recordA= track.getRecord(0);
		success&= UNIT_TEST_CHECK(recordA.avatarIndex == 0 && recordA.frameIndex == 100);
		// Row-major element 3 is the x translation, glm's [3][0]
		success&= UNIT_TEST_CHECK(recordA.rootTransform[3][0] == 3.f && recordA.rootTransform[0][3] == 12.f);
		success&= UNIT_TEST_CHECK(std::memcmp(recordA.jointPoses, jointsA, sizeof(jointsA)) == 0);
		success&= UNIT_TEST_CHECK(recordA.morphWeights[0] == 0.25f);

		const AvatarTrackRecord& recordB= track.getRecord(1);
		success&= UNIT_TEST_CHECK(recordB.avatarIndex == 1 && recordB.frameIndex == 100);
		success&= UNIT_TEST_CHECK(std::memcmp(recordB.jointPoses, jointsB, sizeof(jointsB)) == 0);

		const AvatarTrackRecord& recordBAgain= track.getRecord(2);
		success&= UNIT_TEST_CHECK(recordBAgain.avatarIndex == 2 && recordBAgain.frameIndex == 101);
		success&= UNIT_TEST_CHECK(recordBAgain.morphWeights[0] == 0.5f && recordBAgain.morphWeights[1] == 0.75f);
	}
	else
	{
		printf("      loaded=%d avatars=%zu records=%zu from %s\n", (int)track.isLoaded(), track.getAvatars().size(),
			   track.getRecordCount(), bufferPath.string().c_str());
	}

	std::error_code ignored;
	std::filesystem::remove(bufferPath, ignored);
	Mikan_Shutdown(context);

	UNIT_TEST_COMPLETE()
}

bool run_avatar_track_tests()
{
	UNIT_TEST_MODULE_BEGIN("avatar_track")
	UNIT_TEST_MODULE_CALL_TEST(avatar_track_test_sidecar_paths);
	UNIT_TEST_MODULE_CALL_TEST(avatar_track_test_reads_two_layouts);
	UNIT_TEST_MODULE_CALL_TEST(avatar_track_test_rejections);
	UNIT_TEST_MODULE_CALL_TEST(avatar_track_test_sdk_round_trip);
	UNIT_TEST_MODULE_END()
}
