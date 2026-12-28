// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "RemoteClientAcceptPrompt.h"
#include "AppStage.h"
#include "IEditorWindow.h"
#include "LocText.h"
#include "ModalConfirm/ModalDialog_Confirm.h"
#include "RemoteClientService.h"

#include <algorithm>
#include <string>
#include <vector>

namespace
{
// Sent to the client on the other machine, whose language this editor does not know, so it
// stays untranslated like any other protocol text
const char* k_promptRejectReason= "The editor declined the connection.";
} // namespace

RemoteClientAcceptPrompt::RemoteClientAcceptPrompt(AppStage* ownerAppStage)
	: m_ownerAppStage(ownerAppStage)
{
}

RemoteClientService* RemoteClientAcceptPrompt::getRemoteClientService() const
{
	IEditorWindow* ownerWindow= m_ownerAppStage->getOwnerWindow();
	return ownerWindow != nullptr ? ownerWindow->getRemoteClientService() : nullptr;
}

void RemoteClientAcceptPrompt::update()
{
	RemoteClientService* service= getRemoteClientService();
	if (service == nullptr)
		return;

	const std::vector<RemoteClientInvitationId>& invitationIds= service->getInvitationIds();
	for (RemoteClientInvitationId invitationId : invitationIds)
	{
		RemoteClientStatus status;
		if (!service->getStatus(invitationId, status))
			continue;

		if (service->isClientAwaitingAnswer(invitationId)
			&& m_promptedInvitationIds.find(invitationId) == m_promptedInvitationIds.end())
		{
			promptForClient(service, invitationId, status);
		}
	}

	// A closed invitation is never asked about again
	for (auto it= m_promptedInvitationIds.begin(); it != m_promptedInvitationIds.end();)
	{
		if (std::find(invitationIds.begin(), invitationIds.end(), *it) == invitationIds.end())
		{
			it= m_promptedInvitationIds.erase(it);
		}
		else
		{
			++it;
		}
	}
}

void RemoteClientAcceptPrompt::promptForClient(RemoteClientService* service, RemoteClientInvitationId invitationId,
											   const RemoteClientStatus& status)
{
	const std::string clientName=
		status.clientName.empty() ? std::string(locText("remoteClients.unnamedClient")) : status.clientName;
	const std::string question=
		locFormat("remoteClients.acceptQuestionFmt", clientName.c_str(), status.lobbyCode.c_str());

	// The invitation can be answered from its source's panel or by command, or end, while
	// the question is up. The question then closes itself. An answer that comes too late
	// fails in the service with nothing to do.
	const bool bQuestionShown= ModalDialog_Confirm::confirmQuestion(
		m_ownerAppStage, locText("remoteClients.acceptTitle"), question,
		[service, invitationId]()
		{
			std::string error;
			service->acceptClient(invitationId, error);
		},
		[service, invitationId]()
		{
			std::string error;
			service->rejectClient(invitationId, k_promptRejectReason, error);
		},
		[service, invitationId]() { return service->isClientAwaitingAnswer(invitationId); });

	if (bQuestionShown)
	{
		m_promptedInvitationIds.insert(invitationId);
	}
}
