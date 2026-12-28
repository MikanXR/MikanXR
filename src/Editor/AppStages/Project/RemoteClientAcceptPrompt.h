// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "IRemoteClientHost.h"

#include <set>

class AppStage;
class RemoteClientService;

// Asks the person at the editor about each remote client that waits to be accepted, once for
// each invitation, whatever panel is open. The question closes itself when its invitation is
// answered another way or ends.
class RemoteClientAcceptPrompt
{
public:
	explicit RemoteClientAcceptPrompt(AppStage* ownerAppStage);

	// Called every frame the stage is current
	void update();

private:
	RemoteClientService* getRemoteClientService() const;
	void promptForClient(RemoteClientService* service, RemoteClientInvitationId invitationId,
						 const RemoteClientStatus& status);

	AppStage* m_ownerAppStage= nullptr;
	// The invitations whose waiting client has been asked about
	std::set<RemoteClientInvitationId> m_promptedInvitationIds;
};
