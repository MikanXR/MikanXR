// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "HttpInterprocessMessageServer.h"
#include "IServerRequestHandler.h"
#include "MikanTypeFwd.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

struct TakeRecordingShotInfo;

// What the main thread knows of an upload's recording, shot and client
struct RecordingUploadLookup
{
	bool bProjectLoaded= false;
	// A recording an output of TakeRecorderOutputSystem began this session
	bool bRecordingFound= false;
	// The recording holds the shot. Only an avatar track upload names a shot.
	bool bShotFound= false;
	// A connected client holds the client name. Always false for a model upload, which names no client.
	bool bClientConnected= false;
	std::filesystem::path projectDir;
	// The shot's folder, which receives its avatar tracks
	std::filesystem::path shotFolder;
	// The folder the recording's shots share, which receives its avatar models
	std::filesystem::path sharedFolder;
};

// An upload moved into place, reported on the main thread
struct RecordingUploadPlacement
{
	bool bModel= false;
	std::string recordingId;
	// The shot and client of an avatar track
	int32_t shotIndex= 0;
	std::string clientName;
	// The hash of a model
	std::string modelSha256;
	std::filesystem::path storedPath;
};

// The editor side of a client's avatar recording. Publishes the recording, shot and scene events
// as a take recorder output begins and stops a recording and its shots and as the current scene
// changes, and receives what a client recorded once the recording stopped:
//
//   POST /recordings/avatars?recording=<id>&shot=<index>&client=<client name>   body: an avatar track file
//   POST /recordings/models?recording=<id>&sha256=<model sha256>                 body: the VRM model file
//
// A missing shot is shot 0. Both are streaming routes shaped like the asset upload route: once
// the headers are in, a hop to main thread asks TakeRecorderOutputSystem for the shot's folder or
// the recording's shared folder and checks the client, and the body streams into a hidden
// temporary file in that folder's avatars/ subfolder. Once the body has landed, a second hop
// moves it into place as avatars/<client>_<recording id>_<shot index>.mkavtrk in the shot's
// folder, replacing a file of the same name, or as avatars/<sha256>.vrm in the shared folder,
// where a model already there is kept and the upload answers as stored.
//
// Replies are JSON: {"storedPath": "<project relative, or absolute outside the project>",
// "replaced": bool} on 200, {"error": "..."} otherwise, with 400 for a missing or empty argument,
// a shot that is not a non-negative integer, a sha256 that is not 64 lowercase hex digits, or an
// empty body, 403 for a client name no connected client holds, 404 for a recording or shot the
// editor does not know, 405 for a verb other than POST, 409 when the destination is held open by a
// reader, 500 when the folder is missing or the move failed, 503 when no project is loaded, 504
// when the main thread did not answer in time.
class RecordingRequestHandler : public IServerRequestHandler
{
public:
	RecordingRequestHandler(class MikanServer* owner)
		: IServerRequestHandler(owner)
	{
	}

	virtual bool startup(class MainWindow* mainWindow) override;
	virtual void shutdown() override;

	void publishRecordingStartedEvent(const std::string& recordingId);
	void publishRecordingStoppedEvent(const std::string& recordingId);
	void publishShotStartedEvent(const TakeRecordingShotInfo& shot);
	void publishShotStoppedEvent(const std::string& recordingId, int32_t shotIndex);
	void publishSceneChangedEvent(MikanSceneID sceneId, const std::string& sceneName, MikanCameraID cameraId);

	// The JSON-RPC text of each event, as every client receives it
	static std::string makeRecordingStartedEventJson(const std::string& recordingId);
	static std::string makeRecordingStoppedEventJson(const std::string& recordingId);
	static std::string makeShotStartedEventJson(const TakeRecordingShotInfo& shot);
	static std::string makeShotStoppedEventJson(const std::string& recordingId, int32_t shotIndex);
	static std::string makeSceneChangedEventJson(MikanSceneID sceneId, const std::string& sceneName,
												 MikanCameraID cameraId);

	static const char* k_avatarsRoutePath;
	static const char* k_modelsRoutePath;

	// Called on the main thread. The shot index is -1 and the client name empty for a model upload.
	using RecordingLookup= std::function<void(const std::string& recordingId, int32_t shotIndex,
											  const std::string& clientName, RecordingUploadLookup& outLookup)>;
	// Called on the main thread once an upload has been moved into place
	using UploadPlacedHandler= std::function<void(const RecordingUploadPlacement& placement)>;
	// Registers both upload routes on a server with the given lookup, which the tests stub
	static bool registerRoutes(HttpInterprocessMessageServer* server, const RecordingLookup& lookup,
							   const UploadPlacedHandler& onPlaced= UploadPlacedHandler());
	static void removeRoutes(HttpInterprocessMessageServer* server);

	static bool isModelSha256(const std::string& text);
	// A missing shot argument is shot 0. False for anything but a non-negative int32.
	static bool parseShotIndex(const std::string& text, int32_t& outShotIndex);

	// <shot folder>/avatars/<client>_<recording id>_<shot index>.mkavtrk, each name with every
	// character outside [A-Za-z0-9._-] replaced by '_'
	static std::filesystem::path makeAvatarTrackPath(const std::filesystem::path& shotFolder,
													 const std::string& recordingId, int32_t shotIndex,
													 const std::string& clientName);
	// <shared folder>/avatars/<sha256>.vrm
	static std::filesystem::path makeAvatarModelPath(const std::filesystem::path& sharedFolder,
													 const std::string& modelSha256);

private:
	// The lookup against the editor's loaded project and connected clients
	void lookupRecording(const std::string& recordingId, int32_t shotIndex, const std::string& clientName,
						 RecordingUploadLookup& outLookup) const;
	// Tells TakeRecorderOutputSystem an upload is in place, which joins it into its shots
	void onUploadPlaced(const RecordingUploadPlacement& placement) const;
};
