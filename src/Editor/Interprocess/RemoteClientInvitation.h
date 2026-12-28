// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "RemoteClientService.h"

#include <stdint.h>
#include <string>

// One invitation held on the remote client service for whoever owns this object: opened,
// answered and closed through it, with the invitation's status and its newest picture read
// from it. Closing, or letting the object go, ends the invitation and its client's
// connection. The service outlives the object, and may already have shut down by then.
//
// Every call is made on the main thread.
class RemoteClientInvitation
{
public:
	RemoteClientInvitation()= default;
	~RemoteClientInvitation();

	RemoteClientInvitation(const RemoteClientInvitation&)= delete;
	RemoteClientInvitation& operator=(const RemoteClientInvitation&)= delete;

	// Opens an invitation, closing the one held before it. False, with the reason in
	// getLastError, when there is no service or it opens none.
	bool open(RemoteClientService* service, const RemoteClientInvitationRequest& request);
	// Answers a client that awaits an answer. False when none does.
	bool accept();
	bool reject(const std::string& reason);
	void close();

	// Reads the invitation's status from the service. An invitation the service no longer
	// knows is forgotten here too.
	void refresh();

	bool hasInvitation() const { return m_invitationId != k_invalidRemoteClientInvitationId; }
	RemoteClientInvitationId getInvitationId() const { return m_invitationId; }
	// The status as of the last refresh. A default status when there is no invitation.
	const RemoteClientStatus& getStatus() const { return m_status; }
	bool isClientAwaitingAnswer() const;
	// Why the last open failed. Empty after one that worked.
	const std::string& getLastError() const { return m_lastError; }

	// Copies out the client's newest picture when it is newer than the last one taken here.
	// False, with outPicture untouched, when there is none.
	bool takeNewestPicture(RemoteClientPicture& outPicture);

private:
	void forget();

	RemoteClientService* m_service= nullptr;
	RemoteClientInvitationId m_invitationId= k_invalidRemoteClientInvitationId;
	RemoteClientStatus m_status;
	std::string m_lastError;

	// The frame index of the last picture taken, so only a newer one is taken next
	bool m_bHasTakenPicture= false;
	uint32_t m_lastTakenFrameIndex= 0;
};
