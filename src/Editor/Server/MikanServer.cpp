// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

//-- includes -----
#include "App.h"
#include "AppSettingsConfig.h"
#include "ClientFrameTimingLog.h"
#include "CompositorRequestHandler.h"
#include "CompositorStreamRequestHandler.h"
#include "AssetUploadRequestHandler.h"
#include "CameraRequestHandler.h"
#include "FunctionRequestHandler.h"
#include "LightRequestHandler.h"
#include "MarkerRequestHandler.h"
#include "ModelGeometryRequestHandler.h"
#include "JsonDeserializer.h"
#include "JsonSerializer.h"
#include "Logger.h"
#include "MainWindow.h"
#include "MikanAPITypes.h"
#include "MikanClientConnectionState.h"
#include "MikanClientRequests.h"
#include "MikanCoreTypes.h"
#include "MikanCameraRequests.h"
#include "MikanScriptRequests.h"
#include "MikanServer.h"
#include "OpenRpcDocument.h"
#include "PathUtils.h"
#include "ProjectConfig.h"
#include "PropertyRequestHandler.h"
#include "RecordingRequestHandler.h"
#include "RemoteControlManager.h"
#include "ScriptRequestHandler.h"
#include "ServerResponseHelpers.h"
#include "StringUtils.h"
#include "TextureSourceRequestHandler.h"
#include "VideoSourceRequestHandler.h"
#include "Version.h"
#include "WebsocketClientMessageTransport.h"
#include "HttpInterprocessMessageServer.h"
#include "IRtpVideoSender.h"

#include <Refureku/Refureku.h>
#include "MikanProfiler.h"

#include <nlohmann/json.hpp>

#include <algorithm>

using json= nlohmann::json;

#ifdef _MSC_VER
#pragma warning(disable : 4996) // 'This function or variable may be unsafe': strncpy
#endif

using namespace std::placeholders;

// -- MikanServer -----
MikanServer* MikanServer::m_instance= nullptr;

MikanServer::MikanServer()
	: m_messageServer(new InterprocessMessageServerMux())
	, m_httpMessageServer(new HttpInterprocessMessageServer())
	, m_assetUploadRequestHandler(new AssetUploadRequestHandler(this))
	, m_compositorRequestHandler(new CompositorRequestHandler(this))
	, m_compositorStreamRequestHandler(new CompositorStreamRequestHandler(this))
	, m_cameraRequestHandler(new CameraRequestHandler(this))
	, m_functionRequestHandler(new FunctionRequestHandler(this))
	, m_lightRequestHandler(new LightRequestHandler(this))
	, m_propertyRequestHandler(new PropertyRequestHandler(this))
	, m_recordingRequestHandler(new RecordingRequestHandler(this))
	, m_remoteControlManager(new RemoteControlManager(this))
	, m_markerRequestHandler(new MarkerRequestHandler(this))
	, m_modelGeometryRequestHandler(new ModelGeometryRequestHandler(this))
	, m_scriptRequestHandler(new ScriptRequestHandler(this))
	, m_textureSourceRequestHandler(new TextureSourceRequestHandler(this))
	, m_videoSourceRequestHandler(new VideoSourceRequestHandler(this))
	, m_clientFrameTimingLog(new ClientFrameTimingLog())
{
	m_messageServer->addTransport(std::make_shared<WebsocketClientMessageTransport>());

	m_instance= this;
}

MikanServer::~MikanServer()
{
	delete m_clientFrameTimingLog;
	delete m_videoSourceRequestHandler;
	delete m_textureSourceRequestHandler;
	delete m_markerRequestHandler;
	delete m_modelGeometryRequestHandler;
	delete m_scriptRequestHandler;
	delete m_remoteControlManager;
	delete m_recordingRequestHandler;
	delete m_propertyRequestHandler;
	delete m_lightRequestHandler;
	delete m_functionRequestHandler;
	delete m_cameraRequestHandler;
	delete m_assetUploadRequestHandler;
	delete m_compositorRequestHandler;
	delete m_compositorStreamRequestHandler;
	delete m_httpMessageServer;
	delete m_messageServer;
	m_instance= nullptr;
}

// -- ClientMikanAPI System -----
bool MikanServer::startup(MainWindow* mainWindow)
{
	MIKAN_PROFILE_FUNCTION();

	m_ownerWindow= mainWindow;

	AppSettingsConfigPtr appSettings= App::getInstance()->getAppSettings();
	if (!m_messageServer->initialize(appSettings->getHttpServerAllowRemote()))
	{
		MIKAN_LOG_ERROR("MikanServer::startup()") << "Failed to initialize interprocess message server";
		return false;
	}

	// The HTTP trigger server is a secondary, best-effort feature (e.g. for Stream Deck style
	// integrations) - failing to bind its port shouldn't prevent the primary websocket RPC server
	// (and the rest of the app) from starting up.
	{
		const int httpPort= appSettings->getHttpServerPort();
		if (!m_httpMessageServer->initialize(httpPort, appSettings->getHttpServerAllowRemote()))
		{
			MIKAN_LOG_WARNING("MikanServer::startup()")
				<< "Failed to initialize HTTP interprocess message server on port " << httpPort;
		}
	}

	if (!m_compositorStreamRequestHandler->startup(mainWindow))
	{
		MIKAN_LOG_ERROR("MikanServer::startup()") << "Failed to bind compositor stream request handler";
		return false;
	}

	if (!m_assetUploadRequestHandler->startup(mainWindow))
	{
		MIKAN_LOG_ERROR("MikanServer::startup()") << "Failed to bind asset upload request handler";
		return false;
	}

	if (!m_recordingRequestHandler->startup(mainWindow))
	{
		MIKAN_LOG_ERROR("MikanServer::startup()") << "Failed to bind recording request handler";
		return false;
	}

	if (!m_cameraRequestHandler->startup(mainWindow))
	{
		MIKAN_LOG_ERROR("MikanServer::startup()") << "Failed to bind camera request handlers";
		return false;
	}

	if (!m_compositorRequestHandler->startup(mainWindow))
	{
		MIKAN_LOG_ERROR("MikanServer::startup()") << "Failed to bind compositor request handlers";
		return false;
	}

	if (!m_functionRequestHandler->startup(mainWindow))
	{
		MIKAN_LOG_ERROR("MikanServer::startup()") << "Failed to bind function request handlers";
		return false;
	}

	if (!m_lightRequestHandler->startup(mainWindow))
	{
		MIKAN_LOG_ERROR("MikanServer::startup()") << "Failed to bind light request handlers";
		return false;
	}

	if (!m_propertyRequestHandler->startup(mainWindow))
	{
		MIKAN_LOG_ERROR("MikanServer::startup()") << "Failed to bind property request handlers";
		return false;
	}

	if (!m_scriptRequestHandler->startup(mainWindow))
	{
		MIKAN_LOG_ERROR("MikanServer::startup()") << "Failed to bind script request handlers";
		return false;
	}

	if (!m_markerRequestHandler->startup(mainWindow))
	{
		MIKAN_LOG_ERROR("MikanServer::startup()") << "Failed to bind marker request handlers";
		return false;
	}

	if (!m_modelGeometryRequestHandler->startup(mainWindow))
	{
		MIKAN_LOG_ERROR("MikanServer::startup()") << "Failed to bind model geometry request handler";
		return false;
	}

	if (!m_remoteControlManager->startup(mainWindow))
	{
		MIKAN_LOG_ERROR("MikanServer::startup()") << "Failed to bind remote control request handlers";
		return false;
	}

	if (!m_textureSourceRequestHandler->startup(mainWindow))
	{
		MIKAN_LOG_ERROR("MikanServer::startup()") << "Failed to bind texture source request handlers";
		return false;
	}

	if (!m_videoSourceRequestHandler->startup(mainWindow))
	{
		MIKAN_LOG_ERROR("MikanServer::startup()") << "Failed to bind video source request handlers";
		return false;
	}

	// Websocket Event Handlers
	m_messageServer->setSocketEventHandler(WEBSOCKET_CONNECT_EVENT,
										   std::bind(&MikanServer::onClientConnectedHandler, this, _1));
	m_messageServer->setSocketEventHandler(WEBSOCKET_DISCONNECT_EVENT,
										   std::bind(&MikanServer::onClientDisconnectedHandler, this, _1));
	m_messageServer->setSocketEventHandler(WEBSOCKET_ERROR_EVENT,
										   std::bind(&MikanServer::onClientErrorHandler, this, _1));

	// Client Init/Dispose Requests
	m_messageServer->setRequestHandler(InitClientRequest::staticGetArchetype().getName(),
									   std::bind(&MikanServer::initClientHandler, this, _1, _2));
	m_messageServer->setRequestHandler(DisposeClientRequest::staticGetArchetype().getName(),
									   std::bind(&MikanServer::disposeClientHandler, this, _1, _2));

	// Discovery describes every method registered above, which is fixed from here on, so the
	// document is built once for both the rpc.discover method and the HTTP route
	m_messageServer->setRequestHandler(OpenRpcDocument::k_discoverMethod,
									   [this](const ClientRequest& request, ClientResponse& response)
									   { writeJsonResultResponse(request.requestId, m_openRpcDocument, response); });
	m_openRpcDocument= OpenRpcDocument::buildDocument(m_messageServer->getRequestHandlerNames());
	if (!OpenRpcDocument::registerRoute(m_httpMessageServer, m_openRpcDocument.dump()))
	{
		MIKAN_LOG_WARNING("MikanServer::startup()") << "Failed to register the OpenRPC document route";
	}

	return true;
}

void MikanServer::update()
{
	MIKAN_PROFILE_FUNCTION();

	// A transport that delivers a frame's buffers after its publish request finishes that
	// frame here. Before the tick's requests, since the next frame's publish replaces a
	// frame still waiting, and both can be due in one tick.
	m_cameraRequestHandler->readPendingRenderTargets();

	// Process incoming function calls from clients
	{
		MIKAN_PROFILE_SCOPE("processRemoteFunctionCalls");

		m_messageServer->processSocketEvents();
		m_messageServer->processRequests();
		m_httpMessageServer->processRequests();
	}
}

void MikanServer::shutdown()
{
	// A recording still open when the editor closes is kept beside the editor's log
	if (m_clientFrameTimingLog->hasUnwrittenRecording())
	{
		std::filesystem::path csvPath;
		size_t rowCount= 0;
		std::string error;
		if (m_clientFrameTimingLog->stopAndWrite(PathUtils::getProjectsRootDirectory() / "ClientFrameTiming.csv",
												 csvPath, rowCount, error))
		{
			MIKAN_LOG_INFO("MikanServer::shutdown()")
				<< "Wrote " << rowCount << " client frame timing rows to " << csvPath.string();
		}
		else
		{
			MIKAN_LOG_WARNING("MikanServer::shutdown()") << "Client frame timing rows not written: " << error;
		}
	}

	m_clientConnections.clear();
	m_messageServer->dispose();
	m_httpMessageServer->dispose();
	m_httpMessageServer->removeBackgroundRouteHandler(OpenRpcDocument::k_routePath);

	m_assetUploadRequestHandler->shutdown();
	m_recordingRequestHandler->shutdown();
	m_compositorRequestHandler->shutdown();
	m_compositorStreamRequestHandler->shutdown();
	m_cameraRequestHandler->shutdown();
	m_functionRequestHandler->shutdown();
	m_lightRequestHandler->shutdown();
	m_propertyRequestHandler->shutdown();
	m_scriptRequestHandler->shutdown();
	m_markerRequestHandler->shutdown();
	m_modelGeometryRequestHandler->shutdown();
	m_remoteControlManager->shutdown();
	m_textureSourceRequestHandler->shutdown();
	m_videoSourceRequestHandler->shutdown();

	m_ownerWindow= nullptr;
}

void MikanServer::restartMessageServers()
{
	AppSettingsConfigPtr appSettings= App::getInstance()->getAppSettings();
	const bool bAllowRemote= appSettings->getHttpServerAllowRemote();
	const int port= appSettings->getHttpServerPort();

	m_httpMessageServer->dispose();
	if (!m_httpMessageServer->initialize(port, bAllowRemote))
	{
		MIKAN_LOG_WARNING("MikanServer::restartMessageServers") << "Failed to restart HTTP server on port " << port;
	}

	// The websocket server follows the same setting. Restarting it drops every client,
	// which reconnect as after an editor restart, so it only happens when the scope changed.
	if (m_messageServer->getIsAllowRemote() != bAllowRemote)
	{
		m_messageServer->dispose();
		if (!m_messageServer->initialize(bAllowRemote))
		{
			MIKAN_LOG_WARNING("MikanServer::restartMessageServers") << "Failed to restart the websocket server";
		}
	}
}

ProjectManagerPtr MikanServer::getProjectManager() const { return m_ownerWindow->getProjectManager(); }

// Fetched live rather than cached: loading a project replaces the ProjectConfig instance
ProjectConfigPtr MikanServer::getProjectConfig() const
{
	return m_ownerWindow != nullptr ? getProjectManager()->getProjectConfig() : nullptr;
}

void MikanServer::publishMikanJsonEvent(const std::string& mikanJsonEvent)
{
	for (auto& connection_it : m_clientConnections)
	{
		connection_it.second->publishMikanJsonEvent(mikanJsonEvent);
	}
}

bool MikanServer::isVideoSourceAlignmentWatched(MikanVideoSourceID videoSourceId) const
{
	for (const auto& connection_it : m_clientConnections)
	{
		if (connection_it.second->hasAlignmentWatch(videoSourceId))
			return true;
	}

	return false;
}

void MikanServer::collectReturnFeedDestinations(MikanCompositorID compositorId, bool bPublishesOutput,
												std::vector<RtpDestination>& outDestinations) const
{
	outDestinations.clear();

	for (const auto& connection_it : m_clientConnections)
	{
		for (const auto& feed_it : connection_it.second->getReturnFeeds())
		{
			const bool bWanted=
				feed_it.first == compositorId || (bPublishesOutput && feed_it.first == INVALID_MIKAN_ID);
			if (bWanted
				&& std::find(outDestinations.begin(), outDestinations.end(), feed_it.second) == outDestinations.end())
			{
				outDestinations.push_back(feed_it.second);
			}
		}
	}
}

// RPC Callbacks
MikanClientConnectionStatePtr MikanServer::getConnectedClientState(const std::string& connectionId) const
{
	auto connection_it= m_clientConnections.find(connectionId);
	if (connection_it != m_clientConnections.end())
	{
		return connection_it->second;
	}

	return MikanClientConnectionStatePtr();
}

void MikanServer::getConnectedClientStateList(std::vector<MikanClientConnectionStateConstPtr>& outClientList) const
{
	outClientList.clear();
	for (auto& connection_it : m_clientConnections)
	{
		outClientList.push_back(connection_it.second);
	}
}

// Connection State Management
MikanClientConnectionStatePtr MikanServer::allocateClientConnectionState(const std::string& connectionId)
{
	MikanClientConnectionStatePtr clientState;

	auto connection_it= m_clientConnections.find(connectionId);
	if (connection_it != m_clientConnections.end())
	{
		// Client already exists
		clientState= connection_it->second;
	}
	else
	{
		// Create a new client state
		clientState= std::make_shared<MikanClientConnectionState>(this, connectionId);

		m_clientConnections.insert({connectionId, clientState});
	}

	return clientState;
}

void MikanServer::disposeClientConnectionState(const std::string& connectionId)
{
	auto connection_it= m_clientConnections.find(connectionId);
	if (connection_it != m_clientConnections.end())
	{
		const std::string& clientId= connection_it->first;
		MikanClientConnectionStatePtr connectionState= connection_it->second;

		// Make sure the client info is disposed before removing the client connection
		// (Client may have already done this)
		disposeClientInfo(connectionState);

		// Finally, remove the client connection from the connection list
		// (which will delete the client state)
		m_clientConnections.erase(connection_it);
	}
}

void MikanServer::initClientInfo(MikanClientConnectionStatePtr connectionState, const MikanClientInfo& clientInfo)
{
	const std::string clientId= clientInfo.clientId.getUtf8Value();

	// Fill in the client info and allocate render target read accessor
	// After this point, the connection can allocate render target textures
	connectionState->setMikanClientInfo(clientInfo);

	// Tell any listeners that the given client ID has initialized new client info
	if (OnClientInitialized)
	{
		OnClientInitialized(clientId, clientInfo);
	}
}

bool MikanServer::disposeClientInfo(MikanClientConnectionStatePtr connectionState)
{
	if (connectionState->isClientInfoValid())
	{
		const std::string& clientId= connectionState->getClientId();

		// Make sure all render target textures are freed before disposing the client info
		// (Client may have already done this)
		connectionState->getRenderTargetClientState()->disposeAllRenderTargetAccessors();

		// Tell any listeners that the given client ID has initialized is clearing its client info
		if (OnClientDisposed)
		{
			OnClientDisposed(clientId);
		}

		// Dispose any render target textures and reset the client info to defaults
		connectionState->clearMikanClientInfo();
		return true;
	}

	return false;
}

// Websocket Event Handlers
void MikanServer::onClientConnectedHandler(const ClientSocketEvent& event)
{
	MIKAN_LOG_INFO("onClientConnected") << "connectionId: " << event.connectionId
										<< ", protocol: " << event.eventArgs[0];

	// Determine if the client is compatible with the server by checking the protocol
	// versions it offered, any one of which may be new enough
	bool bIsClientCompatible= false;
	std::vector<std::string> protocols= StringUtils::splitString(event.eventArgs[0], ',');
	for (const std::string& offeredProtocol : protocols)
	{
		// The offers are a comma separated list, which may space its entries
		const size_t first= offeredProtocol.find_first_not_of(" \t");
		const size_t last= offeredProtocol.find_last_not_of(" \t");
		const std::string protocol= first != std::string::npos ? offeredProtocol.substr(first, last - first + 1) : "";

		std::string prefix= WEBSOCKET_PROTOCOL_PREFIX;
		if (protocol.rfind(prefix.c_str(), 0) == 0)
		{
			std::string versionString= protocol.substr(prefix.length());

			if (!versionString.empty())
			{
				int clientProtocol= std::atoi(versionString.c_str());

				bIsClientCompatible|= clientProtocol >= MIKAN_MIN_ALLOWED_CLIENT_API_VERSION;
			}
		}
	}

	// An older client, or one that named no protocol such as a browser tool, is still served.
	// The connected event tells it whether it is compatible and leaves the choice to it.
	if (!bIsClientCompatible)
	{
		MIKAN_LOG_WARNING("onClientConnected")
			<< "connectionId: " << event.connectionId << " offered no protocol at or above "
			<< WEBSOCKET_PROTOCOL_PREFIX << MIKAN_MIN_ALLOWED_CLIENT_API_VERSION;
	}

	// Create a new client state for the connection
	MikanClientConnectionStatePtr clientState= allocateClientConnectionState(event.connectionId);

	// Tell the client if they are compatible with the server
	// Up to the client to trigger disconnect in response
	if (clientState)
	{
		MikanConnectedEvent connectedEvent= {};
		connectedEvent.serverVersion.version= MIKAN_SERVER_API_VERSION;
		connectedEvent.minClientVersion.version= MIKAN_MIN_ALLOWED_CLIENT_API_VERSION;
		connectedEvent.isClientCompatible= bIsClientCompatible;
		connectedEvent.httpPort= App::getInstance()->getAppSettings()->getHttpServerPort();

		m_messageServer->sendMessageToClient(event.connectionId, mikanEventToJsonRpc(connectedEvent));
	}
}

void MikanServer::onClientDisconnectedHandler(const ClientSocketEvent& event)
{
	MIKAN_LOG_INFO("onClientDisconnected") << "connectionId: " << event.connectionId << ", code: " << event.eventArgs[0]
										   << ", reason: " << event.eventArgs[1];

	disposeClientConnectionState(event.connectionId);
}

void MikanServer::onClientErrorHandler(const ClientSocketEvent& event)
{
	MIKAN_LOG_ERROR("onClientError") << "connectionId: " << event.connectionId << ", error: " << event.eventArgs[0];
}

// Request Callbacks
void MikanServer::initClientHandler(const ClientRequest& request, ClientResponse& response)
{
	InitClientRequest initClientRequest;
	if (!readTypedRequest(request.utf8RequestString, initClientRequest)
		|| initClientRequest.clientInfo.clientId.isEmpty())
	{
		MIKAN_LOG_ERROR("connectHandler") << "Failed to parse client info";
		writeSimpleJsonResponse(request.requestId, MikanAPIResult::MalformedParameters, response);
		return;
	}

	const std::string& connectionId= request.connectionId;
	const MikanClientInfo& clientInfo= initClientRequest.clientInfo;
	const char* clientId= clientInfo.clientId.getUtf8Value();

	auto connection_it= m_clientConnections.find(connectionId);
	if (connection_it != m_clientConnections.end())
	{
		MikanClientConnectionStatePtr connectionState= connection_it->second;

		// A client id names a client's sources, so two connections cannot hold one
		for (const auto& [otherConnectionId, otherConnectionState] : m_clientConnections)
		{
			if (otherConnectionId != connectionId && otherConnectionState->isClientInfoValid()
				&& strcmp(otherConnectionState->getClientId(), clientId) == 0)
			{
				MIKAN_LOG_ERROR("initClientHandler")
					<< "Client (connectionId: " << connectionId << ", clientId: " << clientId
					<< ") is already connected as connection " << otherConnectionId;
				writeSimpleJsonResponse(request.requestId, MikanAPIResult::AlreadyConnected, response);
				return;
			}
		}

		MIKAN_LOG_INFO("e") << "Client (connectionId: " << connectionId << ", clientId: " << clientId
							<< ") allocated client info";

		initClientInfo(connectionState, clientInfo);

		writeSimpleJsonResponse(request.requestId, MikanAPIResult::Success, response);
	}
	else
	{
		MIKAN_LOG_ERROR("initClientHandler")
			<< "Client (connectionId: " << connectionId << ", clientId: " << clientId << ") has no connection state";
		writeSimpleJsonResponse(request.requestId, MikanAPIResult::UnknownClient, response);
	}
}

void MikanServer::disposeClientHandler(const ClientRequest& request, ClientResponse& response)
{
	const std::string& connectionId= request.connectionId;

	auto connection_it= m_clientConnections.find(connectionId);
	if (connection_it != m_clientConnections.end())
	{
		MikanClientConnectionStatePtr connectionState= connection_it->second;
		RenderTargetClientState* renderTargetClientState= connectionState->getRenderTargetClientState();

		// Tear down any active render target textures before destroying the client info
		renderTargetClientState->disposeAllRenderTargetAccessors();

		if (disposeClientInfo(connectionState))
		{
			const std::string& clientId= connectionState->getClientId();

			MIKAN_LOG_INFO("disposeClientHandler") << "Client (connectionId: " << connectionId
												   << ", clientId: " << clientId << ") deallocated client info";

			writeSimpleJsonResponse(request.requestId, MikanAPIResult::Success, response);
		}
		else
		{
			MIKAN_LOG_ERROR("disposeClientHandler")
				<< "Client (connection id: " << connectionId << ") already deallocated client info";

			writeSimpleJsonResponse(request.requestId, MikanAPIResult::UnknownClient, response);
		}
	}
	else
	{
		MIKAN_LOG_ERROR("disposeClientHandler") << "Client (connection id: " << connectionId << ") not connected";
		writeSimpleJsonResponse(request.requestId, MikanAPIResult::UnknownClient, response);
	}
}