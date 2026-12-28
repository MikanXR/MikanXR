// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "RemoteClientMessageTransport.h"
#include "MikanCameraRequests.h"
#include "MikanClientConnectionState.h"
#include "MikanClientRequests.h"
#include "MikanLightRequests.h"
#include "MikanPropertyRequests.h"
#include "MikanRemoteControlRequests.h"
#include "MikanServer.h"
#include "SharedTextureUtility.h"
#include "Version.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <utility>

namespace
{
const std::string k_connectionIdPrefix= "remote-";

// The pace of the frame events sent to a remote client. Its pictures are decoded on the
// processor, which keeps up with 30 a second. So a 30 fps video's frames all pass, with room
// for their timing to wander, and every other frame of a 60 fps video does.
const std::chrono::milliseconds k_frameEventInterval(30);
const std::chrono::milliseconds k_frameEventSlack(16);

// The close code of every remote disconnect, a normal closure. The reason says why.
const std::string k_disconnectCloseCode= "1000";

// Whether the sender name is one the client's accessors name a buffer of the type by, for any camera
bool isClientSenderName(const std::string& senderName, const std::string& clientId, SharedTextureType bufferType)
{
	std::string suffix;
	if (!makeSpoutSenderName(std::string(), -1, bufferType, suffix))
	{
		return false;
	}

	return senderName.size() >= clientId.size() + suffix.size() && senderName.compare(0, clientId.size(), clientId) == 0
		   && senderName.compare(senderName.size() - suffix.size(), suffix.size(), suffix) == 0;
}

// The plane of the client's picture a sender name reads, false for a name that is none of the client's
bool findClientSenderPlane(const std::string& senderName, const std::string& clientId,
						   eRemoteClientPicturePlane& outPlane)
{
	if (isClientSenderName(senderName, clientId, SharedTextureType::COLOR))
	{
		outPlane= eRemoteClientPicturePlane::color;
	}
	else if (isClientSenderName(senderName, clientId, SharedTextureType::DEPTH))
	{
		outPlane= eRemoteClientPicturePlane::depth;
	}
	else if (isClientSenderName(senderName, clientId, SharedTextureType::SHADOW))
	{
		outPlane= eRemoteClientPicturePlane::shadow;
	}
	else
	{
		return false;
	}

	return true;
}

SharedTextureReceiverFactory makeReceiverFactory(RemoteClientHostHolderPtr hostHolder,
												 RemoteClientInvitationId invitationId,
												 std::weak_ptr<MikanClientConnectionState> weakClientState)
{
	// Every receiver of the connection reads one feed, so a frame's color, depth and shadow
	// come from one picture
	RemoteClientPictureFeedPtr feed= std::make_shared<RemoteClientPictureFeed>(hostHolder, invitationId);

	return [feed, weakClientState](const std::string& senderName,
								   SharedColorBufferType bufferType) -> ISharedTextureReceiverPtr
	{
		MikanClientConnectionStatePtr clientState= weakClientState.lock();
		eRemoteClientPicturePlane plane;
		if (clientState == nullptr || !findClientSenderPlane(senderName, clientState->getClientId(), plane))
		{
			return ISharedTextureReceiverPtr();
		}

		return std::make_shared<RemoteVideoTextureReceiver>(feed, plane);
	};
}
} // namespace

//-- RemoteClientMessageTransport -----
RemoteClientMessageTransport::RemoteClientMessageTransport(RemoteClientHostHolderPtr hostHolder)
	: m_hostHolder(std::move(hostHolder))
{
}

RemoteClientMessageTransport::~RemoteClientMessageTransport() {}

std::string RemoteClientMessageTransport::makeConnectionId(RemoteClientInvitationId invitationId)
{
	return k_connectionIdPrefix + std::to_string(invitationId);
}

bool RemoteClientMessageTransport::parseConnectionId(const std::string& connectionId,
													 RemoteClientInvitationId& outInvitationId)
{
	if (connectionId.size() <= k_connectionIdPrefix.size()
		|| connectionId.compare(0, k_connectionIdPrefix.size(), k_connectionIdPrefix) != 0)
	{
		return false;
	}

	const char* idText= connectionId.c_str() + k_connectionIdPrefix.size();
	char* idEnd= nullptr;
	const long invitationId= std::strtol(idText, &idEnd, 10);
	if (idEnd == idText || *idEnd != '\0')
	{
		return false;
	}

	outInvitationId= (RemoteClientInvitationId)invitationId;
	return true;
}

void RemoteClientMessageTransport::onInvitationConnected(RemoteClientInvitationId invitationId)
{
	if (!m_connectedInvitations.insert(invitationId).second)
	{
		return;
	}

	// The protocol a websocket client offers, so the connect handler serves both the same way
	const std::string protocol= WEBSOCKET_PROTOCOL_PREFIX + std::to_string(MIKAN_SERVER_API_VERSION);

	ClientSocketEvent connectEvent= {makeConnectionId(invitationId), WEBSOCKET_CONNECT_EVENT, {protocol}};
	m_pendingSocketEvents.push_back(connectEvent);
}

void RemoteClientMessageTransport::onInvitationDisconnected(RemoteClientInvitationId invitationId,
															const std::string& reason)
{
	if (m_connectedInvitations.erase(invitationId) == 0)
	{
		return;
	}

	m_pairingInvitations.erase(invitationId);

	const std::string connectionId= makeConnectionId(invitationId);

	m_pendingRequestFrames.erase(std::remove_if(m_pendingRequestFrames.begin(), m_pendingRequestFrames.end(),
												[&connectionId](const ClientRequestFrame& frame)
												{ return frame.connectionId == connectionId; }),
								 m_pendingRequestFrames.end());

	ClientSocketEvent disconnectEvent= {connectionId, WEBSOCKET_DISCONNECT_EVENT, {k_disconnectCloseCode, reason}};
	m_pendingSocketEvents.push_back(disconnectEvent);
}

void RemoteClientMessageTransport::onMessageReceived(RemoteClientInvitationId invitationId, const std::string& message)
{
	if (!isInvitationConnected(invitationId))
	{
		return;
	}

	ClientRequestFrame requestFrame= {makeConnectionId(invitationId), message};
	m_pendingRequestFrames.push_back(requestFrame);
}

bool RemoteClientMessageTransport::isInvitationConnected(RemoteClientInvitationId invitationId) const
{
	return m_connectedInvitations.count(invitationId) > 0;
}

std::string RemoteClientMessageTransport::getConnectedClientId(RemoteClientInvitationId invitationId) const
{
	if (!isInvitationConnected(invitationId))
	{
		return std::string();
	}

	if (m_clientIdResolver)
	{
		return m_clientIdResolver(makeConnectionId(invitationId));
	}

	MikanServer* mikanServer= MikanServer::getInstance();
	if (mikanServer == nullptr)
	{
		return std::string();
	}

	MikanClientConnectionStatePtr clientState= mikanServer->getConnectedClientState(makeConnectionId(invitationId));

	return clientState != nullptr && clientState->isClientInfoValid() ? std::string(clientState->getClientId())
																	  : std::string();
}

void RemoteClientMessageTransport::pollSocketEvents(std::vector<ClientSocketEvent>& outEvents)
{
	outEvents.insert(outEvents.end(), m_pendingSocketEvents.begin(), m_pendingSocketEvents.end());
	m_pendingSocketEvents.clear();
}

void RemoteClientMessageTransport::pollRequestFrames(std::vector<ClientRequestFrame>& outFrames)
{
	// The connect handler made each new connection's state earlier in this tick, so its
	// requests find the factory in place
	bindTextureReceiverFactories();
	enableFrameEventsForPairingClients();

	outFrames.insert(outFrames.end(), m_pendingRequestFrames.begin(), m_pendingRequestFrames.end());
	m_pendingRequestFrames.clear();
}

void RemoteClientMessageTransport::bindTextureReceiverFactories()
{
	MikanServer* mikanServer= MikanServer::getInstance();
	if (mikanServer == nullptr)
	{
		return;
	}

	for (RemoteClientInvitationId invitationId : m_connectedInvitations)
	{
		MikanClientConnectionStatePtr clientState= mikanServer->getConnectedClientState(makeConnectionId(invitationId));
		if (clientState != nullptr && !clientState->getTextureReceiverFactory())
		{
			clientState->setTextureReceiverFactory(makeReceiverFactory(m_hostHolder, invitationId, clientState));
			// A remote client renders on its own clock, and hears of its camera's changes instead
			clientState->setTakesFrameEvents(false);
		}
	}
}

void RemoteClientMessageTransport::enableFrameEventsForPairingClients()
{
	MikanServer* mikanServer= MikanServer::getInstance();
	IRemoteClientHostPtr host= m_hostHolder ? m_hostHolder->host : IRemoteClientHostPtr();
	if (mikanServer == nullptr || host == nullptr)
	{
		return;
	}

	for (RemoteClientInvitationId invitationId : m_connectedInvitations)
	{
		RemoteClientStatus status;
		if (m_pairingInvitations.count(invitationId) > 0 || !host->getStatus(invitationId, status)
			|| !status.bCanPairFrames)
		{
			continue;
		}

		MikanClientConnectionStatePtr clientState= mikanServer->getConnectedClientState(makeConnectionId(invitationId));
		if (clientState != nullptr)
		{
			// The client's frames come back under the index of the frame event they answer, so
			// it is sent frame events as a local client is, and its camera's mode decides the rest
			clientState->setFrameEventPace(k_frameEventInterval, k_frameEventSlack);
			clientState->setTakesFrameEvents(true);
			m_pairingInvitations.insert(invitationId);
		}
	}
}

bool RemoteClientMessageTransport::ownsConnection(const std::string& connectionId) const
{
	RemoteClientInvitationId invitationId= k_invalidRemoteClientInvitationId;

	return parseConnectionId(connectionId, invitationId) && isInvitationConnected(invitationId);
}

void RemoteClientMessageTransport::sendMessageToClient(const std::string& connectionId, const std::string& message)
{
	RemoteClientInvitationId invitationId= k_invalidRemoteClientInvitationId;
	IRemoteClientHostPtr host= m_hostHolder ? m_hostHolder->host : IRemoteClientHostPtr();

	// An event that failed to serialize arrives empty
	if (host != nullptr && !message.empty() && parseConnectionId(connectionId, invitationId)
		&& isInvitationConnected(invitationId))
	{
		host->sendMessage(invitationId, message);
	}
}

void RemoteClientMessageTransport::sendMessageToAllClients(const std::string& message)
{
	IRemoteClientHostPtr host= m_hostHolder ? m_hostHolder->host : IRemoteClientHostPtr();
	if (host == nullptr || message.empty())
	{
		return;
	}

	for (RemoteClientInvitationId invitationId : m_connectedInvitations)
	{
		host->sendMessage(invitationId, message);
	}
}

bool RemoteClientMessageTransport::isMethodAllowed(const std::string& connectionId, const std::string& method) const
{
	static const std::set<std::string> k_allowedMethods= {
		InitClientRequest::staticGetArchetype().getName(),
		DisposeClientRequest::staticGetArchetype().getName(),
		GetComponentListRequest::staticGetArchetype().getName(),
		GetCameraProperties::staticGetArchetype().getName(),
		AllocateCameraRenderTargetTextures::staticGetArchetype().getName(),
		PublishCameraRenderTargetTextures::staticGetArchetype().getName(),
		FreeCameraRenderTargetTextures::staticGetArchetype().getName(),
		GetAppStageInfo::staticGetArchetype().getName(),
		ComponentGetValuesRequest::staticGetArchetype().getName(),
		SystemGetValuesRequest::staticGetArchetype().getName(),
		SetPropertyNotifyMode::staticGetArchetype().getName(),
		SetLightDMXDataSubcription::staticGetArchetype().getName(),
	};

	return k_allowedMethods.count(method) > 0;
}
