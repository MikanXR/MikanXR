#pragma once

#include "MikanAPITypes.h"
#include "MikanResponseFuture.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using IMikanAPIPtr= std::shared_ptr<class IMikanAPI>;

struct MikanRecordingStartedEvent;
struct MikanRecordingStoppedEvent;

// `-avatar`: drives the avatar requests against a take the editor records. Two synthetic avatars
// register when a recording starts, each frame published for the recorded camera writes one pose
// per avatar under that frame's index, and the stop closes the buffer and uploads it with both
// models, one from memory and one from a file. Every pose is a pure function of the frame index,
// so a reader of the take can recompute what was written.
class TestAvatarExercise
{
public:
	TestAvatarExercise();
	~TestAvatarExercise();

	void handleRecordingStarted(IMikanAPIPtr mikanAPI, const MikanRecordingStartedEvent& startedEvent);
	void handleRecordingStopped(IMikanAPIPtr mikanAPI, const MikanRecordingStoppedEvent& stoppedEvent);
	void handleDisconnected(IMikanAPIPtr mikanAPI);

	// Called beside the publish of each frame a camera renders
	void writePoses(IMikanAPIPtr mikanAPI, MikanCameraID cameraId, int64_t frameIndex);

	// Logs the uploads that have finished
	void update();
	void dispose(IMikanAPIPtr mikanAPI);

private:
	void registerAvatars(IMikanAPIPtr mikanAPI);
	void closeBuffer(IMikanAPIPtr mikanAPI);
	void uploadModel(IMikanAPIPtr mikanAPI, int avatarIndex);

	struct PendingUpload
	{
		PendingUpload(const std::string& inLabel, MikanResponseFuture&& inFuture)
			: label(inLabel)
			, future(std::move(inFuture))
		{
		}

		std::string label;
		MikanResponseFuture future;
	};

	std::string m_recordingId;
	MikanCameraID m_recordingCameraId= INVALID_MIKAN_ID;
	bool m_bIsBufferOpen= false;

	// Each avatar's model bytes and their SHA-256, made once
	std::vector<std::vector<uint8_t>> m_modelPayloads;
	std::vector<std::string> m_modelSha256s;
	// The second avatar's model, written to the temp directory so it uploads from a file
	std::filesystem::path m_modelFilePath;

	// Held by pointer, since a future moves but does not move assign
	std::vector<std::unique_ptr<PendingUpload>> m_pendingUploads;
};
