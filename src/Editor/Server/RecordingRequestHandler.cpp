#include "RecordingRequestHandler.h"
#include "AvatarTrack.h"
#include "HashUtils.h"
#include "Logger.h"
#include "MainWindow.h"
#include "MikanClientConnectionState.h"
#include "MikanRecordingEvents.h"
#include "MikanSceneEvents.h"
#include "MikanServer.h"
#include "PathUtils.h"
#include "ProjectManager.h"
#include "ServerResponseHelpers.h"
#include "TakeRecorderOutputSystem.h"

#include <nlohmann/json.hpp>

#include <atomic>
#include <charconv>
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
const char* k_avatarsFolderName= "avatars";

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

// A model upload names no shot
int32_t getLookupShotIndex(eRecordingUploadKind kind, int32_t shotIndex)
{
	return kind == eRecordingUploadKind::avatarTrack ? shotIndex : -1;
}

// The folder an upload of the kind lands in, its avatars/ subfolder
std::filesystem::path getDestinationDir(eRecordingUploadKind kind, const RecordingUploadLookup& lookup)
{
	const std::filesystem::path& folder=
		kind == eRecordingUploadKind::avatarTrack ? lookup.shotFolder : lookup.sharedFolder;
	return folder / k_avatarsFolderName;
}

std::filesystem::path makeDestinationPath(eRecordingUploadKind kind, const RecordingUploadLookup& lookup,
										  const std::string& recordingId, int32_t shotIndex, const std::string& nameArg)
{
	return kind == eRecordingUploadKind::avatarTrack
			   ? RecordingRequestHandler::makeAvatarTrackPath(lookup.shotFolder, recordingId, shotIndex, nameArg)
			   : RecordingRequestHandler::makeAvatarModelPath(lookup.sharedFolder, nameArg);
}

// Whether the path sits under the directory, compared lexically
bool isPathUnderDirectory(const std::filesystem::path& path, const std::filesystem::path& directory)
{
	if (directory.empty())
		return false;

	const std::filesystem::path relativePath= path.lexically_normal().lexically_relative(directory.lexically_normal());
	return !relativePath.empty() && relativePath.begin()->string() != "..";
}

// Project relative when the file is in the project, absolute otherwise
std::string makeStoredPathText(const std::filesystem::path& path, const std::filesystem::path& projectDir)
{
	if (isPathUnderDirectory(path, projectDir))
	{
		return path.lexically_normal().lexically_relative(projectDir.lexically_normal()).generic_string();
	}

	return path.lexically_normal().generic_string();
}

struct PlaceResult
{
	RecordingUploadLookup lookup;
	bool bPlaced= false;
	bool bReplaced= false;
	std::filesystem::path destinationPath;
	std::error_code errorCode;
};

// The lookup's refusal of an upload, false when it may proceed
bool refuseByLookup(eRecordingUploadKind kind, const RecordingUploadLookup& lookup, bool bCheckClient,
					HttpRouteResponse& outRefusal)
{
	if (!lookup.bProjectLoaded)
	{
		outRefusal= makeErrorResponse(503, "No project is loaded");
		return true;
	}
	if (!lookup.bRecordingFound)
	{
		outRefusal= makeErrorResponse(404, "Unknown recording");
		return true;
	}
	if (kind == eRecordingUploadKind::avatarTrack && !lookup.bShotFound)
	{
		outRefusal= makeErrorResponse(404, "Unknown shot");
		return true;
	}
	if (bCheckClient && kind == eRecordingUploadKind::avatarTrack && !lookup.bClientConnected)
	{
		outRefusal= makeErrorResponse(403, "client is not a connected client");
		return true;
	}

	return false;
}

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

	int32_t shotIndex= 0;
	if (kind == eRecordingUploadKind::avatarTrack
		&& !RecordingRequestHandler::parseShotIndex(findQueryArg(request, "shot"), shotIndex))
	{
		outRefusal= makeErrorResponse(400, "shot must be a non-negative integer");
		return false;
	}

	if (request.bodyLength == 0)
	{
		outRefusal= makeErrorResponse(400, "Empty body");
		return false;
	}

	// The recording and the connected clients are main-thread state
	const std::string clientName= kind == eRecordingUploadKind::avatarTrack ? nameArg : std::string();
	const int32_t lookupShotIndex= getLookupShotIndex(kind, shotIndex);
	auto resolved= std::make_shared<RecordingUploadLookup>();
	const bool bResolveRan= server->runOnMainThread([lookup, recordingId, lookupShotIndex, clientName, resolved]()
													{ lookup(recordingId, lookupShotIndex, clientName, *resolved); },
													k_mainThreadHopTimeoutMs);
	if (!bResolveRan)
	{
		outRefusal= makeErrorResponse(504, "Timed out waiting for the editor");
		return false;
	}
	if (refuseByLookup(kind, *resolved, true, outRefusal))
		return false;

	// The shot may still be writing its members, but its folder has to be there to receive the upload
	const std::filesystem::path folder=
		kind == eRecordingUploadKind::avatarTrack ? resolved->shotFolder : resolved->sharedFolder;
	std::error_code ec;
	if (folder.empty() || !std::filesystem::is_directory(folder, ec))
	{
		outRefusal= makeErrorResponse(500, "The recording's folder is missing");
		return false;
	}

	const std::filesystem::path destinationDir= getDestinationDir(kind, *resolved);
	std::filesystem::create_directories(destinationDir, ec);
	if (ec)
	{
		outRefusal= makeErrorResponse(500, "Could not create " + destinationDir.generic_string() + ": " + ec.message());
		return false;
	}

	// The body lands beside its destination so the move into place stays on one volume
	outBodyFilePath= destinationDir / makeTempFileName();
	return true;
}

HttpRouteResponse handleUploadRequest(eRecordingUploadKind kind, HttpInterprocessMessageServer* server,
									  const RecordingRequestHandler::RecordingLookup& lookup,
									  const RecordingRequestHandler::UploadPlacedHandler& onPlaced,
									  const HttpRouteRequest& request)
{
	const std::string recordingId= findQueryArg(request, "recording");
	const std::string nameArg= findQueryArg(request, getNameArgKey(kind));
	int32_t shotIndex= 0;
	if (kind == eRecordingUploadKind::avatarTrack)
	{
		RecordingRequestHandler::parseShotIndex(findQueryArg(request, "shot"), shotIndex);
	}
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
	const int32_t lookupShotIndex= getLookupShotIndex(kind, shotIndex);
	auto placed= std::make_shared<PlaceResult>();
	const bool bPlaceRan= server->runOnMainThread(
		[kind, lookup, onPlaced, recordingId, shotIndex, lookupShotIndex, nameArg, tempPath, placed]()
		{
			lookup(recordingId, lookupShotIndex, std::string(), placed->lookup);

			std::error_code ec;
			HttpRouteResponse ignoredRefusal;
			bool bMoved= false;
			if (!refuseByLookup(kind, placed->lookup, false, ignoredRefusal))
			{
				placed->destinationPath= makeDestinationPath(kind, placed->lookup, recordingId, shotIndex, nameArg);
				const bool bExists= std::filesystem::exists(placed->destinationPath, ec);
				if (kind == eRecordingUploadKind::model && bExists)
				{
					// A model is named by its hash, so the file already there holds the same bytes
					placed->bPlaced= true;
				}
				else
				{
					placed->bReplaced= bExists;
					std::filesystem::create_directories(placed->destinationPath.parent_path(), ec);
					// The rename replaces a file already there
					std::filesystem::rename(tempPath, placed->destinationPath, placed->errorCode);
					placed->bPlaced= !placed->errorCode;
					bMoved= placed->bPlaced;
				}
			}

			if (!bMoved)
			{
				std::filesystem::remove(tempPath, ec);
			}

			if (bMoved && onPlaced)
			{
				RecordingUploadPlacement placement;
				placement.bModel= kind == eRecordingUploadKind::model;
				placement.recordingId= recordingId;
				placement.shotIndex= shotIndex;
				placement.clientName= kind == eRecordingUploadKind::avatarTrack ? nameArg : std::string();
				placement.modelSha256= kind == eRecordingUploadKind::model ? nameArg : std::string();
				placement.storedPath= placed->destinationPath;
				onPlaced(placement);
			}
		},
		k_mainThreadHopTimeoutMs);
	if (!bPlaceRan)
	{
		// The temp file stays for the late job to consume
		return makeErrorResponse(504, "Timed out waiting for the editor");
	}

	HttpRouteResponse refusal;
	if (refuseByLookup(kind, placed->lookup, false, refusal))
		return refusal;
	if (!placed->bPlaced)
	{
		// MSVC maps a sharing violation, the destination held open by a reader, to permission_denied
		if (placed->errorCode == std::errc::permission_denied)
		{
			return makeErrorResponse(409, "Destination is in use: " + placed->errorCode.message());
		}
		return makeErrorResponse(500, "Could not move the upload into place: " + placed->errorCode.message());
	}

	const std::string storedPath= makeStoredPathText(placed->destinationPath, placed->lookup.projectDir);

	MIKAN_MT_LOG_INFO("RecordingRequestHandler::handleUploadRequest")
		<< "Received " << request.bodyLength << " bytes for recording " << recordingId << " as " << storedPath
		<< (placed->bReplaced ? " (replaced)" : "");

	HttpRouteResponse response;
	response.body= nlohmann::json{{"storedPath", storedPath}, {"replaced", placed->bReplaced}}.dump();
	return response;
}

bool registerUploadRoute(HttpInterprocessMessageServer* server, const char* routePath, eRecordingUploadKind kind,
						 const RecordingRequestHandler::RecordingLookup& lookup,
						 const RecordingRequestHandler::UploadPlacedHandler& onPlaced)
{
	return server->setStreamingRouteHandler(
		routePath,
		[server, kind, lookup](const HttpRouteRequest& request, std::filesystem::path& outBodyFilePath,
							   HttpRouteResponse& outRefusal)
		{ return resolveUploadDestination(kind, server, lookup, request, outBodyFilePath, outRefusal); },
		[server, kind, lookup, onPlaced](const HttpRouteRequest& request)
		{ return handleUploadRequest(kind, server, lookup, onPlaced, request); });
}
} // namespace

bool RecordingRequestHandler::startup(MainWindow* mainWindow)
{
	return registerRoutes(
		m_owner->getHttpMessageServer(),
		[this](const std::string& recordingId, int32_t shotIndex, const std::string& clientName,
			   RecordingUploadLookup& outLookup) { lookupRecording(recordingId, shotIndex, clientName, outLookup); },
		[this](const RecordingUploadPlacement& placement) { onUploadPlaced(placement); });
}

void RecordingRequestHandler::shutdown() { removeRoutes(m_owner->getHttpMessageServer()); }

bool RecordingRequestHandler::registerRoutes(HttpInterprocessMessageServer* server, const RecordingLookup& lookup,
											 const UploadPlacedHandler& onPlaced)
{
	return registerUploadRoute(server, k_avatarsRoutePath, eRecordingUploadKind::avatarTrack, lookup, onPlaced)
		   && registerUploadRoute(server, k_modelsRoutePath, eRecordingUploadKind::model, lookup, onPlaced);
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

bool RecordingRequestHandler::parseShotIndex(const std::string& text, int32_t& outShotIndex)
{
	if (text.empty())
	{
		outShotIndex= 0;
		return true;
	}

	// Digits only: from_chars would take a leading '-'
	for (const char c : text)
	{
		if (c < '0' || c > '9')
			return false;
	}

	int32_t value= 0;
	const auto [end, ec]= std::from_chars(text.data(), text.data() + text.size(), value);
	if (ec != std::errc() || end != text.data() + text.size())
		return false;

	outShotIndex= value;
	return true;
}

std::filesystem::path RecordingRequestHandler::makeAvatarTrackPath(const std::filesystem::path& shotFolder,
																   const std::string& recordingId, int32_t shotIndex,
																   const std::string& clientName)
{
	return shotFolder / k_avatarsFolderName
		   / (AvatarTrack::sanitizeClientName(clientName) + "_" + AvatarTrack::sanitizeClientName(recordingId) + "_"
			  + std::to_string(shotIndex) + ".mkavtrk");
}

std::filesystem::path RecordingRequestHandler::makeAvatarModelPath(const std::filesystem::path& sharedFolder,
																   const std::string& modelSha256)
{
	return sharedFolder / k_avatarsFolderName / (modelSha256 + ".vrm");
}

// -- Recording Events -----
std::string RecordingRequestHandler::makeRecordingStartedEventJson(const std::string& recordingId)
{
	MikanRecordingStartedEvent startedEvent;
	startedEvent.recording_id= recordingId.c_str();

	return mikanEventToJsonRpc(startedEvent);
}

std::string RecordingRequestHandler::makeRecordingStoppedEventJson(const std::string& recordingId)
{
	MikanRecordingStoppedEvent stoppedEvent;
	stoppedEvent.recording_id= recordingId.c_str();

	return mikanEventToJsonRpc(stoppedEvent);
}

std::string RecordingRequestHandler::makeShotStartedEventJson(const TakeRecordingShotInfo& shot)
{
	MikanRecordingShotStartedEvent shotEvent;
	shotEvent.recording_id= shot.recordingId.c_str();
	shotEvent.shot_index= shot.shotIndex;
	shotEvent.scene_id= shot.sceneId;
	shotEvent.camera_id= shot.cameraId;
	shotEvent.frame_rate= shot.frameRate;

	return mikanEventToJsonRpc(shotEvent);
}

std::string RecordingRequestHandler::makeShotStoppedEventJson(const std::string& recordingId, int32_t shotIndex)
{
	MikanRecordingShotStoppedEvent shotEvent;
	shotEvent.recording_id= recordingId.c_str();
	shotEvent.shot_index= shotIndex;

	return mikanEventToJsonRpc(shotEvent);
}

std::string RecordingRequestHandler::makeSceneChangedEventJson(MikanSceneID sceneId, const std::string& sceneName,
															   MikanCameraID cameraId)
{
	MikanSceneChangedEvent sceneEvent;
	sceneEvent.scene_id= sceneId;
	sceneEvent.scene_name= sceneName.c_str();
	sceneEvent.camera_id= cameraId;

	return mikanEventToJsonRpc(sceneEvent);
}

void RecordingRequestHandler::publishRecordingStartedEvent(const std::string& recordingId)
{
	m_owner->publishMikanJsonEvent(makeRecordingStartedEventJson(recordingId));
}

void RecordingRequestHandler::publishRecordingStoppedEvent(const std::string& recordingId)
{
	m_owner->publishMikanJsonEvent(makeRecordingStoppedEventJson(recordingId));
}

void RecordingRequestHandler::publishShotStartedEvent(const TakeRecordingShotInfo& shot)
{
	m_owner->publishMikanJsonEvent(makeShotStartedEventJson(shot));
}

void RecordingRequestHandler::publishShotStoppedEvent(const std::string& recordingId, int32_t shotIndex)
{
	m_owner->publishMikanJsonEvent(makeShotStoppedEventJson(recordingId, shotIndex));
}

void RecordingRequestHandler::publishSceneChangedEvent(MikanSceneID sceneId, const std::string& sceneName,
													   MikanCameraID cameraId)
{
	m_owner->publishMikanJsonEvent(makeSceneChangedEventJson(sceneId, sceneName, cameraId));
}

// -- Upload Lookup -----
void RecordingRequestHandler::lookupRecording(const std::string& recordingId, int32_t shotIndex,
											  const std::string& clientName, RecordingUploadLookup& outLookup) const
{
	outLookup= RecordingUploadLookup();

	ProjectManagerPtr projectManager= m_owner->getOwnerWindow() != nullptr ? m_owner->getProjectManager() : nullptr;
	outLookup.bProjectLoaded= projectManager && projectManager->hasLoadedProject();
	if (!outLookup.bProjectLoaded)
		return;

	outLookup.projectDir= PathUtils::getProjectDirectory();

	// The registry is the authority on where a recording's uploads go
	TakeRecorderOutputSystemPtr takeRecorderSystem= projectManager->getSystemOfType<TakeRecorderOutputSystem>();
	if (takeRecorderSystem && takeRecorderSystem->findSharedFolder(recordingId, outLookup.sharedFolder))
	{
		outLookup.bRecordingFound= true;

		TakeRecordingShotInfo shot;
		if (shotIndex >= 0 && takeRecorderSystem->findShot(recordingId, shotIndex, shot))
		{
			outLookup.bShotFound= true;
			outLookup.shotFolder= shot.shotFolder;
		}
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

void RecordingRequestHandler::onUploadPlaced(const RecordingUploadPlacement& placement) const
{
	ProjectManagerPtr projectManager= m_owner->getOwnerWindow() != nullptr ? m_owner->getProjectManager() : nullptr;
	TakeRecorderOutputSystemPtr takeRecorderSystem=
		projectManager ? projectManager->getSystemOfType<TakeRecorderOutputSystem>() : nullptr;
	if (!takeRecorderSystem)
		return;

	if (placement.bModel)
	{
		if (takeRecorderSystem->OnAvatarModelUploaded)
		{
			takeRecorderSystem->OnAvatarModelUploaded(placement.recordingId, placement.modelSha256,
													  placement.storedPath);
		}
	}
	else
	{
		TakeRecordingShotInfo shot;
		if (takeRecorderSystem->findShot(placement.recordingId, placement.shotIndex, shot)
			&& takeRecorderSystem->OnAvatarTrackUploaded)
		{
			takeRecorderSystem->OnAvatarTrackUploaded(shot, placement.clientName, placement.storedPath);
		}
	}
}
