#pragma once

#include "glm/ext/matrix_float4x4.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// One entry of an avatar track's avatar table: the layout every record naming it was written with
struct AvatarTrackAvatar
{
	// The client's own id for the avatar. A client that registered an id again has an entry per registration.
	int clientAvatarId= -1;
	std::string name;
	// Lowercase hex SHA-256 of the avatar's model file, which names the model sidecar
	std::string modelSha256;
	std::vector<std::string> jointNames;
	// The parent joint's index per joint, -1 for a root
	std::vector<int> jointParents;
	// Seven floats per joint in model space: the rotation quaternion (x, y, z, w) then the translation (x, y, z)
	std::vector<float> restPose;
	std::vector<std::string> morphTargetNames;
};

// One avatar's pose for one frame. The pointers reach into the track's buffer and live as long as the track.
struct AvatarTrackRecord
{
	// Index into the track's avatar table
	int avatarIndex= -1;
	// The compositor frame index the client published the frame under
	int64_t frameIndex= -1;
	// Model space to stage space, column-major, transposed from the file's row-major layout
	glm::mat4 rootTransform= glm::mat4(1.f);
	// Seven floats per joint of the avatar, laid out as its rest pose
	const float* jointPoses= nullptr;
	// One weight per morph target of the avatar
	const float* morphWeights= nullptr;
};

// The avatar poses a client recorded beside a take, uploaded once the recording stopped
// as a sidecar of the take's capture: <capture stem>.avatars.<client>.bin, with each
// avatar's model beside it as <capture stem>.avatar.<sha256>.vrm.
//
// The file is "mikan-avatar-track" version 1, little endian: a 24 byte preamble (the
// magic, the version, a reserved word and the trailer offset), the records from offset 24
// to the trailer, each a uint32 byte count, the avatar index, the frame index, the row-major
// root transform, the joint poses and the morph weights, then a UTF-8 JSON trailer to the
// end of the file holding the recording id, the client id, the record count and the avatar
// table. The whole file is held in one buffer the records point into.
class AvatarTrack
{
public:
	inline static const std::string k_formatName= "mikan-avatar-track";
	static constexpr uint32_t k_version= 1;
	static constexpr size_t k_preambleBytes= 24;
	static constexpr size_t k_floatsPerJoint= 7;
	static constexpr size_t k_rootTransformFloats= 16;

	AvatarTrack()= default;
	// The records point into the buffer, which a move carries along and a copy would not
	AvatarTrack(const AvatarTrack&)= delete;
	AvatarTrack& operator=(const AvatarTrack&)= delete;
	AvatarTrack(AvatarTrack&&)= default;
	AvatarTrack& operator=(AvatarTrack&&)= default;

	// The client name as it appears in a file name: every character outside [A-Za-z0-9._-] becomes '_'
	static std::string sanitizeClientName(const std::string& clientName);
	// <capture stem>.avatars.<sanitized client name>.bin beside the capture
	static std::filesystem::path trackSidecarPathForCapture(const std::filesystem::path& capturePath,
															const std::string& clientName);
	// <capture stem>.avatar.<sha256>.vrm beside the capture
	static std::filesystem::path modelSidecarPathForCapture(const std::filesystem::path& capturePath,
															const std::string& modelSha256);
	// Every <capture stem>.avatars.*.bin beside the capture, sorted by name
	static std::vector<std::filesystem::path> findTrackSidecarsForCapture(const std::filesystem::path& capturePath);

	bool loadFromFile(const std::filesystem::path& path);
	// Takes the whole file's bytes. On any structural error the track is left empty and false is returned.
	bool loadFromBytes(std::vector<uint8_t> bytes);
	bool isLoaded() const { return m_bIsLoaded; }
	void clear();

	const std::string& getRecordingId() const { return m_recordingId; }
	// The client name the client connected with
	const std::string& getClientId() const { return m_clientId; }
	const std::vector<AvatarTrackAvatar>& getAvatars() const { return m_avatars; }
	// In file order, which is the order the client wrote them
	size_t getRecordCount() const { return m_records.size(); }
	const AvatarTrackRecord& getRecord(size_t recordIndex) const { return m_records[recordIndex]; }

private:
	bool parseTrailer(size_t trailerOffset);
	bool parseRecords(size_t trailerOffset);

	std::vector<uint8_t> m_bytes;
	std::string m_recordingId;
	std::string m_clientId;
	std::vector<AvatarTrackAvatar> m_avatars;
	std::vector<AvatarTrackRecord> m_records;
	uint64_t m_trailerRecordCount= 0;
	bool m_bIsLoaded= false;
};
