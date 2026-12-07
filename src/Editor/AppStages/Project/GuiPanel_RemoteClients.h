#pragma once

#include "IRemoteClientHost.h"
#include "MkGuiStyle.h"
#include "Shared/GuiPanel.h"

#include <set>
#include <string>

// Remote clients: the relay settings, the invitations opened on the relay, and
// the answer to each client that joins one.
class GuiPanel_RemoteClients : public GuiPanel
{
public:
	GuiPanel_RemoteClients(AppStage* ownerAppStage)
		: GuiPanel(ownerAppStage)
	{
	}

	virtual void onGui() override;
	// Asks once about each client waiting to be accepted. Called every frame,
	// whether or not the panel's window is open.
	void update();

private:
	class RemoteClientService* getRemoteClientService() const;
	void drawSettings();
	void drawInvitations(class RemoteClientService* service);
	// One invitation as a group of name and value rows
	void drawInvitation(class RemoteClientService* service, RemoteClientInvitationId invitationId,
						const RemoteClientStatus& status);
	void promptForClient(class RemoteClientService* service, RemoteClientInvitationId invitationId,
						 const RemoteClientStatus& status);

	MkGuiStyleConstPtr m_guiStyle;
	// Why the last invitation could not be opened, until the next attempt
	std::string m_inviteError;
	// The invitations whose waiting client has been asked about
	std::set<RemoteClientInvitationId> m_promptedInvitationIds;
};
