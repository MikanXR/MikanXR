// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "ClientMessageTransport.h"
#include "IRemoteClientHost.h"
#include "RemoteVideoTextureReceiver.h"

#include <functional>
#include <set>
#include <string>
#include <vector>

// The connections of remote clients, one per invitation from the moment it is connected until
// it ends or is closed. The remote client service feeds it what the host reports, on the main
// thread ahead of the server's tick. Its connections do not depend on the websocket server, so
// initialize and dispose leave them alone.
class RemoteClientMessageTransport : public IClientMessageTransport
{
public:
	RemoteClientMessageTransport(RemoteClientHostHolderPtr hostHolder);
	virtual ~RemoteClientMessageTransport();

	// remote-<invitation id>
	static std::string makeConnectionId(RemoteClientInvitationId invitationId);
	static bool parseConnectionId(const std::string& connectionId, RemoteClientInvitationId& outInvitationId);

	// Raises the connect event of the invitation's connection
	void onInvitationConnected(RemoteClientInvitationId invitationId);
	// Raises the disconnect event of the invitation's connection, if it is connected, and drops
	// its requests not yet handed out
	void onInvitationDisconnected(RemoteClientInvitationId invitationId, const std::string& reason);
	// Queues one request frame from a connected invitation. Anything else is dropped.
	void onMessageReceived(RemoteClientInvitationId invitationId, const std::string& message);
	bool isInvitationConnected(RemoteClientInvitationId invitationId) const;
	// The client id the invitation's connection gave in its init request, which is what its
	// client sources are filed under. Empty until then. The remote client's display name is
	// the sender's own and is not this id.
	std::string getConnectedClientId(RemoteClientInvitationId invitationId) const;
	// Where a connection's client id is read from, in place of the client server's connection
	// states. For a transport that runs without that server.
	using ClientIdResolver= std::function<std::string(const std::string& connectionId)>;
	void setClientIdResolver(ClientIdResolver resolver) { m_clientIdResolver= std::move(resolver); }

	bool initialize(bool bAllowRemote) override { return true; }
	void dispose() override {}

	void pollSocketEvents(std::vector<ClientSocketEvent>& outEvents) override;
	void pollRequestFrames(std::vector<ClientRequestFrame>& outFrames) override;

	bool ownsConnection(const std::string& connectionId) const override;
	void sendMessageToClient(const std::string& connectionId, const std::string& message) override;
	void sendMessageToAllClients(const std::string& message) override;

	// Only what a remote client needs to join, read the editor's state, and send its pictures
	bool isMethodAllowed(const std::string& connectionId, const std::string& method) const override;

private:
	// Gives each connected invitation's connection state the factory for its color, depth and
	// shadow buffers, and marks it as taking no frame events
	void bindTextureReceiverFactories();
	// Turns frame events on for each connection whose client's end has said it can pair its
	// frames with them, once
	void enableFrameEventsForPairingClients();

	RemoteClientHostHolderPtr m_hostHolder;
	std::set<RemoteClientInvitationId> m_connectedInvitations;
	// The connected invitations whose connections were set to take frame events
	std::set<RemoteClientInvitationId> m_pairingInvitations;
	ClientIdResolver m_clientIdResolver;
	std::vector<ClientSocketEvent> m_pendingSocketEvents;
	std::vector<ClientRequestFrame> m_pendingRequestFrames;
};
using RemoteClientMessageTransportPtr= std::shared_ptr<RemoteClientMessageTransport>;
