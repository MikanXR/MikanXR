#pragma once

#include "IRemoteClientHost.h"
#include "RemoteClientMessageTransport.h"
#include "RemoteVideoTextureReceiver.h"

#include <set>
#include <string>
#include <vector>

/// Remote clients: clients on other machines that reach the editor through the
/// MikanRemoteClient plugin rather than the websocket and a shared texture.
///
/// The service owns the plugin's host and the invitations opened on it. Each frame it
/// polls the host and feeds the message transport, which raises a connection for every
/// connected invitation to the same request handlers a websocket client reaches.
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

	bool isAvailable(std::string& outReason);
	/// True, with the reason, once the service is known to be unavailable. Never loads the
	/// plugin, so it is false while the plugin may still load.
	bool isKnownUnavailable(std::string& outReason) const;

	/// Opens an invitation on the relay the app settings name. The invalid id, with
	/// outError set, on failure.
	RemoteClientInvitationId openInvitation(bool bForceRelay, std::string& outError);
	bool acceptClient(RemoteClientInvitationId invitationId, std::string& outError);
	bool rejectClient(RemoteClientInvitationId invitationId, const std::string& reason, std::string& outError);
	/// Ends the invitation and its client's connection, and forgets it
	bool closeInvitation(RemoteClientInvitationId invitationId, std::string& outError);

	/// The invitations opened and not yet closed, ended ones included, oldest first
	const std::vector<RemoteClientInvitationId>& getInvitationIds() const { return m_invitationIds; }
	bool getStatus(RemoteClientInvitationId invitationId, RemoteClientStatus& outStatus) const;
	/// True while a client waits on this invitation for a person's answer. False for a client
	/// the service turned away itself, whose ended state has yet to arrive from the host.
	bool isClientAwaitingAnswer(RemoteClientInvitationId invitationId) const;

private:
	// The host, loading the plugin if this is its first use. Empty when unavailable.
	IRemoteClientHostPtr getHost(std::string& outReason);
	bool isOpenInvitation(RemoteClientInvitationId invitationId) const;
	bool checkOpenInvitation(RemoteClientInvitationId invitationId, std::string& outError);
	// Raises or ends the invitation's connection to match its status
	void updateConnection(const IRemoteClientHostPtr& host, RemoteClientInvitationId invitationId);
	// Turns away a client that waits under a name another invitation's client already holds.
	// A client's name becomes its client id, which the editor's client sources are keyed by.
	void rejectClientIfNameInUse(const IRemoteClientHostPtr& host, RemoteClientInvitationId invitationId,
								 const RemoteClientStatus& status);

	// ---- Automation surface ----
	bool handleRemoteCommand(const std::vector<std::string>& args, std::vector<std::string>& outLines,
							 std::string& outError);

	RemoteClientHostHolderPtr m_hostHolder;
	RemoteClientMessageTransportPtr m_transport;
	class IRemoteClientModule* m_module= nullptr;

	// Whether this service gets its host from the plugin, until its one attempt to load it
	bool m_bLoadsModule= false;
	// Whether the plugin may be loaded now: from startup until that attempt
	bool m_bCanLoadModule= false;
	std::string m_unavailableReason;

	std::vector<RemoteClientInvitationId> m_invitationIds;
	// The invitations whose waiting client the service turned away, until each is closed
	std::set<RemoteClientInvitationId> m_refusedInvitationIds;
};
