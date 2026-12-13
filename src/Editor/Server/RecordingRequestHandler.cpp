#include "RecordingRequestHandler.h"
#include "AvatarTrack.h"
#include "HashUtils.h"
#include "Logger.h"
#include "MainWindow.h"
#include "MikanClientConnectionState.h"
#include "MikanRecordingEvents.h"
#include "MikanServer.h"
#include "PathUtils.h"
#include "ProjectManager.h"
#include "ServerResponseHelpers.h"
#include "TakeRecorderOutputComponent.h"
#include "TakeRecorderOutputSystem.h"

#include <nlohmann/json.hpp>

#include <atomic>
#include <chrono>
#include <cstring>
#include <memory>
#include <system_error>

const char* RecordingRequestHandler::k_avatarsRoutePath= "/recordings/avatars";
const char* RecordingRequestHandler::k_modelsRoutePath= "/recordings/models";

namespace
{
// Generous: it only trips when the main thread is wedged, not on a slow frame
constexpr int k_mainThreadHopTimeoutMs= 10000;
constexpr size_t k_sha256HexDigits= 64;

enum class eRecordingUploadKind : int
{
	avatarTrack,
	model,
};

HttpRouteResponse makeErrorResponse(int statusCode, const std::string& error)
{
	HttpRouteResponse response;
	response.statusCode= statusCode;
	response.body= nlohmann::json{{"error", error}}.dump();
	return response;
}

// Hidden and extensionless, so a catalog rescan between the two hops never lists it
std::string makeTempFileName()
{
	static std::atomic<unsigned int> s_counter{0};
	const auto ticks= std::chrono::steady_clock::now().time_since_epoch().count();
	return ".mikan_recording_upload_" + std::to_string(ticks) + "_" + std::to_string(s_counter++);
}

std::string findQueryArg(const HttpRouteRequest& request, const char* key)
{
	const auto it= request.queryArgs.find(key);
	return it != request.queryArgs.end() ? it->second : std::string();
}

// The client name of an avatar track upload, the sha256 of a model upload
const char* getNameArgKey(eRecordingUploadKind kind)
{
	return kind == eRecordingUploadKind::avatarTrack ? "client" : "sha256";
}

std::filesystem::path makeDestinationPath(eRecordingUploadKind kind, const std::filesystem::path& capturePath,
										  const std::string& nameArg)
{
	return kind == eRecordingUploadKind::avatarTrack ? AvatarTrack::trackSidecarPathForCapture(capturePath, nameArg)
													 : AvatarTrack::modelSidecarPathForCapture(capturePath, nameArg);
}

struct PlaceResult
{
	RecordingUploadLookup lookup;
	bool bPlaced= false;
	bool bReplaced= false;
	std::filesystem::path destinationPath;
	std::error_code errorCode;
};

bool resolveUploadDestination(eRecordingUploadKind kind, HttpInterprocessMessageServer* server,
							  const RecordingRequestHandler::RecordingLookup& lookup, const HttpRouteRequest& request,
							  std::filesystem::path& outBodyFilePath, HttpRouteResponse& outRefusal)
{
	if (request.method != "POST")
	{
		outRefusal= makeErrorResponse(405, "Upload with POST");
		return false;
	}

	const std::string recordingId= findQueryArg(request, "recording");
	if (recordingId.empty())
	{
		outRefusal= makeErrorResponse(400, "Missing recording query argument");
		return false;
	}

	const char* nameKey= getNameArgKey(kind);
	const std::string nameArg= findQueryArg(request, nameKey);
	if (nameArg.empty())
	{
		outRefusal= makeErrorResponse(400, std::string("Missing ") + nameKey + " query argument");
		return false;
	}

	if (kind == eRecordingUploadKind::model && !RecordingRequestHandler::isModelSha256(nameArg))
	{
		outRefusal= makeErrorResponse(400, "sha256 must be 64 lowercase hex digits");
		return false;
	}

	if (request.bodyLength == 0)
	{
		outRefusal= makeErrorResponse(400, "Empty body");
		return false;
	}

	// The recording and the connected clients are main-thread state
	const std::string clientName= kind == eRecordingUploadKind::avatarTrack ? nameArg : std::string();
	auto resolved= std::make_shared<RecordingUploadLookup>();
	const bool bResolveRan=
		server->runOnMainThread([lookup, recordingId, clientName, resolved]()
								{ lookup(recordingId, clientName, *resolved); }, k_mainThreadHopTimeoutMs);
	if (!bResolveRan)
	{
		outRefusal= makeErrorResponse(504, "Timed out waiting for the editor");
		return false;
	}
	if (!resolved->bProjectLoaded)
	{
		outRefusal= makeErrorResponse(503, "No project is loaded");
		return false;
	}
	if (!resolved->bRecordingFound)
	{
		outRefusal= makeErrorResponse(404, "Unknown recording");
		return false;
	}
	if (kind == eRecordingUploadKind::avatarTrack && !resolved->bClientConnected)
	{
		outRefusal= makeErrorResponse(403, "client is not a connected client");
		return false;
	}

	// The capture may still be packing, but its folder has to be there to receive the sidecar
	const std::filesystem::path folderDir= resolved->capturePath.parent_path();
	std::error_code ec;
	if (!std::filesystem::is_directory(folderDir, ec))
	{
		outRefusal= makeErrorResponse(500, "The recording's capture folder is missing");
		return false;
	}

	// The body lands beside its destination so the move into place stays on one volume
	outBodyFilePath= folderDir / makeTempFileName();
	return true;
}

HttpRouteResponse handleUploadRequest(eRecordingUploadKind kind, HttpInterprocessMessageServer* server,
									  const RecordingRequestHandler::RecordingLookup& lookup,
									  const HttpRouteRequest& request)
{
	const std::string recordingId= findQueryArg(request, "recording");
	const std::string nameArg= findQueryArg(request, getNameArgKey(kind));
	const std::filesystem::path tempPath= request.bodyFilePath;

	// A model is stored under its hash, so a body that does not hash to it never takes that name
	if (kind == eRecordingUploadKind::model && HashUtils::sha256File(tempPath) != nameArg)
	{
		std::error_code ec;
		std::filesystem::remove(tempPath, ec);
		return makeErrorResponse(400, "The body does not hash to sha256");
	}

	// Second hop: the project may have changed while the body streamed. Safe to run late: it only
	// consumes the temp file.
	auto placed= std::make_shared<PlaceResult>();
	const bool bPlaceRan= server->runOnMainThread(
		[kind, lookup, recordingId, nameArg, tempPath, placed]()
		{
			lookup(recordingId, std::string(), placed->lookup);

			std::error_code ec;
			if (placed->lookup.bProjectLoaded && placed->lookup.bRecordingFound)
			{
				placed->destinationPath= makeDestinationPath(kind, placed->lookup.capturePath, nameArg);
				placed->bReplaced= std::filesystem::exists(placed->destinationPath, ec);
				// The rename replaces a file already there
				std::filesystem::rename(tempPath, placed->destinationPath, placed->errorCode);
				placed->bPlaced= !placed->errorCode;
			}

			if (!placed->bPlaced)
			{
				std::filesystem::remove(tempPath, ec);
			}
		},
		k_mainThreadHopTimeoutMs);
	if (!bPlaceRan)
	{
		// The temp file stays for the late job to consume
		return makeErrorResponse(504, "Timed out waiting for the editor");
	}
	if (!placed->lookup.bProjectLoaded)
	{
		return makeErrorResponse(503, "No project is loaded");
	}
	if (!placed->lookup.bRecordingFound)
	{
		return makeErrorResponse(404, "Unknown recording");
	}
	if (!placed->bPlaced)
	{
		// MSVC maps a sharing violation, the destination held open by a reader, to permission_denied
		if (placed->errorCode == std::errc::permission_denied)
		{
			return makeErrorResponse(409, "Destination is in use: " + placed->errorCode.message());
		}
		return makeErrorResponse(500, "Could not move the upload into place: " + placed->errorCode.message());
	}

	const std::string storedPath= placed->destinationPath.lexically_normal()
									  .lexically_relative(placed->lookup.projectDir.lexically_normal())
									  .generic_string();

	MIKAN_MT_LOG_INFO("RecordingRequestHandler::handleUploadRequest")
		<< "Received " << request.bodyLength << " bytes for recording " << recordingId << " as " << storedPath
		<< (placed->bReplaced ? " (replaced)" : "");

	HttpRouteResponse response;
	response.body= nlohmann::json{{"storedPath", storedPath}, {"replaced", placed->bReplaced}}.dump();
	return response;
}

bool registerUploadRoute(HttpInterprocessMessageServer* server, const char* routePath, eRecordingUploadKind kind,
						 const RecordingRequestHandler::RecordingLookup& lookup)
{
	return server->setStreamingRouteHandler(
		routePath,
		[server, kind, lookup](const HttpRouteRequest& request, std::filesystem::path& outBodyFilePath,
							   HttpRouteResponse& outRefusal)
		{ return resolveUploadDestination(kind, server, lookup, request, outBodyFilePath, outRefusal); },
		[server, kind, lookup](const HttpRouteRequest& request)
		{ return handleUploadRequest(kind, server, lookup, request); });
}

// Whether the path sits under the directory, compared lexically
bool isPathUnderDirectory(const std::filesystem::path& path, const std::filesystem::path& directory)
{
	if (directory.empty())
		return false;

	const std::filesystem::path relativePath= path.lexically_normal().lexically_relative(directory.lexically_normal());
	return !relativePath.empty() && relativePath.begin()->string() != "..";
}
} // namespace

bool RecordingRequestHandler::startup(MainWindow* mainWindow)
{
	return registerRoutes(
		m_owner->getHttpMessageServer(),
		[this](const std::string& recordingId, const std::string& clientName, RecordingUploadLookup& outLookup)
		{ lookupRecording(recordingId, clientName, outLookup); });
}

void RecordingRequestHandler::shutdown() { removeRoutes(m_owner->getHttpMessageServer()); }

bool RecordingRequestHandler::registerRoutes(HttpInterprocessMessageServer* server, const RecordingLookup& lookup)
{
	return registerUploadRoute(server, k_avatarsRoutePath, eRecordingUploadKind::avatarTrack, lookup)
		   && registerUploadRoute(server, k_modelsRoutePath, eRecordingUploadKind::model, lookup);
}

void RecordingRequestHandler::removeRoutes(HttpInterprocessMessageServer* server)
{
	server->removeStreamingRouteHandler(k_avatarsRoutePath);
	server->removeStreamingRouteHandler(k_modelsRoutePath);
}

bool RecordingRequestHandler::isModelSha256(const std::string& text)
{
	if (text.size() != k_sha256HexDigits)
		return false;

	for (const char c : text)
	{
		if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
			return false;
	}

	return true;
}

// -- Recording Events -----
void RecordingRequestHandler::publishRecordingStartedEvent(const TakeRecordingInfo& info)
{
	MikanRecordingStartedEvent startedEvent;
	startedEvent.recording_id= info.recordingId.c_str();
	startedEvent.camera_id= info.cameraId;
	startedEvent.frame_rate= info.frameRate;

	m_owner->publishMikanJsonEvent(mikanEventToJsonRpc(startedEvent));
}

void RecordingRequestHandler::publishRecordingStoppedEvent(const TakeRecordingInfo& info)
{
	MikanRecordingStoppedEvent stoppedEvent;
	stoppedEvent.recording_id= info.recordingId.c_str();
	stoppedEvent.camera_id= info.cameraId;

	m_owner->publishMikanJsonEvent(mikanEventToJsonRpc(stoppedEvent));
}

// -- Upload Lookup -----
void RecordingRequestHandler::lookupRecording(const std::string& recordingId, const std::string& clientName,
											  RecordingUploadLookup& outLookup) const
{
	outLookup= RecordingUploadLookup();

	ProjectManagerPtr projectManager= m_owner->getOwnerWindow() != nullptr ? m_owner->getProjectManager() : nullptr;
	outLookup.bProjectLoaded= projectManager && projectManager->hasLoadedProject();
	if (!outLookup.bProjectLoaded)
		return;

	outLookup.projectDir= PathUtils::getProjectDirectory();

	// The system outlives a project, so a recording an earlier project began is not this one's
	TakeRecordingInfo info;
	TakeRecorderOutputSystemPtr takeRecorderSystem= projectManager->getSystemOfType<TakeRecorderOutputSystem>();
	if (takeRecorderSystem && takeRecorderSystem->findRecording(recordingId, info)
		&& isPathUnderDirectory(info.capturePath, outLookup.projectDir))
	{
		outLookup.bRecordingFound= true;
		outLookup.capturePath= info.capturePath;
	}

	if (!clientName.empty())
	{
		for (const auto& connection_it : m_owner->getConnectedClientStateMap())
		{
			const MikanClientConnectionStatePtr& connectionState= connection_it.second;
			if (connectionState->isClientInfoValid() && clientName == connectionState->getClientId())
			{
				outLookup.bClientConnected= true;
				break;
			}
		}
	}
}
