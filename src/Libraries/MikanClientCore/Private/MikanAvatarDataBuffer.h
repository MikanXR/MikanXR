// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

//-- includes -----
#include "MikanCoreTypes.h"

#include <chrono>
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
/// A closed avatar data buffer: a completed file waiting to be uploaded
struct MikanClosedAvatarDataBuffer
{
	std::filesystem::path filePath;
	std::string recordingId;
	int32_t shotIndex= 0;
	std::string clientName;
};

/// The avatar data buffer: the "mikan-avatar-track" file a client appends avatar poses to while a
/// shot of a recording runs, whose layout MikanCoreCAPI.h states beside Mikan_OpenAvatarDataBuffer.
/// One buffer is open at a time. A closed one is kept until it uploads, or until a buffer of another
/// recording opens, since only the recording being written is still uploaded. The upload worker
/// takes a recording's closed files through beginUpload and hands each back through endUpload,
/// which is why the state sits behind a mutex.
class MikanAvatarDataBuffer
{
public:
	MikanAvatarDataBuffer()= default;
	~MikanAvatarDataBuffer();

	MikanAvatarDataBuffer(const MikanAvatarDataBuffer&)= delete;
	MikanAvatarDataBuffer& operator=(const MikanAvatarDataBuffer&)= delete;

	MikanCoreResult open(const std::string& recordingId, int32_t shotIndex, const std::string& clientName);
	MikanCoreResult close();
	MikanCoreResult registerAvatar(const MikanAvatarDescriptor& descriptor);
	MikanCoreResult unregisterAvatar(int32_t avatarId);
	MikanCoreResult writePose(int32_t avatarId, int64_t clientFrameIndex, const float* rootTransformRowMajor,
							  const float* jointPoses, uint32_t jointFloatCount, const float* morphWeights,
							  uint32_t morphCount);

	// Hands every closed buffer of the recording, in shot order, to an upload, which keeps each
	// file until its endUpload
	MikanCoreResult beginUpload(const std::string& recordingId, std::vector<MikanClosedAvatarDataBuffer>& outBuffers);
	// A successful upload deletes the file. A failed one stays closed for another try while its
	// recording is the one opened last, and is deleted once a later recording has opened.
	void endUpload(const std::filesystem::path& filePath, bool bSuccess);

	// Deletes every buffer and its file, the open one included, since none can be uploaded any more.
	// Called once the upload worker has shut down, so the files an upload held go too.
	void discardAll();

	// Deletes the files in the temp directory that makeFilePath names for this client and whose last
	// write is older than maxAge, which a client that ended without its shutdown leaves behind. A
	// client whose name extends this one's past an '_' names files that match too, which the age
	// leaves alone while that client runs. Never throws.
	static void deleteStaleFiles(const std::string& clientName, std::chrono::seconds maxAge);

	// <temp>/mikan_avatars_<client name>_<recording id>_<shot index>.mkavtrk, each name with every
	// character outside [A-Za-z0-9._-] replaced by '_'
	static std::filesystem::path makeFilePath(const std::string& recordingId, int32_t shotIndex,
											  const std::string& clientName);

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
	void discardAllLocked();

	std::mutex m_mutex;
	std::unique_ptr<std::ofstream> m_stream;
	std::vector<char> m_streamBuffer;

	// The open buffer's file and what it records. The recording id outlives the close, naming the
	// recording opened last.
	std::filesystem::path m_filePath;
	std::string m_recordingId;
	int32_t m_shotIndex= 0;
	std::string m_clientName;
	bool m_bIsOpen= false;

	// The completed files not yet uploaded, in the order they closed
	std::vector<MikanClosedAvatarDataBuffer> m_closedBuffers;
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
