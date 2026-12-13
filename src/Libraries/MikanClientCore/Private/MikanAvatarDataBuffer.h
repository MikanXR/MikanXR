#pragma once

//-- includes -----
#include "MikanCoreTypes.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

//-- definitions -----
/// The avatar data buffer: the "mikan-avatar-track" file a client appends avatar poses to while a
/// recording runs, whose layout MikanCoreCAPI.h states beside Mikan_OpenAvatarDataBuffer. The upload
/// worker takes a closed buffer's file through beginUpload and hands it back through endUpload, which
/// is why the state sits behind a mutex.
class MikanAvatarDataBuffer
{
public:
	MikanAvatarDataBuffer()= default;
	~MikanAvatarDataBuffer();

	MikanAvatarDataBuffer(const MikanAvatarDataBuffer&)= delete;
	MikanAvatarDataBuffer& operator=(const MikanAvatarDataBuffer&)= delete;

	MikanCoreResult open(const std::string& recordingId, const std::string& clientName);
	MikanCoreResult close();
	MikanCoreResult registerAvatar(const MikanAvatarDescriptor& descriptor);
	MikanCoreResult unregisterAvatar(int32_t avatarId);
	MikanCoreResult writePose(int32_t avatarId, int64_t frameIndex, const float* rootTransformRowMajor,
							  const float* jointPoses, uint32_t jointFloatCount, const float* morphWeights,
							  uint32_t morphCount);

	// Hands the closed buffer's file to an upload, which keeps it until endUpload
	MikanCoreResult beginUpload(std::filesystem::path& outFilePath, std::string& outRecordingId,
								std::string& outClientName);
	// A successful upload deletes the file. A failed one leaves it for another try, unless a newer
	// buffer has replaced it, which would have deleted it had it not been in use.
	void endUpload(const std::filesystem::path& filePath, bool bSuccess);

	// <temp>/mikan_avatars_<client name>_<recording id>.mkavtrk, each name with every character outside
	// [A-Za-z0-9._-] replaced by '_'
	static std::filesystem::path makeFilePath(const std::string& recordingId, const std::string& clientName);

private:
	struct AvatarEntry
	{
		int32_t avatarId= 0;
		std::string name;
		std::string modelSha256;
		std::vector<std::string> jointNames;
		std::vector<int32_t> jointParents;
		std::vector<float> restPose;
		std::vector<std::string> morphTargetNames;
	};

	MikanCoreResult closeLocked();
	bool writeBytes(const void* data, size_t size);
	void discardStreamLocked();

	std::mutex m_mutex;
	std::unique_ptr<std::ofstream> m_stream;
	std::vector<char> m_streamBuffer;

	// The open buffer's file, or the closed buffer's while m_bHasClosedBuffer
	std::filesystem::path m_filePath;
	std::string m_recordingId;
	std::string m_clientName;
	bool m_bIsOpen= false;
	bool m_bHasClosedBuffer= false;
	// Set by the open buffer's first failed pose write, after which every pose is refused unlogged
	bool m_bWriteFailed= false;

	// Every registration, in order. A record names its avatar by index into this table.
	std::vector<AvatarEntry> m_avatarTable;
	// The client's avatar id to the table index of its current registration
	std::map<int32_t, int32_t> m_registeredAvatars;
	uint64_t m_recordCount= 0;

	// The files an upload holds
	std::set<std::filesystem::path> m_uploadingFiles;
};
