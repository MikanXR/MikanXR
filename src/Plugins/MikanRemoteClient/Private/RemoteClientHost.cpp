// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "RemoteClientHost.h"

#include "Logger.h"

#include "RelaySignaling.h"
#include "TapControl.h"
#include "TapLink.h"
#include "TapVideo.h"

#include <algorithm>
#include <exception>
#include <utility>

namespace
{
const char* getRemoteClientStateName(eRemoteClientState state)
{
	switch (state)
	{
	case eRemoteClientState::opening:
		return "opening";
	case eRemoteClientState::waitingForClient:
		return "waitingForClient";
	case eRemoteClientState::clientWaiting:
		return "clientWaiting";
	case eRemoteClientState::connecting:
		return "connecting";
	case eRemoteClientState::connected:
		return "connected";
	case eRemoteClientState::ended:
		return "ended";
	}

	return "unknown";
}

void pushStatusChanged(RemoteClientHost::SharedState& sharedState, RemoteClientInvitationId invitationId)
{
	RemoteClientEvent event;
	event.invitationId= invitationId;
	event.type= eRemoteClientEventType::statusChanged;
	sharedState.events.push_back(std::move(event));
}

// Moves an invitation to a new state and reports it. An ended invitation stays ended.
// Called with the shared state's lock held.
void setInvitationState(RemoteClientHost::SharedState& sharedState, RemoteClientInvitationId invitationId,
						RemoteClientHost::InvitationRecord& record, eRemoteClientState newState)
{
	if (record.state == eRemoteClientState::ended || record.state == newState)
	{
		return;
	}

	record.state= newState;
	pushStatusChanged(sharedState, invitationId);
}

mikantap::TapReceiver::Callbacks makeReceiverCallbacks(RemoteClientHost::SharedStatePtr sharedState,
													   RemoteClientInvitationId invitationId)
{
	// Each callback runs on a receiver thread. It only records into the shared state, and finds
	// nothing to record into once the invitation is closed.
	mikantap::TapReceiver::Callbacks callbacks;

	callbacks.onLobbyReady= [sharedState, invitationId](const std::string& lobbyCode)
	{
		std::lock_guard<std::mutex> lock(sharedState->mutex);
		auto it= sharedState->records.find(invitationId);
		if (it == sharedState->records.end() || it->second.state == eRemoteClientState::ended)
		{
			return;
		}

		it->second.lobbyCode= lobbyCode;
		if (it->second.state == eRemoteClientState::opening)
		{
			it->second.state= eRemoteClientState::waitingForClient;
		}
		pushStatusChanged(*sharedState, invitationId);
	};

	callbacks.onTapWaiting= [sharedState, invitationId](const std::string& displayName)
	{
		std::lock_guard<std::mutex> lock(sharedState->mutex);
		auto it= sharedState->records.find(invitationId);
		if (it == sharedState->records.end() || it->second.state == eRemoteClientState::ended)
		{
			return;
		}

		it->second.clientName= displayName;
		it->second.state= eRemoteClientState::clientWaiting;
		pushStatusChanged(*sharedState, invitationId);
	};

	callbacks.onStateChanged= [sharedState, invitationId](mikantap::LinkState linkState)
	{
		std::lock_guard<std::mutex> lock(sharedState->mutex);
		auto it= sharedState->records.find(invitationId);
		if (it == sharedState->records.end())
		{
			return;
		}

		switch (linkState)
		{
		case mikantap::LinkState::waiting:
			// The lobby and the client's arrival say more than the link does while it waits
			break;
		case mikantap::LinkState::connecting:
			setInvitationState(*sharedState, invitationId, it->second, eRemoteClientState::connecting);
			break;
		case mikantap::LinkState::connected:
			setInvitationState(*sharedState, invitationId, it->second, eRemoteClientState::connected);
			break;
		case mikantap::LinkState::ended:
			setInvitationState(*sharedState, invitationId, it->second, eRemoteClientState::ended);
			break;
		}
	};

	callbacks.onMessage= [sharedState, invitationId](const std::string& message)
	{
		RemoteClientEvent event;
		event.invitationId= invitationId;

		if (mikantap::isControlMessage(message))
		{
			// A control message is the tap's own, and only its request for a file reaches the editor
			mikantap::ControlMessage controlMessage;
			if (!mikantap::parseControlMessage(message, 2, controlMessage))
			{
				return;
			}

			// What the tap says it can do is kept for the status
			if (controlMessage.verb == mikantap::k_controlVerbCan)
			{
				if (controlMessage.words.size() == 1 && controlMessage.words[0] == mikantap::k_controlAbilityPair)
				{
					std::lock_guard<std::mutex> lock(sharedState->mutex);
					auto it= sharedState->records.find(invitationId);
					if (it != sharedState->records.end())
					{
						it->second.bCanPairFrames= true;
					}
				}

				return;
			}

			if (controlMessage.verb != "get" || controlMessage.words.size() != 2)
			{
				return;
			}

			event.type= eRemoteClientEventType::fileRequested;
			event.fileRequestId= controlMessage.words[0];
			event.filePath= controlMessage.words[1];
		}
		else
		{
			event.type= eRemoteClientEventType::messageReceived;
			event.message= message;
		}

		std::lock_guard<std::mutex> lock(sharedState->mutex);
		if (sharedState->records.find(invitationId) == sharedState->records.end())
		{
			return;
		}

		sharedState->events.push_back(std::move(event));
	};

	return callbacks;
}
} // namespace

//-- RemoteClientReceiverReaper -----
RemoteClientReceiverReaper::RemoteClientReceiverReaper()
	: m_thread([this] { run(); })
{
}

RemoteClientReceiverReaper::~RemoteClientReceiverReaper()
{
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		m_bIsStopping= true;
	}

	m_condition.notify_all();

	if (m_thread.joinable())
	{
		m_thread.join();
	}
}

void RemoteClientReceiverReaper::retire(std::unique_ptr<mikantap::TapReceiver> receiver)
{
	if (!receiver)
	{
		return;
	}

	{
		std::lock_guard<std::mutex> lock(m_mutex);
		m_retired.push_back(std::move(receiver));
	}

	m_condition.notify_one();
}

void RemoteClientReceiverReaper::run()
{
	while (true)
	{
		std::vector<std::unique_ptr<mikantap::TapReceiver>> retired;
		bool bIsStopping= false;

		{
			std::unique_lock<std::mutex> lock(m_mutex);
			m_condition.wait(lock, [this] { return m_bIsStopping || !m_retired.empty(); });

			retired.swap(m_retired);
			bIsStopping= m_bIsStopping;
		}

		// The receivers are destroyed here, outside the lock, so retire never waits on them
		retired.clear();

		if (bIsStopping)
		{
			std::lock_guard<std::mutex> lock(m_mutex);
			if (m_retired.empty())
			{
				return;
			}
		}
	}
}

//-- RemoteClientHost -----
RemoteClientHost::RemoteClientHost()
	: m_sharedState(std::make_shared<SharedState>())
{
}

RemoteClientHost::~RemoteClientHost()
{
	for (auto& entry : m_receivers)
	{
		entry.second->close();
		m_reaper.retire(std::move(entry.second));
	}
	m_receivers.clear();
}

RemoteClientInvitationId RemoteClientHost::openInvitation(const RemoteClientSettings& settings)
{
	const RemoteClientInvitationId invitationId= m_nextInvitationId++;

	// The record exists before the receiver does, since its callbacks can start at once
	{
		std::lock_guard<std::mutex> lock(m_sharedState->mutex);
		m_sharedState->records[invitationId]= InvitationRecord();
	}

	mikantap::LinkSettings linkSettings;
	if (settings.maxBitrateKbps > 0)
	{
		linkSettings.ceilingKbps= settings.maxBitrateKbps;
		linkSettings.floorKbps= std::min(linkSettings.floorKbps, linkSettings.ceilingKbps);
		linkSettings.startKbps= std::min(linkSettings.startKbps, linkSettings.ceilingKbps);
	}
	linkSettings.forceRelay= settings.bForceRelay;
	linkSettings.displayName= settings.hostName;
	linkSettings.holdSecret= settings.holdSecret;
	linkSettings.heldCode= settings.heldCode;

	std::unique_ptr<mikantap::TapReceiver> receiver;
	std::string failureReason;
	try
	{
		const mikantap::StreamLayout streamLayout= settings.streamLayout == eRemoteClientStreamLayout::client
													   ? mikantap::StreamLayout::client
													   : mikantap::StreamLayout::picture;

		receiver=
			mikantap::TapReceiver::create(std::make_unique<mikantap::RelaySignaling>(settings.relayUrl), linkSettings,
										  makeReceiverCallbacks(m_sharedState, invitationId), nullptr, streamLayout);
		if (!receiver)
		{
			failureReason= "the receiver could not be created";
		}
	}
	catch (const std::exception& error)
	{
		failureReason= std::string("the receiver could not be created: ") + error.what();
	}

	if (receiver)
	{
		m_receivers[invitationId]= std::move(receiver);
		m_streamLayouts[invitationId]= settings.streamLayout;
		MIKAN_LOG_INFO("MikanRemoteClient")
			<< "Opening invitation " << invitationId << " on relay " << settings.relayUrl;
	}
	else
	{
		MIKAN_LOG_ERROR("MikanRemoteClient") << "Invitation " << invitationId << " failed: " << failureReason;

		std::lock_guard<std::mutex> lock(m_sharedState->mutex);
		InvitationRecord& record= m_sharedState->records[invitationId];
		record.endReason= failureReason;
		setInvitationState(*m_sharedState, invitationId, record, eRemoteClientState::ended);
	}

	return invitationId;
}

void RemoteClientHost::closeInvitation(RemoteClientInvitationId invitationId)
{
	{
		std::lock_guard<std::mutex> lock(m_sharedState->mutex);
		if (m_sharedState->records.erase(invitationId) == 0)
		{
			return;
		}

		std::vector<RemoteClientEvent>& events= m_sharedState->events;
		events.erase(std::remove_if(events.begin(), events.end(), [invitationId](const RemoteClientEvent& event)
									{ return event.invitationId == invitationId; }),
					 events.end());
	}

	auto it= m_receivers.find(invitationId);
	if (it != m_receivers.end())
	{
		// close only posts the end to the receiver's own thread. Waiting for that thread is the
		// reaper's.
		it->second->close();
		m_reaper.retire(std::move(it->second));
		m_receivers.erase(it);
	}
	m_streamLayouts.erase(invitationId);

	MIKAN_LOG_INFO("MikanRemoteClient") << "Closed invitation " << invitationId;
}

void RemoteClientHost::acceptClient(RemoteClientInvitationId invitationId)
{
	mikantap::TapReceiver* receiver= findReceiver(invitationId);
	if (receiver == nullptr)
	{
		return;
	}

	{
		std::lock_guard<std::mutex> lock(m_sharedState->mutex);
		auto it= m_sharedState->records.find(invitationId);
		if (it == m_sharedState->records.end() || it->second.state != eRemoteClientState::clientWaiting)
		{
			return;
		}

		setInvitationState(*m_sharedState, invitationId, it->second, eRemoteClientState::connecting);
	}

	MIKAN_LOG_INFO("MikanRemoteClient") << "Accepting the client of invitation " << invitationId;
	receiver->accept();
}

void RemoteClientHost::rejectClient(RemoteClientInvitationId invitationId, const std::string& reason)
{
	mikantap::TapReceiver* receiver= findReceiver(invitationId);
	if (receiver == nullptr)
	{
		return;
	}

	{
		std::lock_guard<std::mutex> lock(m_sharedState->mutex);
		auto it= m_sharedState->records.find(invitationId);
		if (it == m_sharedState->records.end() || it->second.state != eRemoteClientState::clientWaiting)
		{
			return;
		}
	}

	MIKAN_LOG_INFO("MikanRemoteClient") << "Rejecting the client of invitation " << invitationId << ": " << reason;
	// The link ends with the reason, and its ended state arrives through the callbacks
	receiver->reject(reason);
}

void RemoteClientHost::pollEvents(std::vector<RemoteClientEvent>& outEvents)
{
	std::vector<RemoteClientEvent> events;
	std::vector<std::pair<RemoteClientInvitationId, eRemoteClientState>> stateChanges;

	{
		std::lock_guard<std::mutex> lock(m_sharedState->mutex);
		events.swap(m_sharedState->events);

		for (const RemoteClientEvent& event : events)
		{
			if (event.type == eRemoteClientEventType::statusChanged)
			{
				auto it= m_sharedState->records.find(event.invitationId);
				if (it != m_sharedState->records.end())
				{
					stateChanges.emplace_back(event.invitationId, it->second.state);
				}
			}
		}
	}

	for (const auto& stateChange : stateChanges)
	{
		MIKAN_LOG_DEBUG("MikanRemoteClient")
			<< "Invitation " << stateChange.first << " is " << getRemoteClientStateName(stateChange.second);
	}

	outEvents.insert(outEvents.end(), std::make_move_iterator(events.begin()), std::make_move_iterator(events.end()));
}

bool RemoteClientHost::getStatus(RemoteClientInvitationId invitationId, RemoteClientStatus& outStatus) const
{
	InvitationRecord record;
	{
		std::lock_guard<std::mutex> lock(m_sharedState->mutex);
		auto it= m_sharedState->records.find(invitationId);
		if (it == m_sharedState->records.end())
		{
			return false;
		}

		record= it->second;
	}

	RemoteClientStatus status;
	status.state= record.state;
	status.endReason= record.endReason;
	status.lobbyCode= record.lobbyCode;
	status.clientName= record.clientName;
	status.bCanPairFrames= record.bCanPairFrames;

	const mikantap::TapReceiver* receiver= findReceiver(invitationId);
	if (receiver != nullptr)
	{
		const mikantap::TapReceiverStats stats= receiver->getStats();

		if (status.endReason.empty() && status.state == eRemoteClientState::ended)
		{
			status.endReason= stats.link.endReason;
		}
		status.bIsCodeHeld= !status.lobbyCode.empty() && stats.link.isLobbyHeld;
		status.bIsRelayed= stats.link.isRelayed;
		status.remoteAddress= stats.link.remoteAddress;
		status.roundTripMs= stats.link.roundTripMs;
		status.targetBitrateKbps= stats.link.targetKbps;
		status.actualBitrateKbps= stats.link.actualKbps;
		status.bIsLinkTooSlow= stats.link.isAtFloor;
		status.pictureWidth= static_cast<uint32_t>(std::max(stats.pictureWidth, 0));
		status.pictureHeight= static_cast<uint32_t>(std::max(stats.pictureHeight, 0));
		status.framesReceived= stats.link.framesReceived;
		// The link counts the frames it could not hand over whole. The decoder's refusals and
		// the frames it skipped while behind were not shown either.
		status.framesUnshowable= stats.link.framesUnshowable + stats.decodeErrors + stats.framesSkipped;
		status.decodeMs= stats.decodeMs;
	}

	outStatus= std::move(status);
	return true;
}

bool RemoteClientHost::sendMessage(RemoteClientInvitationId invitationId, const std::string& message)
{
	mikantap::TapReceiver* receiver= findReceiver(invitationId);
	return receiver != nullptr && receiver->sendMessage(message);
}

bool RemoteClientHost::takeNewestPicture(RemoteClientInvitationId invitationId, bool bHasLastFrameIndex,
										 uint32_t lastFrameIndex, RemoteClientPicture& outPicture)
{
	return takePicture(invitationId, false, bHasLastFrameIndex, lastFrameIndex, outPicture);
}

bool RemoteClientHost::takeNextPicture(RemoteClientInvitationId invitationId, RemoteClientPicture& outPicture)
{
	return takePicture(invitationId, true, false, 0, outPicture);
}

bool RemoteClientHost::takePicture(RemoteClientInvitationId invitationId, bool bTakeNext, bool bHasLastFrameIndex,
								   uint32_t lastFrameIndex, RemoteClientPicture& outPicture)
{
	mikantap::TapReceiver* receiver= findReceiver(invitationId);
	if (receiver == nullptr)
	{
		return false;
	}

	auto layoutIt= m_streamLayouts.find(invitationId);
	const bool bIsClientLayout=
		layoutIt != m_streamLayouts.end() && layoutIt->second == eRemoteClientStreamLayout::client;

	// The caller's pixel storage is lent to the receiver's copy, so a picture of the same size
	// reuses it, and handed back untouched when there is no newer picture
	mikantap::ClientPicture picture;
	picture.color.pixels.swap(outPicture.pixels);
	picture.depth.pixels.swap(outPicture.depthPixels);
	picture.shadow.pixels.swap(outPicture.shadowPixels);

	bool bHasPicture= false;
	if (bTakeNext)
	{
		// A picture layout's frame comes back with no depth or shadow
		bHasPicture= receiver->takeNextClientPicture(picture);
	}
	else if (bIsClientLayout)
	{
		bHasPicture= receiver->takeNewestClientPicture(bHasLastFrameIndex, lastFrameIndex, picture);
	}
	else
	{
		bHasPicture= receiver->takeNewestPicture(bHasLastFrameIndex, lastFrameIndex, picture.color);
	}

	outPicture.pixels.swap(picture.color.pixels);
	outPicture.depthPixels.swap(picture.depth.pixels);
	outPicture.shadowPixels.swap(picture.shadow.pixels);
	if (bHasPicture)
	{
		outPicture.width= static_cast<uint32_t>(picture.color.width);
		outPicture.height= static_cast<uint32_t>(picture.color.height);
		outPicture.frameIndex= picture.color.frameIndex;
		outPicture.bHasPublishedIndex= picture.hasPublishedIndex;
		outPicture.publishedIndex= picture.publishedIndex;

		if (bIsClientLayout)
		{
			// Depth and shadow are the same size, and either may be missing from a frame
			const mikantap::RgbaPicture& auxPicture= !picture.depth.pixels.empty() ? picture.depth : picture.shadow;
			outPicture.auxWidth= static_cast<uint32_t>(std::max(auxPicture.width, 0));
			outPicture.auxHeight= static_cast<uint32_t>(std::max(auxPicture.height, 0));
		}
		else
		{
			outPicture.depthPixels.clear();
			outPicture.shadowPixels.clear();
			outPicture.auxWidth= 0;
			outPicture.auxHeight= 0;
		}
	}

	return bHasPicture;
}

bool RemoteClientHost::sendFile(RemoteClientInvitationId invitationId, const std::string& requestId,
								const std::vector<uint8_t>& bytes)
{
	mikantap::TapReceiver* receiver= findReceiver(invitationId);
	if (receiver == nullptr)
	{
		return false;
	}

	// The tap refuses a file past this size once its parts add up to it, so it is told at once
	if (bytes.size() > mikantap::k_controlMaxFileBytes)
	{
		refuseFile(invitationId, requestId, "the file is too large to send");
		return false;
	}

	// The parts go in order, and the tap puts them back together by the request id
	for (const std::string& part : mikantap::formatFileParts(requestId, bytes.data(), bytes.size()))
	{
		if (!receiver->sendMessage(part))
		{
			return false;
		}
	}

	return true;
}

bool RemoteClientHost::refuseFile(RemoteClientInvitationId invitationId, const std::string& requestId,
								  const std::string& reason)
{
	mikantap::TapReceiver* receiver= findReceiver(invitationId);
	return receiver != nullptr && receiver->sendMessage(mikantap::formatControlMessage("fail", {requestId, reason}));
}

mikantap::TapReceiver* RemoteClientHost::findReceiver(RemoteClientInvitationId invitationId) const
{
	auto it= m_receivers.find(invitationId);
	return it != m_receivers.end() ? it->second.get() : nullptr;
}
