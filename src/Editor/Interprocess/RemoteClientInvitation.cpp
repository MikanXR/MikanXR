// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "RemoteClientInvitation.h"

RemoteClientInvitation::~RemoteClientInvitation() { close(); }

bool RemoteClientInvitation::open(RemoteClientService* service, const RemoteClientInvitationRequest& request)
{
	close();
	m_lastError.clear();

	if (service == nullptr)
	{
		m_lastError= "remote clients are not available in this window";
		return false;
	}

	const RemoteClientInvitationId invitationId= service->openInvitation(request, m_lastError);
	if (invitationId == k_invalidRemoteClientInvitationId)
	{
		return false;
	}

	m_service= service;
	m_invitationId= invitationId;
	refresh();
	return true;
}

bool RemoteClientInvitation::accept()
{
	std::string error;
	return isClientAwaitingAnswer() && m_service->acceptClient(m_invitationId, error);
}

bool RemoteClientInvitation::reject(const std::string& reason)
{
	std::string error;
	return isClientAwaitingAnswer() && m_service->rejectClient(m_invitationId, reason, error);
}

void RemoteClientInvitation::close()
{
	if (hasInvitation())
	{
		// A service that has shut down closed the invitation itself, and the call then fails
		std::string error;
		m_service->closeInvitation(m_invitationId, error);
	}

	forget();
}

void RemoteClientInvitation::refresh()
{
	if (hasInvitation() && !m_service->getStatus(m_invitationId, m_status))
	{
		forget();
	}
}

bool RemoteClientInvitation::isClientAwaitingAnswer() const
{
	return hasInvitation() && m_service->isClientAwaitingAnswer(m_invitationId);
}

bool RemoteClientInvitation::takeNewestPicture(RemoteClientPicture& outPicture)
{
	if (!hasInvitation()
		|| !m_service->takeNewestPicture(m_invitationId, m_bHasTakenPicture, m_lastTakenFrameIndex, outPicture))
	{
		return false;
	}

	m_bHasTakenPicture= true;
	m_lastTakenFrameIndex= outPicture.frameIndex;
	return true;
}

void RemoteClientInvitation::forget()
{
	m_service= nullptr;
	m_invitationId= k_invalidRemoteClientInvitationId;
	m_status= RemoteClientStatus();
	m_bHasTakenPicture= false;
	m_lastTakenFrameIndex= 0;
}
