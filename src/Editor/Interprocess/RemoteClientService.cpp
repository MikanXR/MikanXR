// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "RemoteClientService.h"
#include "App.h"
#include "AppSettingsConfig.h"
#include "AutomationServer.h"
#include "Logger.h"
#include "MikanModuleManager.h"
#include "MikanServer.h"
#include "StringUtils.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <algorithm>
#include <functional>

namespace
{
const char* k_remoteClientModuleName= "MikanRemoteClient";

// What the client sees this editor called
std::string getEditorHostName()
{
#ifdef _WIN32
	WCHAR buffer[256];
	DWORD size= ARRAYSIZE(buffer);
	if (GetComputerNameExW(ComputerNameDnsHostname, buffer, &size))
	{
		return StringUtils::convertWStringToUTF8String(std::wstring(buffer, size));
	}
#endif

	return "MikanXR";
}

// The geometry the HTTP route serves, read here on the main thread with no hop
eModelGeometryQueryResult resolveServerGeometry(eModelGeometryKind kind, int32_t componentId,
												ModelGeometryPayload& outPayload)
{
	MikanServer* mikanServer= MikanServer::getInstance();
	ModelGeometryRequestHandler* geometryHandler=
		mikanServer != nullptr ? mikanServer->getModelGeometryRequestHandler() : nullptr;

	return geometryHandler != nullptr ? geometryHandler->resolveNow(kind, componentId, outPayload)
									  : eModelGeometryQueryResult::unavailable;
}

} // namespace

// ---- RemoteClientService ---------------------------------------------------

RemoteClientService::RemoteClientService()
	: m_hostHolder(std::make_shared<RemoteClientHostHolder>())
	, m_transport(std::make_shared<RemoteClientMessageTransport>(m_hostHolder))
	, m_bLoadsModule(true)
	, m_unavailableReason("remote clients have not started")
{
}

RemoteClientService::RemoteClientService(IRemoteClientHostPtr host)
	: m_hostHolder(std::make_shared<RemoteClientHostHolder>())
	, m_transport(std::make_shared<RemoteClientMessageTransport>(m_hostHolder))
{
	m_hostHolder->host= host;
	if (host == nullptr)
	{
		m_unavailableReason= "no remote client host was given";
	}
}

RemoteClientService::~RemoteClientService() { shutdown(); }

void RemoteClientService::startup() { m_bCanLoadModule= m_bLoadsModule; }

void RemoteClientService::update()
{
	IRemoteClientHostPtr host= m_hostHolder->host;
	if (host == nullptr)
	{
		return;
	}

	std::vector<RemoteClientEvent> events;
	host->pollEvents(events);

	for (const RemoteClientEvent& event : events)
	{
		if (!isOpenInvitation(event.invitationId))
		{
			continue;
		}

		switch (event.type)
		{
		case eRemoteClientEventType::statusChanged:
			updateConnection(host, event.invitationId);
			break;
		case eRemoteClientEventType::messageReceived:
			// Only a Mikan client has anything to say to the request handlers
			if (isClientInvitation(event.invitationId))
			{
				m_transport->onMessageReceived(event.invitationId, event.message);
			}
			break;
		case eRemoteClientEventType::fileRequested:
			answerFileRequest(host, event);
			break;
		}
	}
}

void RemoteClientService::shutdown()
{
	// Closed while the host is still here to close them on
	while (!m_invitationIds.empty())
	{
		std::string error;
		closeInvitation(m_invitationIds.front(), error);
	}

	// No host may outlive the plugin its code lives in
	m_hostHolder->host.reset();

	if (m_module != nullptr)
	{
		getMikanModuleManager()->disposeModule(m_module);
		m_module= nullptr;
	}

	m_bLoadsModule= false;
	m_bCanLoadModule= false;
	m_unavailableReason= "remote clients have shut down";
}

IRemoteClientHostPtr RemoteClientService::getHost(std::string& outReason)
{
	if (m_hostHolder->host == nullptr && m_bCanLoadModule)
	{
		// One attempt: a plugin that failed to load is not retried
		m_bCanLoadModule= false;
		m_bLoadsModule= false;

#ifdef MIKAN_REMOTE_CLIENT_ENABLED
		IMikanModuleManager* moduleManager= getMikanModuleManager();
		m_module= moduleManager != nullptr ? moduleManager->getModule<IRemoteClientModule>(k_remoteClientModuleName)
										   : nullptr;
		if (m_module == nullptr)
		{
			m_unavailableReason= "the MikanRemoteClient plugin failed to load";
		}
		else
		{
			m_hostHolder->host= m_module->createRemoteClientHost();
			if (m_hostHolder->host == nullptr)
			{
				m_unavailableReason= "the MikanRemoteClient plugin made no host";
				moduleManager->disposeModule(m_module);
				m_module= nullptr;
			}
		}
#else
		m_unavailableReason= "this build does not include the MikanRemoteClient plugin";
#endif

		if (m_hostHolder->host == nullptr)
		{
			MIKAN_LOG_WARNING("RemoteClientService") << "Remote clients are unavailable: " << m_unavailableReason;
		}
	}

	if (m_hostHolder->host == nullptr)
	{
		outReason= m_unavailableReason;
	}

	return m_hostHolder->host;
}

bool RemoteClientService::isAvailable(std::string& outReason) { return getHost(outReason) != nullptr; }

bool RemoteClientService::isKnownUnavailable(std::string& outReason) const
{
	if (m_hostHolder->host != nullptr || m_bCanLoadModule)
	{
		return false;
	}

	outReason= m_unavailableReason;
	return true;
}

RemoteClientInvitationId RemoteClientService::openInvitation(const RemoteClientInvitationRequest& request,
															 std::string& outError)
{
	IRemoteClientHostPtr host= getHost(outError);
	if (host == nullptr)
	{
		return k_invalidRemoteClientInvitationId;
	}

	RemoteClientSettings settings;
	settings.streamLayout= request.kind == eRemoteClientInvitationKind::client ? eRemoteClientStreamLayout::client
																			   : eRemoteClientStreamLayout::picture;
	settings.bForceRelay= request.bForceRelay;
	settings.maxBitrateKbps= request.maxBitrateKbps;
	settings.hostName= getEditorHostName();
	settings.holdSecret= request.holdSecret;
	settings.heldCode= request.heldCode;

	App* app= App::getInstance();
	AppSettingsConfigPtr appSettings= app != nullptr ? app->getAppSettings() : AppSettingsConfigPtr();
	if (appSettings != nullptr)
	{
		settings.relayUrl= appSettings->getRemoteClientRelayUrl();
	}

	const RemoteClientInvitationId invitationId= host->openInvitation(settings);
	if (invitationId == k_invalidRemoteClientInvitationId)
	{
		outError= "the host opened no invitation";
		return k_invalidRemoteClientInvitationId;
	}

	m_invitationIds.push_back(invitationId);
	m_invitationKinds[invitationId]= request.kind;
	return invitationId;
}

bool RemoteClientService::acceptClient(RemoteClientInvitationId invitationId, std::string& outError)
{
	if (!checkOpenInvitation(invitationId, outError))
	{
		return false;
	}

	m_hostHolder->host->acceptClient(invitationId);
	return true;
}

bool RemoteClientService::rejectClient(RemoteClientInvitationId invitationId, const std::string& reason,
									   std::string& outError)
{
	if (!checkOpenInvitation(invitationId, outError))
	{
		return false;
	}

	m_hostHolder->host->rejectClient(invitationId, reason);
	return true;
}

bool RemoteClientService::closeInvitation(RemoteClientInvitationId invitationId, std::string& outError)
{
	if (!checkOpenInvitation(invitationId, outError))
	{
		return false;
	}

	m_transport->onInvitationDisconnected(invitationId, "the editor closed the invitation");
	m_hostHolder->host->closeInvitation(invitationId);
	m_invitationIds.erase(std::remove(m_invitationIds.begin(), m_invitationIds.end(), invitationId),
						  m_invitationIds.end());
	m_invitationKinds.erase(invitationId);
	m_refusedInvitationIds.erase(invitationId);
	return true;
}

bool RemoteClientService::getStatus(RemoteClientInvitationId invitationId, RemoteClientStatus& outStatus) const
{
	return isOpenInvitation(invitationId) && m_hostHolder->host != nullptr
		   && m_hostHolder->host->getStatus(invitationId, outStatus);
}

std::string RemoteClientService::getConnectedClientId(RemoteClientInvitationId invitationId) const
{
	return isOpenInvitation(invitationId) ? m_transport->getConnectedClientId(invitationId) : std::string();
}

bool RemoteClientService::takeNewestPicture(RemoteClientInvitationId invitationId, bool bHasLastFrameIndex,
											uint32_t lastFrameIndex, RemoteClientPicture& outPicture)
{
	return isOpenInvitation(invitationId) && m_hostHolder->host != nullptr
		   && m_hostHolder->host->takeNewestPicture(invitationId, bHasLastFrameIndex, lastFrameIndex, outPicture);
}

const char* RemoteClientService::getStateName(eRemoteClientState state)
{
	switch (state)
	{
	case eRemoteClientState::opening:
		return "opening";
	case eRemoteClientState::waitingForClient:
		return "waitingForClient";
	case eRemoteClientState::clientWaiting:
		return "clientWaiting";
	case eRemoteClientState::connecting:
		return "connecting";
	case eRemoteClientState::connected:
		return "connected";
	case eRemoteClientState::ended:
		return "ended";
	}

	return "unknown";
}

bool RemoteClientService::isClientInvitation(RemoteClientInvitationId invitationId) const
{
	auto it= m_invitationKinds.find(invitationId);
	return it != m_invitationKinds.end() && it->second == eRemoteClientInvitationKind::client;
}

bool RemoteClientService::isOpenInvitation(RemoteClientInvitationId invitationId) const
{
	return std::find(m_invitationIds.begin(), m_invitationIds.end(), invitationId) != m_invitationIds.end();
}

bool RemoteClientService::checkOpenInvitation(RemoteClientInvitationId invitationId, std::string& outError)
{
	if (getHost(outError) == nullptr)
	{
		return false;
	}

	if (!isOpenInvitation(invitationId))
	{
		outError= "no invitation " + std::to_string(invitationId);
		return false;
	}

	return true;
}

void RemoteClientService::updateConnection(const IRemoteClientHostPtr& host, RemoteClientInvitationId invitationId)
{
	// A picture invitation has no client connection, and its client holds no client id
	// for a name to collide on
	if (!isClientInvitation(invitationId))
	{
		return;
	}

	RemoteClientStatus status;
	const bool bHasStatus= host->getStatus(invitationId, status);
	const bool bIsConnected= bHasStatus && status.state == eRemoteClientState::connected;

	if (bHasStatus && status.state == eRemoteClientState::clientWaiting)
	{
		rejectClientIfNameInUse(host, invitationId, status);
	}

	if (bIsConnected && !m_transport->isInvitationConnected(invitationId))
	{
		m_transport->onInvitationConnected(invitationId);
	}
	else if (!bIsConnected && m_transport->isInvitationConnected(invitationId))
	{
		const std::string reason= bHasStatus && !status.endReason.empty() ? status.endReason : "the connection ended";
		m_transport->onInvitationDisconnected(invitationId, reason);
	}
}

void RemoteClientService::rejectClientIfNameInUse(const IRemoteClientHostPtr& host,
												  RemoteClientInvitationId invitationId,
												  const RemoteClientStatus& status)
{
	if (status.clientName.empty() || m_refusedInvitationIds.count(invitationId) != 0)
	{
		return;
	}

	for (RemoteClientInvitationId otherId : m_invitationIds)
	{
		RemoteClientStatus otherStatus;
		if (otherId == invitationId || !isClientInvitation(otherId) || m_refusedInvitationIds.count(otherId) != 0
			|| !host->getStatus(otherId, otherStatus) || otherStatus.clientName != status.clientName)
		{
			continue;
		}

		// The other client got there first, whether it is connected or still waiting
		if (otherStatus.state == eRemoteClientState::clientWaiting
			|| otherStatus.state == eRemoteClientState::connecting
			|| otherStatus.state == eRemoteClientState::connected)
		{
			// Read on the other machine, so it stays untranslated like any other protocol text
			m_refusedInvitationIds.insert(invitationId);
			host->rejectClient(invitationId, "Another client named \"" + status.clientName
												 + "\" is already connected to this editor. Choose another name.");
			return;
		}
	}
}

void RemoteClientService::answerFileRequest(const IRemoteClientHostPtr& host, const RemoteClientEvent& event)
{
	// Read on the other machine, so the reasons stay untranslated like any other protocol text
	std::string reason;
	if (!isClientInvitation(event.invitationId))
	{
		reason= "this invitation serves no files";
	}
	else
	{
		std::shared_ptr<const std::vector<uint8_t>> bytes;
		if (readServedFile(event.filePath, bytes, reason))
		{
			host->sendFile(event.invitationId, event.fileRequestId, *bytes);
			return;
		}
	}

	MIKAN_LOG_INFO("RemoteClientService")
		<< "Refused file " << event.filePath << " to invitation " << event.invitationId << ": " << reason;
	host->refuseFile(event.invitationId, event.fileRequestId, reason);
}

bool RemoteClientService::readServedFile(const std::string& path, std::shared_ptr<const std::vector<uint8_t>>& outBytes,
										 std::string& outReason)
{
	// A client joins a component's geometry_url, query and all, to the path it asks for
	const std::string routePath= path.substr(0, path.find('?'));

	eModelGeometryKind kind;
	int32_t componentId;
	if (!ModelGeometryRequestHandler::parseGeometryPath(routePath, kind, componentId))
	{
		outReason= "no file at " + path;
		return false;
	}

	ModelGeometryPayload payload;
	const eModelGeometryQueryResult result= m_geometryResolver ? m_geometryResolver(kind, componentId, payload)
															   : resolveServerGeometry(kind, componentId, payload);
	switch (result)
	{
	case eModelGeometryQueryResult::found:
		if (payload.glbBytes == nullptr)
		{
			outReason= "no geometry for component " + std::to_string(componentId);
			return false;
		}
		outBytes= payload.glbBytes;
		return true;
	case eModelGeometryQueryResult::notFound:
		outReason= "no loaded model for component " + std::to_string(componentId);
		return false;
	case eModelGeometryQueryResult::buildFailed:
		outReason= "the model's geometry could not be built";
		return false;
	default:
		outReason= "the editor cannot serve geometry now";
		return false;
	}
}

bool RemoteClientService::isClientAwaitingAnswer(RemoteClientInvitationId invitationId) const
{
	RemoteClientStatus status;
	return m_refusedInvitationIds.count(invitationId) == 0 && getStatus(invitationId, status)
		   && status.state == eRemoteClientState::clientWaiting;
}

// ---- Automation surface ----------------------------------------------------

void RemoteClientService::registerAutomationCommands(AutomationServer* automationServer)
{
	using namespace std::placeholders;

	automationServer->registerCommandNamespace("remote", {"remote status"},
											   std::bind(&RemoteClientService::handleRemoteCommand, this, _1, _2, _3));
}

bool RemoteClientService::handleRemoteCommand(const std::vector<std::string>& args, std::vector<std::string>& outLines,
											  std::string& outError)
{
	if (args.empty())
	{
		outError= "usage: remote status";
		return false;
	}

	const std::string& verb= args[0];

	if (verb == "status")
	{
		std::string reason;
		const bool bAvailable= isAvailable(reason);

		App* app= App::getInstance();
		AppSettingsConfigPtr appSettings= app != nullptr ? app->getAppSettings() : AppSettingsConfigPtr();

		outLines.push_back(std::string("available ") + (bAvailable ? "true" : "false"));
		if (!bAvailable)
		{
			outLines.push_back("reason " + reason);
		}
		outLines.push_back("relay "
						   + (appSettings != nullptr ? appSettings->getRemoteClientRelayUrl() : std::string()));
		outLines.push_back("invitations " + std::to_string(m_invitationIds.size()));
		return true;
	}

	outError= "unknown verb '" + verb + "'";
	return false;
}
