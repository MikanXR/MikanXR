#pragma once

#include "HttpInterprocessMessageServer.h"
#include "IServerRequestHandler.h"

#include <filesystem>
#include <functional>
#include <string>

struct TakeRecordingInfo;

// What the main thread knows of an upload's recording and client
struct RecordingUploadLookup
{
	bool bProjectLoaded= false;
	// A recording of the loaded project that a take recorder output began this session
	bool bRecordingFound= false;
	// A connected client holds the client name. Always false for a model upload, which names no client.
	bool bClientConnected= false;
	std::filesystem::path projectDir;
	// The captures/<take>.trackcamera the recording is packed into, which may not exist yet
	std::filesystem::path capturePath;
};

// The editor side of a client's avatar recording. Publishes MikanRecordingStartedEvent and
// MikanRecordingStoppedEvent as a take recorder output begins and stops a recording, and
// receives what a client recorded beside it once it stopped:
//
//   POST /recordings/avatars?recording=<id>&client=<client name>   body: the avatar track file
//   POST /recordings/models?recording=<id>&sha256=<model sha256>   body: the VRM model file
//
// Both are streaming routes shaped like the asset upload route: once the headers are in, a
// hop to the main thread checks the recording and the client, and the body streams into a
// hidden temporary file in the capture's folder. Once the body has landed, a second hop
// moves it into place beside the capture, as <capture stem>.avatars.<client>.bin or
// <capture stem>.avatar.<sha256>.vrm, replacing a file of the same name. The capture
// itself may still be packing.
//
// Replies are JSON: {"storedPath": "<project relative>", "replaced": bool} on 200,
// {"error": "..."} otherwise, with 400 for a missing or empty argument, a sha256 that is
// not 64 lowercase hex digits, or an empty body, 403 for a client name no connected client
// holds, 404 for a recording the loaded project does not know, 405 for a verb other than
// POST, 409 when the destination is held open by a reader, 500 when the capture folder is
// missing or the move failed, 503 when no project is loaded, 504 when the main thread did
// not answer in time.
class RecordingRequestHandler : public IServerRequestHandler
{
public:
	RecordingRequestHandler(class MikanServer* owner)
		: IServerRequestHandler(owner)
	{
	}

	virtual bool startup(class MainWindow* mainWindow) override;
	virtual void shutdown() override;

	void publishRecordingStartedEvent(const TakeRecordingInfo& info);
	void publishRecordingStoppedEvent(const TakeRecordingInfo& info);

	static const char* k_avatarsRoutePath;
	static const char* k_modelsRoutePath;

	// Called on the main thread. The client name is empty for a model upload.
	using RecordingLookup= std::function<void(const std::string& recordingId, const std::string& clientName,
											  RecordingUploadLookup& outLookup)>;
	// Registers both upload routes on a server with the given lookup, which the tests stub
	static bool registerRoutes(HttpInterprocessMessageServer* server, const RecordingLookup& lookup);
	static void removeRoutes(HttpInterprocessMessageServer* server);

	static bool isModelSha256(const std::string& text);

private:
	// The lookup against the editor's loaded project and connected clients
	void lookupRecording(const std::string& recordingId, const std::string& clientName,
						 RecordingUploadLookup& outLookup) const;
};
