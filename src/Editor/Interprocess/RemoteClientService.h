// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "IRemoteClientHost.h"
#include "ModelGeometryRequestHandler.h"
#include "RemoteClientMessageTransport.h"
#include "RemoteVideoTextureReceiver.h"

#include <map>
#include <set>
#include <string>
#include <vector>

/// What the client of an invitation is to the editor
enum class eRemoteClientInvitationKind
{
	/// Pictures only. The client is no Mikan client: it raises no client connection, and
	/// whatever it sends on the message channel is dropped.
	picture,
	/// A Mikan client. Once connected it is a client connection that reaches the request
	/// handlers a websocket client reaches.
	client,
};

struct RemoteClientInvitationRequest
{
	eRemoteClientInvitationKind kind= eRemoteClientInvitationKind::picture;
	/// The most the client's video may use
	int maxBitrateKbps= 8000;
	/// Take only a relayed path. For testing the relay.
	bool bForceRelay= false;
	/// The inviter's secret, 64 hexadecimal characters, for a lobby code the relay holds
	/// between one invitation and the next. Empty for a code that is new each time.
	std::string holdSecret;
	/// The code last held for the secret. Empty the first time.
	std::string heldCode;
};

/// Remote clients: senders on other machines that reach the editor through the
/// MikanRemoteClient plugin rather than the websocket and a shared texture.
///
/// The service owns the plugin's host and the invitations opened on it. Each frame it
/// polls the host and feeds the message transport, which raises a connection for every
/// connected invitation of the client kind.
///
/// The plugin is loaded the first time it is needed, so an editor that never invites a
/// remote client never loads it. When the plugin was not built or fails to load, the
/// service stays unavailable, and every operation fails with the reason.
///
/// Every call is made on the main thread.
class RemoteClientService
{
public:
	RemoteClientService();
	/// A service over a host made elsewhere, which never loads the plugin. An empty host
	/// makes a service that is unavailable.
	explicit RemoteClientService(IRemoteClientHostPtr host);
	~RemoteClientService();

	// Non-copyable
	RemoteClientService(const RemoteClientService&)= delete;
	RemoteClientService& operator=(const RemoteClientService&)= delete;

	/// The transport added to the client message server ahead of its startup
	IClientMessageTransportPtr getMessageTransport() const { return m_transport; }

	/// From here the plugin may be loaded on first use
	void startup();
	/// Polls the host and feeds the transport. Called once per frame, before the server's tick.
	void update();
	/// Closes every invitation, lets go of the host, and only then unloads the plugin
	void shutdown();

	/// Register the `remote` namespace
	void registerAutomationCommands(class AutomationServer* automationServer);

	/// Where a client's request for a /geometry/ file is read from. By default the server's
	/// model geometry handler, which serves the same bytes over HTTP.
	void setGeometryResolver(const ModelGeometryRequestHandler::GeometryResolver& resolver)
	{
		m_geometryResolver= resolver;
	}

	bool isAvailable(std::string& outReason);
	/// True, with the reason, once the service is known to be unavailable. Never loads the
	/// plugin, so it is false while the plugin may still load.
	bool isKnownUnavailable(std::string& outReason) const;

	/// Opens an invitation on the relay the app settings name. The invalid id, with
	/// outError set, on failure.
	RemoteClientInvitationId openInvitation(const RemoteClientInvitationRequest& request, std::string& outError);
	bool acceptClient(RemoteClientInvitationId invitationId, std::string& outError);
	bool rejectClient(RemoteClientInvitationId invitationId, const std::string& reason, std::string& outError);
	/// Ends the invitation and its client's connection, and forgets it
	bool closeInvitation(RemoteClientInvitationId invitationId, std::string& outError);

	/// The invitations opened and not yet closed, ended ones included, oldest first
	const std::vector<RemoteClientInvitationId>& getInvitationIds() const { return m_invitationIds; }
	bool getStatus(RemoteClientInvitationId invitationId, RemoteClientStatus& outStatus) const;
	/// The client id of the Mikan client connected through a client invitation, which names its
	/// client sources. Empty until the client has sent its init request.
	std::string getConnectedClientId(RemoteClientInvitationId invitationId) const;
	/// Reads connections' client ids from elsewhere than the client server, which a service that
	/// runs without that server needs
	void setClientIdResolver(RemoteClientMessageTransport::ClientIdResolver resolver)
	{
		m_transport->setClientIdResolver(std::move(resolver));
	}
	/// The newest picture of an open invitation's client, as IRemoteClientHost gives it
	bool takeNewestPicture(RemoteClientInvitationId invitationId, bool bHasLastFrameIndex, uint32_t lastFrameIndex,
						   RemoteClientPicture& outPicture);
	/// The name a state goes by in automation replies and property values
	static const char* getStateName(eRemoteClientState state);
	/// True while a client waits on this invitation for a person's answer. False for a client
	/// the service turned away itself, whose ended state has yet to arrive from the host.
	bool isClientAwaitingAnswer(RemoteClientInvitationId invitationId) const;

private:
	// The host, loading the plugin if this is its first use. Empty when unavailable.
	IRemoteClientHostPtr getHost(std::string& outReason);
	bool isOpenInvitation(RemoteClientInvitationId invitationId) const;
	bool isClientInvitation(RemoteClientInvitationId invitationId) const;
	bool checkOpenInvitation(RemoteClientInvitationId invitationId, std::string& outError);
	// Raises or ends the invitation's connection to match its status
	void updateConnection(const IRemoteClientHostPtr& host, RemoteClientInvitationId invitationId);
	// Turns away a client that waits under a name another invitation's client already holds.
	// A client's name becomes its client id, which the editor's client sources are keyed by.
	void rejectClientIfNameInUse(const IRemoteClientHostPtr& host, RemoteClientInvitationId invitationId,
								 const RemoteClientStatus& status);
	// Sends a client invitation the file it asked for, or refuses it with the reason
	void answerFileRequest(const IRemoteClientHostPtr& host, const RemoteClientEvent& event);
	// The bytes the editor serves at a path, or false with the reason there are none
	bool readServedFile(const std::string& path, std::shared_ptr<const std::vector<uint8_t>>& outBytes,
						std::string& outReason);

	// ---- Automation surface ----
	bool handleRemoteCommand(const std::vector<std::string>& args, std::vector<std::string>& outLines,
							 std::string& outError);

	RemoteClientHostHolderPtr m_hostHolder;
	RemoteClientMessageTransportPtr m_transport;
	class IRemoteClientModule* m_module= nullptr;
	ModelGeometryRequestHandler::GeometryResolver m_geometryResolver;

	// Whether this service gets its host from the plugin, until its one attempt to load it
	bool m_bLoadsModule= false;
	// Whether the plugin may be loaded now: from startup until that attempt
	bool m_bCanLoadModule= false;
	std::string m_unavailableReason;

	std::vector<RemoteClientInvitationId> m_invitationIds;
	std::map<RemoteClientInvitationId, eRemoteClientInvitationKind> m_invitationKinds;
	// The invitations whose waiting client the service turned away, until each is closed
	std::set<RemoteClientInvitationId> m_refusedInvitationIds;
};
