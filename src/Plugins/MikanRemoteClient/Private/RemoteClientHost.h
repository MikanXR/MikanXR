// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "IRemoteClientHost.h"

#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace mikantap
{
class TapReceiver;
}

// Destroys receivers on a thread of its own. A receiver's destructor waits for its threads to
// stop and its relay connection to finish closing, which can take most of a second, and the
// editor's main thread must not wait on that.
class RemoteClientReceiverReaper final
{
public:
	RemoteClientReceiverReaper();
	// Destroys every receiver still waiting before it returns
	~RemoteClientReceiverReaper();

	void retire(std::unique_ptr<mikantap::TapReceiver> receiver);

private:
	void run();

	std::mutex m_mutex;
	std::condition_variable m_condition;
	std::vector<std::unique_ptr<mikantap::TapReceiver>> m_retired;
	bool m_bIsStopping= false;
	// Declared last, so it starts once everything it uses is in place
	std::thread m_thread;
};

// Remote clients over MikanTap: one TapReceiver per invitation, each with a relay lobby of its
// own. The receivers' callbacks run on their own threads and only record what they report into
// the shared state below, which the main thread reads.
class RemoteClientHost final : public IRemoteClientHost
{
public:
	RemoteClientHost();
	~RemoteClientHost() override;

	RemoteClientInvitationId openInvitation(const RemoteClientSettings& settings) override;
	void closeInvitation(RemoteClientInvitationId invitationId) override;

	void acceptClient(RemoteClientInvitationId invitationId) override;
	void rejectClient(RemoteClientInvitationId invitationId, const std::string& reason) override;

	void pollEvents(std::vector<RemoteClientEvent>& outEvents) override;

	bool getStatus(RemoteClientInvitationId invitationId, RemoteClientStatus& outStatus) const override;

	bool sendMessage(RemoteClientInvitationId invitationId, const std::string& message) override;

	bool sendFile(RemoteClientInvitationId invitationId, const std::string& requestId,
				  const std::vector<uint8_t>& bytes) override;
	bool refuseFile(RemoteClientInvitationId invitationId, const std::string& requestId,
					const std::string& reason) override;

	bool takeNewestPicture(RemoteClientInvitationId invitationId, bool bHasLastFrameIndex, uint32_t lastFrameIndex,
						   RemoteClientPicture& outPicture) override;
	bool takeNextPicture(RemoteClientInvitationId invitationId, RemoteClientPicture& outPicture) override;

	// What an invitation's receiver has reported, and what the host decided for it
	struct InvitationRecord
	{
		eRemoteClientState state= eRemoteClientState::opening;
		// Set when the host ends the invitation itself. The link's own reason is read from its
		// stats otherwise.
		std::string endReason;
		std::string lobbyCode;
		std::string clientName;
		// The client's end has said it sends each frame with the index it was published under
		bool bCanPairFrames= false;
	};

	// Shared with the receivers' callbacks, which can outlive a closed invitation
	struct SharedState
	{
		std::mutex mutex;
		std::map<RemoteClientInvitationId, InvitationRecord> records;
		std::vector<RemoteClientEvent> events;
	};
	using SharedStatePtr= std::shared_ptr<SharedState>;

private:
	mikantap::TapReceiver* findReceiver(RemoteClientInvitationId invitationId) const;
	// Takes a picture from the invitation's receiver, the next in order or the newest, lending
	// it the caller's pixel storage
	bool takePicture(RemoteClientInvitationId invitationId, bool bTakeNext, bool bHasLastFrameIndex,
					 uint32_t lastFrameIndex, RemoteClientPicture& outPicture);

	SharedStatePtr m_sharedState;
	// Main thread only
	std::map<RemoteClientInvitationId, std::unique_ptr<mikantap::TapReceiver>> m_receivers;
	std::map<RemoteClientInvitationId, eRemoteClientStreamLayout> m_streamLayouts;
	RemoteClientInvitationId m_nextInvitationId= 0;
	RemoteClientReceiverReaper m_reaper;
};
