// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "ClientFrameLagTracker.h"
#include "RemoteClientServiceTests.h"
#include "unit_test.h"

#include "InterprocessMessageServerMux.h"
#include "MikanCameraRequests.h"
#include "MikanClientConnectionState.h"
#include "MikanClientRequests.h"
#include "MikanLightRequests.h"
#include "MikanPropertyRequests.h"
#include "MikanRemoteControlRequests.h"
#include "ModelGeometryRequestHandler.h"
#include "RemoteClientInvitation.h"
#include "RemoteClientMessageTransport.h"
#include "RemoteClientService.h"
#include "RemoteClientTextureSourceComponent.h"
#include "RemoteInvitationKeeper.h"
#include "RemoteSharedTextureSourceComponent.h"
#include "RemoteVideoTextureReceiver.h"
#include "ServerResponseHelpers.h"
#include "TextureSourceSettings/TextureSourceDisplayBuffer.h"
#include "Version.h"

#include <algorithm>
#include <map>
#include <memory>
#include <chrono>
#include <deque>
#include <string>
#include <vector>

namespace
{
// A host whose invitations change only when a test says so
class FakeRemoteClientHost : public IRemoteClientHost
{
public:
	struct Invitation
	{
		RemoteClientStatus status;
		std::vector<std::string> sentMessages;
		bool bHasPicture= false;
		RemoteClientPicture picture;
		// The pictures not yet taken in order, oldest first. The newest is picture above.
		std::deque<RemoteClientPicture> orderedPictures;
	};

	RemoteClientInvitationId openInvitation(const RemoteClientSettings& settings) override
	{
		lastSettings= settings;
		const RemoteClientInvitationId invitationId= m_nextInvitationId++;
		m_invitations[invitationId]= Invitation();
		return invitationId;
	}

	void closeInvitation(RemoteClientInvitationId invitationId) override
	{
		if (m_invitations.erase(invitationId) > 0)
		{
			closedInvitationIds.push_back(invitationId);
		}
	}

	void acceptClient(RemoteClientInvitationId invitationId) override {}
	void rejectClient(RemoteClientInvitationId invitationId, const std::string& reason) override
	{
		rejectReasons[invitationId]= reason;
	}

	void pollEvents(std::vector<RemoteClientEvent>& outEvents) override
	{
		outEvents.insert(outEvents.end(), m_pendingEvents.begin(), m_pendingEvents.end());
		m_pendingEvents.clear();
	}

	bool getStatus(RemoteClientInvitationId invitationId, RemoteClientStatus& outStatus) const override
	{
		auto it= m_invitations.find(invitationId);
		if (it == m_invitations.end())
			return false;

		outStatus= it->second.status;
		return true;
	}

	bool sendMessage(RemoteClientInvitationId invitationId, const std::string& message) override
	{
		auto it= m_invitations.find(invitationId);
		if (it == m_invitations.end() || it->second.status.state != eRemoteClientState::connected)
			return false;

		it->second.sentMessages.push_back(message);
		return true;
	}

	bool sendFile(RemoteClientInvitationId invitationId, const std::string& requestId,
				  const std::vector<uint8_t>& bytes) override
	{
		sentFiles[invitationId][requestId]= bytes;
		return true;
	}

	bool refuseFile(RemoteClientInvitationId invitationId, const std::string& requestId,
					const std::string& reason) override
	{
		refusedFiles[invitationId][requestId]= reason;
		return true;
	}

	bool takeNewestPicture(RemoteClientInvitationId invitationId, bool bHasLastFrameIndex, uint32_t lastFrameIndex,
						   RemoteClientPicture& outPicture) override
	{
		auto it= m_invitations.find(invitationId);
		if (it == m_invitations.end() || !it->second.bHasPicture)
			return false;

		if (bHasLastFrameIndex && it->second.picture.frameIndex <= lastFrameIndex)
			return false;

		// The newest take forgets every picture older than the newest
		while (it->second.orderedPictures.size() > 1)
		{
			it->second.orderedPictures.pop_front();
		}

		outPicture= it->second.picture;
		return true;
	}

	bool takeNextPicture(RemoteClientInvitationId invitationId, RemoteClientPicture& outPicture) override
	{
		auto it= m_invitations.find(invitationId);
		if (it == m_invitations.end() || it->second.orderedPictures.empty())
			return false;

		outPicture= it->second.orderedPictures.front();
		it->second.orderedPictures.pop_front();
		return true;
	}

	// -- What a test drives --
	void setState(RemoteClientInvitationId invitationId, eRemoteClientState state, const std::string& endReason= "")
	{
		Invitation& invitation= m_invitations[invitationId];
		invitation.status.state= state;
		invitation.status.endReason= endReason;
		m_pendingEvents.push_back({invitationId, eRemoteClientEventType::statusChanged, ""});
	}

	void setClientName(RemoteClientInvitationId invitationId, const std::string& clientName)
	{
		m_invitations[invitationId].status.clientName= clientName;
	}

	void receiveMessage(RemoteClientInvitationId invitationId, const std::string& message)
	{
		m_pendingEvents.push_back({invitationId, eRemoteClientEventType::messageReceived, message});
	}

	void requestFile(RemoteClientInvitationId invitationId, const std::string& requestId, const std::string& path)
	{
		RemoteClientEvent event;
		event.invitationId= invitationId;
		event.type= eRemoteClientEventType::fileRequested;
		event.fileRequestId= requestId;
		event.filePath= path;
		m_pendingEvents.push_back(event);
	}

	void setPicture(RemoteClientInvitationId invitationId, uint32_t width, uint32_t height, uint32_t frameIndex)
	{
		Invitation& invitation= m_invitations[invitationId];
		invitation.bHasPicture= true;
		invitation.picture.width= width;
		invitation.picture.height= height;
		invitation.picture.frameIndex= frameIndex;
		invitation.picture.pixels.assign((size_t)width * height * 4, 0x80);
	}

	// A client layout's frame: depth and shadow at half the color's size
	void setClientPicture(RemoteClientInvitationId invitationId, uint32_t width, uint32_t height, uint32_t frameIndex)
	{
		setPicture(invitationId, width, height, frameIndex);

		RemoteClientPicture& picture= m_invitations[invitationId].picture;
		picture.auxWidth= width / 2;
		picture.auxHeight= height / 2;
		picture.depthPixels.assign((size_t)picture.auxWidth * picture.auxHeight * 4, 0x40);
		picture.shadowPixels.assign((size_t)picture.auxWidth * picture.auxHeight * 4, 0xff);
	}

	// A client's frame from an end that tells the index it was published under
	void addPairedClientPicture(RemoteClientInvitationId invitationId, uint32_t width, uint32_t height,
								uint32_t frameIndex, int64_t publishedIndex)
	{
		setClientPicture(invitationId, width, height, frameIndex);

		Invitation& invitation= m_invitations[invitationId];
		invitation.picture.bHasPublishedIndex= true;
		invitation.picture.publishedIndex= publishedIndex;
		invitation.orderedPictures.push_back(invitation.picture);
	}

	const std::vector<std::string>& getSentMessages(RemoteClientInvitationId invitationId)
	{
		return m_invitations[invitationId].sentMessages;
	}

	std::vector<RemoteClientInvitationId> closedInvitationIds;
	std::map<RemoteClientInvitationId, std::string> rejectReasons;
	std::map<RemoteClientInvitationId, std::map<std::string, std::vector<uint8_t>>> sentFiles;
	std::map<RemoteClientInvitationId, std::map<std::string, std::string>> refusedFiles;
	RemoteClientSettings lastSettings;

private:
	RemoteClientInvitationId m_nextInvitationId= 1;
	std::map<RemoteClientInvitationId, Invitation> m_invitations;
	std::vector<RemoteClientEvent> m_pendingEvents;
};
using FakeRemoteClientHostPtr= std::shared_ptr<FakeRemoteClientHost>;

const std::string k_refusedMethod= "RemoteClientServiceTestRefusedRequest";

RemoteClientInvitationRequest makeClientRequest()
{
	RemoteClientInvitationRequest request;
	request.kind= eRemoteClientInvitationKind::client;
	return request;
}

RemoteClientInvitationRequest makePictureRequest()
{
	RemoteClientInvitationRequest request;
	request.kind= eRemoteClientInvitationKind::picture;
	return request;
}

bool containsId(const std::vector<RemoteClientInvitationId>& ids, RemoteClientInvitationId id)
{
	return std::find(ids.begin(), ids.end(), id) != ids.end();
}

// A service over a fake host, its transport in a real client message server with stub handlers
// that record what reached them
struct ServiceHarness
{
	FakeRemoteClientHostPtr host;
	RemoteClientService service;
	InterprocessMessageServerMux mux;

	std::vector<ClientSocketEvent> connectEvents;
	std::vector<ClientSocketEvent> disconnectEvents;
	std::vector<ClientRequest> initRequests;
	int refusedHandlerCalls= 0;

	ServiceHarness()
		: host(std::make_shared<FakeRemoteClientHost>())
		, service(host)
	{
		mux.addTransport(service.getMessageTransport());
		mux.initialize(false);

		mux.setSocketEventHandler(WEBSOCKET_CONNECT_EVENT,
								  [this](const ClientSocketEvent& event) { connectEvents.push_back(event); });
		mux.setSocketEventHandler(WEBSOCKET_DISCONNECT_EVENT,
								  [this](const ClientSocketEvent& event) { disconnectEvents.push_back(event); });
		mux.setRequestHandler(InitClientRequest::staticGetArchetype().getName(),
							  [this](const ClientRequest& request, ClientResponse& response)
							  {
								  initRequests.push_back(request);
								  writeSimpleJsonResponse(request.requestId, MikanAPIResult::Success, response);
							  });
		mux.setRequestHandler(k_refusedMethod,
							  [this](const ClientRequest& request, ClientResponse& response)
							  {
								  ++refusedHandlerCalls;
								  writeSimpleJsonResponse(request.requestId, MikanAPIResult::Success, response);
							  });
	}

	~ServiceHarness() { mux.dispose(); }

	// One editor frame: the service ahead of the server's tick
	void tick()
	{
		service.update();
		mux.processSocketEvents();
		mux.processRequests();
	}

	RemoteClientInvitationId openConnectedInvitation()
	{
		std::string error;
		const RemoteClientInvitationId invitationId= service.openInvitation(makeClientRequest(), error);
		host->setState(invitationId, eRemoteClientState::connected);
		tick();
		return invitationId;
	}
};

std::string makeRequestFrame(int requestId, const std::string& method)
{
	return "{\"jsonrpc\":\"2.0\",\"id\":" + std::to_string(requestId) + ",\"method\":\"" + method
		   + "\",\"params\":{\"clientInfo\":{\"clientId\":\"remote_test\"}}}";
}

bool containsText(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

} // namespace

bool remote_client_service_test_connect_event()
{
	UNIT_TEST_BEGIN("a connected invitation raises one connect event for its connection")

	ServiceHarness harness;
	std::string error;
	const RemoteClientInvitationId invitationId= harness.service.openInvitation(makeClientRequest(), error);
	success&= UNIT_TEST_CHECK(invitationId != k_invalidRemoteClientInvitationId);

	// A state short of connected raises nothing
	harness.host->setState(invitationId, eRemoteClientState::waitingForClient);
	harness.tick();
	success&= UNIT_TEST_CHECK(harness.connectEvents.empty());

	harness.host->setState(invitationId, eRemoteClientState::connected);
	harness.tick();
	harness.host->setState(invitationId, eRemoteClientState::connected);
	harness.tick();

	const std::string connectionId= "remote-" + std::to_string(invitationId);
	success&= UNIT_TEST_CHECK(harness.connectEvents.size() == 1);
	if (harness.connectEvents.size() == 1)
	{
		const ClientSocketEvent& event= harness.connectEvents[0];
		success&= UNIT_TEST_CHECK(event.connectionId == connectionId);
		success&= UNIT_TEST_CHECK(event.eventArgs.size() == 1);
		success&= UNIT_TEST_CHECK(event.eventArgs.size() == 1
								  && event.eventArgs[0]
										 == WEBSOCKET_PROTOCOL_PREFIX + std::to_string(MIKAN_SERVER_API_VERSION));
	}
	success&= UNIT_TEST_CHECK(harness.service.getMessageTransport()->ownsConnection(connectionId));

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_message_dispatch()
{
	UNIT_TEST_BEGIN("a connected invitation's message reaches its handler and the reply goes back to it")

	ServiceHarness harness;
	const RemoteClientInvitationId invitationId= harness.openConnectedInvitation();

	harness.host->receiveMessage(invitationId, makeRequestFrame(7, InitClientRequest::staticGetArchetype().getName()));
	harness.tick();

	success&= UNIT_TEST_CHECK(harness.initRequests.size() == 1);
	if (harness.initRequests.size() == 1)
	{
		success&= UNIT_TEST_CHECK(harness.initRequests[0].connectionId == "remote-" + std::to_string(invitationId));
	}

	const std::vector<std::string>& sentMessages= harness.host->getSentMessages(invitationId);
	success&= UNIT_TEST_CHECK(sentMessages.size() == 1);
	if (sentMessages.size() == 1)
	{
		success&= UNIT_TEST_CHECK(containsText(sentMessages[0], "\"id\":7"));
		success&= UNIT_TEST_CHECK(containsText(sentMessages[0], "\"result\""));
	}

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_refused_method()
{
	UNIT_TEST_BEGIN("a method outside the allowed set is refused with an error reply")

	ServiceHarness harness;
	const RemoteClientInvitationId invitationId= harness.openConnectedInvitation();

	harness.host->receiveMessage(invitationId, makeRequestFrame(9, k_refusedMethod));
	harness.tick();

	success&= UNIT_TEST_CHECK(harness.refusedHandlerCalls == 0);

	const std::vector<std::string>& sentMessages= harness.host->getSentMessages(invitationId);
	success&= UNIT_TEST_CHECK(sentMessages.size() == 1);
	if (sentMessages.size() == 1)
	{
		success&= UNIT_TEST_CHECK(containsText(sentMessages[0], "\"id\":9"));
		success&= UNIT_TEST_CHECK(containsText(sentMessages[0], "\"error\""));
	}

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_unconnected_message_dropped()
{
	UNIT_TEST_BEGIN("a message from an invitation that is not connected is dropped")

	ServiceHarness harness;
	std::string error;
	const RemoteClientInvitationId invitationId= harness.service.openInvitation(makeClientRequest(), error);
	harness.host->setState(invitationId, eRemoteClientState::connecting);
	harness.host->receiveMessage(invitationId, makeRequestFrame(3, InitClientRequest::staticGetArchetype().getName()));
	harness.tick();

	success&= UNIT_TEST_CHECK(harness.connectEvents.empty());
	success&= UNIT_TEST_CHECK(harness.initRequests.empty());

	// Nor is it handed out once the invitation connects later
	harness.host->setState(invitationId, eRemoteClientState::connected);
	harness.tick();
	success&= UNIT_TEST_CHECK(harness.connectEvents.size() == 1);
	success&= UNIT_TEST_CHECK(harness.initRequests.empty());

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_ended_disconnect()
{
	UNIT_TEST_BEGIN("a connected invitation that ends raises one disconnect event with a code and a reason")

	ServiceHarness harness;
	const RemoteClientInvitationId invitationId= harness.openConnectedInvitation();

	harness.host->setState(invitationId, eRemoteClientState::ended, "the client left");
	harness.tick();
	harness.host->setState(invitationId, eRemoteClientState::ended, "the client left");
	harness.tick();

	success&= UNIT_TEST_CHECK(harness.disconnectEvents.size() == 1);
	if (harness.disconnectEvents.size() == 1)
	{
		const ClientSocketEvent& event= harness.disconnectEvents[0];
		success&= UNIT_TEST_CHECK(event.connectionId == "remote-" + std::to_string(invitationId));
		success&= UNIT_TEST_CHECK(event.eventArgs.size() == 2);
		success&= UNIT_TEST_CHECK(event.eventArgs.size() == 2 && event.eventArgs[1] == "the client left");
	}
	success&= UNIT_TEST_CHECK(
		!harness.service.getMessageTransport()->ownsConnection("remote-" + std::to_string(invitationId)));

	// An ended invitation stays readable until it is closed
	RemoteClientStatus status;
	success&= UNIT_TEST_CHECK(harness.service.getStatus(invitationId, status));
	success&= UNIT_TEST_CHECK(status.state == eRemoteClientState::ended);

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_close_connected()
{
	UNIT_TEST_BEGIN("closing a connected invitation raises its disconnect event and closes it on the host")

	ServiceHarness harness;
	const RemoteClientInvitationId invitationId= harness.openConnectedInvitation();

	std::string error;
	success&= UNIT_TEST_CHECK(harness.service.closeInvitation(invitationId, error));
	harness.tick();

	success&= UNIT_TEST_CHECK(harness.disconnectEvents.size() == 1);
	if (harness.disconnectEvents.size() == 1)
	{
		success&= UNIT_TEST_CHECK(harness.disconnectEvents[0].eventArgs.size() == 2);
	}
	success&= UNIT_TEST_CHECK(harness.host->closedInvitationIds.size() == 1);
	success&= UNIT_TEST_CHECK(harness.host->closedInvitationIds.size() == 1
							  && harness.host->closedInvitationIds[0] == invitationId);
	success&= UNIT_TEST_CHECK(harness.service.getInvitationIds().empty());

	// A closed invitation is no longer one the service knows
	success&= UNIT_TEST_CHECK(!harness.service.closeInvitation(invitationId, error));
	success&= UNIT_TEST_CHECK(!error.empty());

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_unavailable()
{
	UNIT_TEST_BEGIN("a service with no host reports why and opens no invitation")

	RemoteClientService service{IRemoteClientHostPtr()};

	std::string reason;
	success&= UNIT_TEST_CHECK(!service.isAvailable(reason));
	success&= UNIT_TEST_CHECK(!reason.empty());

	std::string error;
	success&= UNIT_TEST_CHECK(service.openInvitation(makeClientRequest(), error) == k_invalidRemoteClientInvitationId);
	success&= UNIT_TEST_CHECK(error == reason);
	success&= UNIT_TEST_CHECK(service.getInvitationIds().empty());

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_name_in_use()
{
	UNIT_TEST_BEGIN("a client waiting under a name another client holds is turned away")

	ServiceHarness harness;
	std::string error;

	const RemoteClientInvitationId firstId= harness.service.openInvitation(makeClientRequest(), error);
	harness.host->setClientName(firstId, "Jasper");
	harness.host->setState(firstId, eRemoteClientState::clientWaiting);
	harness.tick();

	// The first of a name waits for a person's answer
	success&= UNIT_TEST_CHECK(harness.host->rejectReasons.empty());
	success&= UNIT_TEST_CHECK(harness.service.isClientAwaitingAnswer(firstId));

	harness.host->setState(firstId, eRemoteClientState::connected);
	harness.tick();

	const RemoteClientInvitationId secondId= harness.service.openInvitation(makeClientRequest(), error);
	harness.host->setClientName(secondId, "Jasper");
	harness.host->setState(secondId, eRemoteClientState::clientWaiting);
	harness.tick();

	// The second is told why, and nobody is asked about it, though the host still reports
	// it as waiting
	success&= UNIT_TEST_CHECK(harness.host->rejectReasons.count(secondId) == 1);
	if (harness.host->rejectReasons.count(secondId) == 1)
	{
		success&= UNIT_TEST_CHECK(containsText(harness.host->rejectReasons[secondId], "Jasper"));
	}
	success&= UNIT_TEST_CHECK(!harness.service.isClientAwaitingAnswer(secondId));

	// Another name is not turned away
	const RemoteClientInvitationId thirdId= harness.service.openInvitation(makeClientRequest(), error);
	harness.host->setClientName(thirdId, "Mochi");
	harness.host->setState(thirdId, eRemoteClientState::clientWaiting);
	harness.tick();

	success&= UNIT_TEST_CHECK(harness.host->rejectReasons.count(thirdId) == 0);
	success&= UNIT_TEST_CHECK(harness.service.isClientAwaitingAnswer(thirdId));

	// Once the holder of the name has gone, the name is free again
	harness.host->setState(firstId, eRemoteClientState::ended, "the other end closed the link");
	harness.tick();

	const RemoteClientInvitationId fourthId= harness.service.openInvitation(makeClientRequest(), error);
	harness.host->setClientName(fourthId, "Jasper");
	harness.host->setState(fourthId, eRemoteClientState::clientWaiting);
	harness.tick();

	success&= UNIT_TEST_CHECK(harness.host->rejectReasons.count(fourthId) == 0);
	success&= UNIT_TEST_CHECK(harness.service.isClientAwaitingAnswer(fourthId));

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_texture_receiver()
{
	UNIT_TEST_BEGIN("the texture receiver holds the newest picture until it is let go")

	FakeRemoteClientHostPtr host= std::make_shared<FakeRemoteClientHost>();
	RemoteClientHostHolderPtr hostHolder= std::make_shared<RemoteClientHostHolder>();
	hostHolder->host= host;

	RemoteClientSettings settings;
	const RemoteClientInvitationId invitationId= host->openInvitation(settings);
	RemoteVideoTextureReceiver receiver(std::make_shared<RemoteClientPictureFeed>(hostHolder, invitationId),
										eRemoteClientPicturePlane::color);

	// Nothing seen yet
	uint32_t width= 0;
	uint32_t height= 0;
	success&= UNIT_TEST_CHECK(!receiver.hasFrame(-1));
	success&= UNIT_TEST_CHECK(!receiver.getFrameSize(width, height));

	// Every frame index the accessor names reads the same picture
	host->setPicture(invitationId, 64, 32, 1);
	success&= UNIT_TEST_CHECK(receiver.hasFrame(-1));
	success&= UNIT_TEST_CHECK(receiver.hasFrame(12345));
	success&= UNIT_TEST_CHECK(receiver.getFrameSize(width, height));
	success&= UNIT_TEST_CHECK(width == 64 && height == 32);

	// A discarded picture is not taken again, and its size stands
	receiver.discardFrame(-1);
	success&= UNIT_TEST_CHECK(!receiver.hasFrame(-1));
	success&= UNIT_TEST_CHECK(receiver.getFrameSize(width, height));
	success&= UNIT_TEST_CHECK(width == 64 && height == 32);

	// A newer picture replaces a held one
	host->setPicture(invitationId, 48, 24, 2);
	success&= UNIT_TEST_CHECK(receiver.hasFrame(-1));
	host->setPicture(invitationId, 80, 40, 3);
	success&= UNIT_TEST_CHECK(receiver.hasFrame(-1));
	success&= UNIT_TEST_CHECK(receiver.getFrameSize(width, height));
	success&= UNIT_TEST_CHECK(width == 80 && height == 40);

	// A closed invitation answers false everywhere, the held picture included
	host->closeInvitation(invitationId);
	success&= UNIT_TEST_CHECK(!receiver.hasFrame(-1));
	success&= UNIT_TEST_CHECK(!receiver.getFrameSize(width, height));
	success&= UNIT_TEST_CHECK(!receiver.receiveFrame(-1, 0));

	// So does a host that is gone
	RemoteVideoTextureReceiver orphanReceiver(std::make_shared<RemoteClientPictureFeed>(hostHolder, invitationId),
											  eRemoteClientPicturePlane::color);
	hostHolder->host.reset();
	success&= UNIT_TEST_CHECK(!orphanReceiver.hasFrame(-1));
	success&= UNIT_TEST_CHECK(!orphanReceiver.getFrameSize(width, height));

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_picture_invitation()
{
	UNIT_TEST_BEGIN("a picture invitation raises no client connection and its messages are dropped")

	ServiceHarness harness;
	std::string error;
	const RemoteClientInvitationId invitationId= harness.service.openInvitation(makePictureRequest(), error);
	success&= UNIT_TEST_CHECK(invitationId != k_invalidRemoteClientInvitationId);

	harness.host->setState(invitationId, eRemoteClientState::connected);
	harness.tick();
	success&= UNIT_TEST_CHECK(harness.connectEvents.empty());
	success&= UNIT_TEST_CHECK(
		!harness.service.getMessageTransport()->ownsConnection("remote-" + std::to_string(invitationId)));

	harness.host->receiveMessage(invitationId, makeRequestFrame(7, InitClientRequest::staticGetArchetype().getName()));
	harness.tick();
	success&= UNIT_TEST_CHECK(harness.initRequests.empty());
	success&= UNIT_TEST_CHECK(harness.host->getSentMessages(invitationId).empty());

	harness.host->setState(invitationId, eRemoteClientState::ended, "the other end closed the link");
	harness.tick();
	success&= UNIT_TEST_CHECK(harness.disconnectEvents.empty());

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_picture_names()
{
	UNIT_TEST_BEGIN("a picture invitation takes no part in the unique name rule")

	ServiceHarness harness;
	std::string error;

	// Two picture clients of one name both wait for a person's answer
	const RemoteClientInvitationId firstPictureId= harness.service.openInvitation(makePictureRequest(), error);
	harness.host->setClientName(firstPictureId, "Jasper");
	harness.host->setState(firstPictureId, eRemoteClientState::clientWaiting);
	harness.tick();

	const RemoteClientInvitationId secondPictureId= harness.service.openInvitation(makePictureRequest(), error);
	harness.host->setClientName(secondPictureId, "Jasper");
	harness.host->setState(secondPictureId, eRemoteClientState::clientWaiting);
	harness.tick();

	success&= UNIT_TEST_CHECK(harness.host->rejectReasons.empty());
	success&= UNIT_TEST_CHECK(harness.service.isClientAwaitingAnswer(firstPictureId));
	success&= UNIT_TEST_CHECK(harness.service.isClientAwaitingAnswer(secondPictureId));

	// A Mikan client of that name is not turned away on their account
	const RemoteClientInvitationId clientId= harness.service.openInvitation(makeClientRequest(), error);
	harness.host->setClientName(clientId, "Jasper");
	harness.host->setState(clientId, eRemoteClientState::clientWaiting);
	harness.tick();

	success&= UNIT_TEST_CHECK(harness.host->rejectReasons.empty());
	success&= UNIT_TEST_CHECK(harness.service.isClientAwaitingAnswer(clientId));

	// And a picture client is not turned away on account of a connected Mikan client
	harness.host->setState(clientId, eRemoteClientState::connected);
	harness.tick();

	const RemoteClientInvitationId thirdPictureId= harness.service.openInvitation(makePictureRequest(), error);
	harness.host->setClientName(thirdPictureId, "Jasper");
	harness.host->setState(thirdPictureId, eRemoteClientState::clientWaiting);
	harness.tick();

	success&= UNIT_TEST_CHECK(harness.host->rejectReasons.empty());
	success&= UNIT_TEST_CHECK(harness.service.isClientAwaitingAnswer(thirdPictureId));

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_request_settings()
{
	UNIT_TEST_BEGIN("an invitation's bitrate and relay choice reach the host")

	ServiceHarness harness;
	std::string error;

	RemoteClientInvitationRequest request= makePictureRequest();
	request.maxBitrateKbps= 1234;
	request.bForceRelay= true;
	success&= UNIT_TEST_CHECK(harness.service.openInvitation(request, error) != k_invalidRemoteClientInvitationId);
	success&= UNIT_TEST_CHECK(harness.host->lastSettings.maxBitrateKbps == 1234);
	success&= UNIT_TEST_CHECK(harness.host->lastSettings.bForceRelay);

	request.maxBitrateKbps= 600;
	request.bForceRelay= false;
	success&= UNIT_TEST_CHECK(harness.service.openInvitation(request, error) != k_invalidRemoteClientInvitationId);
	success&= UNIT_TEST_CHECK(harness.host->lastSettings.maxBitrateKbps == 600);
	success&= UNIT_TEST_CHECK(!harness.host->lastSettings.bForceRelay);
	// An invitation that names no secret asks for no held code
	success&= UNIT_TEST_CHECK(harness.host->lastSettings.holdSecret.empty());
	success&= UNIT_TEST_CHECK(harness.host->lastSettings.heldCode.empty());

	const std::string secret(64, 'a');
	request.holdSecret= secret;
	request.heldCode= "ABCD1234";
	success&= UNIT_TEST_CHECK(harness.service.openInvitation(request, error) != k_invalidRemoteClientInvitationId);
	success&= UNIT_TEST_CHECK(harness.host->lastSettings.holdSecret == secret);
	success&= UNIT_TEST_CHECK(harness.host->lastSettings.heldCode == "ABCD1234");

	UNIT_TEST_COMPLETE()
}

// Whether a source's request carries its kind and its definition's settings, and reaches the
// host with them
template <class t_component, class t_definition>
bool checkSourceRequest(eRemoteClientInvitationKind expectedKind, eRemoteClientStreamLayout expectedLayout)
{
	bool success= true;

	auto definition= std::make_shared<t_definition>();
	definition->setMaxBitrateKbps(1234);
	definition->setForceRelay(true);
	const std::string secret= definition->ensureLobbySecret();
	definition->setHeldLobbyCode("ABCD1234");

	auto source= std::make_shared<t_component>(MikanObjectWeakPtr());
	source->setDefinition(definition);

	const RemoteClientInvitationRequest request= source->makeInvitationRequest();
	success&= UNIT_TEST_CHECK(request.kind == expectedKind);
	success&= UNIT_TEST_CHECK(request.maxBitrateKbps == 1234);
	success&= UNIT_TEST_CHECK(request.bForceRelay);
	success&= UNIT_TEST_CHECK(secret.size() == 64);
	success&= UNIT_TEST_CHECK(request.holdSecret == secret);
	success&= UNIT_TEST_CHECK(request.heldCode == "ABCD1234");

	ServiceHarness harness;
	std::string error;
	success&= UNIT_TEST_CHECK(harness.service.openInvitation(request, error) != k_invalidRemoteClientInvitationId);
	success&= UNIT_TEST_CHECK(harness.host->lastSettings.streamLayout == expectedLayout);
	success&= UNIT_TEST_CHECK(harness.host->lastSettings.maxBitrateKbps == 1234);
	success&= UNIT_TEST_CHECK(harness.host->lastSettings.bForceRelay);
	success&= UNIT_TEST_CHECK(harness.host->lastSettings.holdSecret == secret);
	success&= UNIT_TEST_CHECK(harness.host->lastSettings.heldCode == "ABCD1234");

	return success;
}

bool remote_client_service_test_source_requests()
{
	UNIT_TEST_BEGIN("a remote source's request carries its kind, bitrate, relay choice, secret and held code")

	success&= checkSourceRequest<RemoteClientTextureSourceComponent, RemoteClientTextureSourceDefinition>(
		eRemoteClientInvitationKind::client, eRemoteClientStreamLayout::client);
	success&= checkSourceRequest<RemoteSharedTextureSourceComponent, RemoteSharedTextureSourceDefinition>(
		eRemoteClientInvitationKind::picture, eRemoteClientStreamLayout::picture);

	UNIT_TEST_COMPLETE()
}

RemoteInvitationKeeper::Observation makeObservation(bool bHasInvitation, eRemoteClientState state)
{
	RemoteInvitationKeeper::Observation observed;
	observed.bHasInvitation= bHasInvitation;
	observed.state= state;
	return observed;
}

bool remote_client_service_test_keeper_opens()
{
	UNIT_TEST_BEGIN("a kept invitation opens at once, and again a short while after one ends")

	const RemoteInvitationKeeper::Observation none= makeObservation(false, eRemoteClientState::opening);
	const RemoteInvitationKeeper::Observation opening= makeObservation(true, eRemoteClientState::opening);
	const RemoteInvitationKeeper::Observation waiting= makeObservation(true, eRemoteClientState::waitingForClient);
	const RemoteInvitationKeeper::Observation connected= makeObservation(true, eRemoteClientState::connected);
	const RemoteInvitationKeeper::Observation ended= makeObservation(true, eRemoteClientState::ended);
	RemoteInvitationKeeper keeper;

	// With the switch off nothing is asked for, whatever the invitation
	success&= UNIT_TEST_CHECK(!keeper.wantsOpen(false, true, none, 0.0));
	success&= UNIT_TEST_CHECK(!keeper.wantsOpen(false, true, ended, 1.0));

	// While opening is known to be impossible nothing is asked for, and the first moment it
	// is possible costs no wait: the project that loads before the service has started
	success&= UNIT_TEST_CHECK(!keeper.wantsOpen(true, false, none, 2.0));
	success&= UNIT_TEST_CHECK(!keeper.wantsOpen(true, false, none, 50.0));
	success&= UNIT_TEST_CHECK(keeper.wantsOpen(true, true, none, 50.1));

	// One that stands is left alone
	success&= UNIT_TEST_CHECK(!keeper.wantsOpen(true, true, opening, 50.2));
	success&= UNIT_TEST_CHECK(!keeper.wantsOpen(true, true, waiting, 51.0));
	success&= UNIT_TEST_CHECK(!keeper.wantsOpen(true, true, connected, 60.0));

	// The client leaves. Another opens after the short wait, and not before it.
	success&= UNIT_TEST_CHECK(!keeper.wantsOpen(true, true, ended, 100.0));
	success&= UNIT_TEST_CHECK(
		!keeper.wantsOpen(true, true, ended, 100.0 + RemoteInvitationKeeper::k_reopenDelaySeconds - 0.1));
	success&=
		UNIT_TEST_CHECK(keeper.wantsOpen(true, true, ended, 100.0 + RemoteInvitationKeeper::k_reopenDelaySeconds));
	success&= UNIT_TEST_CHECK(!keeper.wantsOpen(true, true, opening, 102.1));

	// The switch goes off while one stands, which closes nothing and asks for nothing after
	success&= UNIT_TEST_CHECK(!keeper.wantsOpen(false, true, waiting, 103.0));
	success&= UNIT_TEST_CHECK(!keeper.wantsOpen(false, true, ended, 104.0));
	success&= UNIT_TEST_CHECK(!keeper.wantsOpen(false, true, ended, 500.0));

	// Turned on again, it opens at once
	success&= UNIT_TEST_CHECK(keeper.wantsOpen(true, true, ended, 500.1));

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_keeper_backs_off()
{
	UNIT_TEST_BEGIN("a kept invitation that fails to open is tried at a wait that doubles to a limit")

	const RemoteInvitationKeeper::Observation none= makeObservation(false, eRemoteClientState::opening);
	const RemoteInvitationKeeper::Observation opening= makeObservation(true, eRemoteClientState::opening);
	const RemoteInvitationKeeper::Observation waiting= makeObservation(true, eRemoteClientState::waitingForClient);
	const RemoteInvitationKeeper::Observation ended= makeObservation(true, eRemoteClientState::ended);
	RemoteInvitationKeeper keeper;
	double now= 0.0;

	success&= UNIT_TEST_CHECK(keeper.wantsOpen(true, true, none, now));

	// Each invitation ends before its lobby opens, as with a relay that cannot be reached.
	// The waits run 2, 4, 8, 16, 32, 60, 60 seconds.
	double expectedWait= RemoteInvitationKeeper::k_firstRetryDelaySeconds;

	for (int attempt= 0; attempt < 7; attempt++)
	{
		success&= UNIT_TEST_CHECK(!keeper.wantsOpen(true, true, opening, now + 0.1));
		success&= UNIT_TEST_CHECK(!keeper.wantsOpen(true, true, ended, now + 1.0));
		success&= UNIT_TEST_CHECK(!keeper.wantsOpen(true, true, ended, now + 1.0 + expectedWait - 0.1));
		now+= 1.0 + expectedWait;
		success&= UNIT_TEST_CHECK(keeper.wantsOpen(true, true, ended, now));

		expectedWait= std::min(RemoteInvitationKeeper::k_maxRetryDelaySeconds, expectedWait * 2.0);
	}

	success&= UNIT_TEST_CHECK(expectedWait == RemoteInvitationKeeper::k_maxRetryDelaySeconds);

	// A lobby that opens starts the waits over
	success&= UNIT_TEST_CHECK(!keeper.wantsOpen(true, true, waiting, now + 1.0));
	success&= UNIT_TEST_CHECK(!keeper.wantsOpen(true, true, ended, now + 2.0));
	now+= 2.0 + RemoteInvitationKeeper::k_reopenDelaySeconds;
	success&= UNIT_TEST_CHECK(keeper.wantsOpen(true, true, ended, now));
	success&= UNIT_TEST_CHECK(!keeper.wantsOpen(true, true, ended, now + 0.1));
	success&= UNIT_TEST_CHECK(
		keeper.wantsOpen(true, true, ended, now + 0.1 + RemoteInvitationKeeper::k_firstRetryDelaySeconds));

	// An open that fails where it is asked for is waited on the same way, and one that ends
	// before it is ever seen standing is not opened again the next tick
	RemoteInvitationKeeper refused;

	success&= UNIT_TEST_CHECK(refused.wantsOpen(true, true, none, 0.0));
	refused.noteOpenFailed(0.0);
	success&= UNIT_TEST_CHECK(!refused.wantsOpen(true, true, none, 1.9));
	success&= UNIT_TEST_CHECK(refused.wantsOpen(true, true, none, 2.0));
	success&= UNIT_TEST_CHECK(!refused.wantsOpen(true, true, ended, 2.1));
	success&= UNIT_TEST_CHECK(!refused.wantsOpen(true, true, ended, 5.9));
	success&= UNIT_TEST_CHECK(refused.wantsOpen(true, true, ended, 6.5));

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_picture_passthrough()
{
	UNIT_TEST_BEGIN("the service hands out an open invitation's newest picture")

	ServiceHarness harness;
	std::string error;
	const RemoteClientInvitationId invitationId= harness.service.openInvitation(makePictureRequest(), error);
	harness.host->setState(invitationId, eRemoteClientState::connected);
	harness.tick();

	RemoteClientPicture picture;
	success&= UNIT_TEST_CHECK(!harness.service.takeNewestPicture(invitationId, false, 0, picture));

	harness.host->setPicture(invitationId, 4, 2, 9);
	success&= UNIT_TEST_CHECK(harness.service.takeNewestPicture(invitationId, false, 0, picture));
	success&= UNIT_TEST_CHECK(picture.width == 4 && picture.height == 2 && picture.frameIndex == 9);
	success&= UNIT_TEST_CHECK(!harness.service.takeNewestPicture(invitationId, true, 9, picture));

	success&= UNIT_TEST_CHECK(harness.service.closeInvitation(invitationId, error));
	success&= UNIT_TEST_CHECK(!harness.service.takeNewestPicture(invitationId, false, 0, picture));

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_invitation_holder()
{
	UNIT_TEST_BEGIN("an invitation holder walks its invitation from open to closed")

	ServiceHarness harness;
	RemoteClientInvitation invitation;

	// With no service there is nothing to open, and the holder says why
	success&= UNIT_TEST_CHECK(!invitation.open(nullptr, makePictureRequest()));
	success&= UNIT_TEST_CHECK(!invitation.hasInvitation());
	success&= UNIT_TEST_CHECK(!invitation.getLastError().empty());

	success&= UNIT_TEST_CHECK(invitation.open(&harness.service, makePictureRequest()));
	success&= UNIT_TEST_CHECK(invitation.hasInvitation());
	success&= UNIT_TEST_CHECK(invitation.getLastError().empty());
	const RemoteClientInvitationId firstId= invitation.getInvitationId();

	harness.host->setState(firstId, eRemoteClientState::waitingForClient);
	harness.tick();
	invitation.refresh();
	success&= UNIT_TEST_CHECK(invitation.getStatus().state == eRemoteClientState::waitingForClient);
	success&= UNIT_TEST_CHECK(!invitation.isClientAwaitingAnswer());
	success&= UNIT_TEST_CHECK(!invitation.accept());

	harness.host->setClientName(firstId, "Jasper");
	harness.host->setState(firstId, eRemoteClientState::clientWaiting);
	harness.tick();
	invitation.refresh();
	success&= UNIT_TEST_CHECK(invitation.getStatus().clientName == "Jasper");
	success&= UNIT_TEST_CHECK(invitation.isClientAwaitingAnswer());
	success&= UNIT_TEST_CHECK(invitation.accept());

	// A picture is taken once, and only a newer one after it
	harness.host->setState(firstId, eRemoteClientState::connected);
	harness.host->setPicture(firstId, 4, 2, 3);
	harness.tick();
	invitation.refresh();

	RemoteClientPicture picture;
	success&= UNIT_TEST_CHECK(invitation.takeNewestPicture(picture));
	success&= UNIT_TEST_CHECK(picture.frameIndex == 3);
	success&= UNIT_TEST_CHECK(!invitation.takeNewestPicture(picture));
	harness.host->setPicture(firstId, 4, 2, 4);
	success&= UNIT_TEST_CHECK(invitation.takeNewestPicture(picture));
	success&= UNIT_TEST_CHECK(picture.frameIndex == 4);

	// Opening again closes the invitation held before
	harness.host->setState(firstId, eRemoteClientState::ended, "the other end closed the link");
	harness.tick();
	invitation.refresh();
	success&= UNIT_TEST_CHECK(invitation.getStatus().state == eRemoteClientState::ended);

	success&= UNIT_TEST_CHECK(invitation.open(&harness.service, makePictureRequest()));
	const RemoteClientInvitationId secondId= invitation.getInvitationId();
	success&= UNIT_TEST_CHECK(secondId != firstId);
	success&= UNIT_TEST_CHECK(containsId(harness.host->closedInvitationIds, firstId));
	success&= UNIT_TEST_CHECK(!invitation.takeNewestPicture(picture));

	invitation.close();
	success&= UNIT_TEST_CHECK(!invitation.hasInvitation());
	success&= UNIT_TEST_CHECK(containsId(harness.host->closedInvitationIds, secondId));
	success&= UNIT_TEST_CHECK(invitation.getStatus().lobbyCode.empty());

	// An invitation the service closes itself is forgotten at the next refresh
	success&= UNIT_TEST_CHECK(invitation.open(&harness.service, makePictureRequest()));
	std::string error;
	success&= UNIT_TEST_CHECK(harness.service.closeInvitation(invitation.getInvitationId(), error));
	invitation.refresh();
	success&= UNIT_TEST_CHECK(!invitation.hasInvitation());

	// Letting a holder go closes its invitation
	RemoteClientInvitationId scopedId= k_invalidRemoteClientInvitationId;
	{
		RemoteClientInvitation scopedInvitation;
		success&= UNIT_TEST_CHECK(scopedInvitation.open(&harness.service, makePictureRequest()));
		scopedId= scopedInvitation.getInvitationId();
	}
	success&= UNIT_TEST_CHECK(containsId(harness.host->closedInvitationIds, scopedId));

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_stream_layout()
{
	UNIT_TEST_BEGIN("an invitation's kind names the stream layout the host opens it with")

	ServiceHarness harness;
	std::string error;

	success&= UNIT_TEST_CHECK(harness.service.openInvitation(makeClientRequest(), error)
							  != k_invalidRemoteClientInvitationId);
	success&= UNIT_TEST_CHECK(harness.host->lastSettings.streamLayout == eRemoteClientStreamLayout::client);

	success&= UNIT_TEST_CHECK(harness.service.openInvitation(makePictureRequest(), error)
							  != k_invalidRemoteClientInvitationId);
	success&= UNIT_TEST_CHECK(harness.host->lastSettings.streamLayout == eRemoteClientStreamLayout::picture);

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_client_receivers()
{
	UNIT_TEST_BEGIN("a client's color, depth and shadow receivers each read one shared picture")

	FakeRemoteClientHostPtr host= std::make_shared<FakeRemoteClientHost>();
	RemoteClientHostHolderPtr hostHolder= std::make_shared<RemoteClientHostHolder>();
	hostHolder->host= host;

	RemoteClientSettings settings;
	settings.streamLayout= eRemoteClientStreamLayout::client;
	const RemoteClientInvitationId invitationId= host->openInvitation(settings);

	RemoteClientPictureFeedPtr feed= std::make_shared<RemoteClientPictureFeed>(hostHolder, invitationId);
	RemoteVideoTextureReceiver colorReceiver(feed, eRemoteClientPicturePlane::color);
	RemoteVideoTextureReceiver depthReceiver(feed, eRemoteClientPicturePlane::depth);
	RemoteVideoTextureReceiver shadowReceiver(feed, eRemoteClientPicturePlane::shadow);

	// Each buffer gets the frame, depth and shadow at the aux size
	host->setClientPicture(invitationId, 64, 32, 1);
	success&= UNIT_TEST_CHECK(colorReceiver.hasFrame(-1));
	success&= UNIT_TEST_CHECK(depthReceiver.hasFrame(-1));
	success&= UNIT_TEST_CHECK(shadowReceiver.hasFrame(-1));

	uint32_t width= 0;
	uint32_t height= 0;
	success&= UNIT_TEST_CHECK(colorReceiver.getFrameSize(width, height) && width == 64 && height == 32);
	success&= UNIT_TEST_CHECK(depthReceiver.getFrameSize(width, height) && width == 32 && height == 16);
	success&= UNIT_TEST_CHECK(shadowReceiver.getFrameSize(width, height) && width == 32 && height == 16);

	// Color is consumed and a newer picture arrives. Depth and shadow still read the first one,
	// and color is not given the newer one ahead of them.
	colorReceiver.discardFrame(-1);
	host->setClientPicture(invitationId, 80, 40, 2);
	success&= UNIT_TEST_CHECK(!colorReceiver.hasFrame(-1));
	success&= UNIT_TEST_CHECK(depthReceiver.hasFrame(-1));
	success&= UNIT_TEST_CHECK(depthReceiver.getFrameSize(width, height) && width == 32 && height == 16);
	success&= UNIT_TEST_CHECK(shadowReceiver.hasFrame(-1));
	success&= UNIT_TEST_CHECK(shadowReceiver.getFrameSize(width, height) && width == 32 && height == 16);

	// Once every receiver has consumed it, the newer picture is taken for all three
	depthReceiver.discardFrame(-1);
	success&= UNIT_TEST_CHECK(!colorReceiver.hasFrame(-1));
	shadowReceiver.discardFrame(-1);
	success&= UNIT_TEST_CHECK(colorReceiver.hasFrame(-1));
	success&= UNIT_TEST_CHECK(colorReceiver.getFrameSize(width, height) && width == 80 && height == 40);
	success&= UNIT_TEST_CHECK(depthReceiver.hasFrame(-1));
	success&= UNIT_TEST_CHECK(depthReceiver.getFrameSize(width, height) && width == 40 && height == 20);
	success&= UNIT_TEST_CHECK(shadowReceiver.hasFrame(-1));
	success&= UNIT_TEST_CHECK(shadowReceiver.getFrameSize(width, height) && width == 40 && height == 20);

	// A receiver that has not consumed the picture holds the others back until it is let go
	{
		RemoteVideoTextureReceiver extraReceiver(feed, eRemoteClientPicturePlane::color);
		colorReceiver.discardFrame(-1);
		depthReceiver.discardFrame(-1);
		shadowReceiver.discardFrame(-1);
		host->setClientPicture(invitationId, 48, 24, 3);
		success&= UNIT_TEST_CHECK(!colorReceiver.hasFrame(-1));
	}
	success&= UNIT_TEST_CHECK(colorReceiver.hasFrame(-1));
	success&= UNIT_TEST_CHECK(colorReceiver.getFrameSize(width, height) && width == 48 && height == 24);

	// A picture with no depth or shadow gives those buffers no frame
	const RemoteClientInvitationId pictureInvitationId= host->openInvitation(RemoteClientSettings());
	RemoteClientPictureFeedPtr pictureFeed= std::make_shared<RemoteClientPictureFeed>(hostHolder, pictureInvitationId);
	RemoteVideoTextureReceiver pictureColorReceiver(pictureFeed, eRemoteClientPicturePlane::color);
	RemoteVideoTextureReceiver pictureDepthReceiver(pictureFeed, eRemoteClientPicturePlane::depth);
	host->setPicture(pictureInvitationId, 64, 32, 1);
	success&= UNIT_TEST_CHECK(pictureColorReceiver.hasFrame(-1));
	success&= UNIT_TEST_CHECK(!pictureDepthReceiver.hasFrame(-1));
	success&= UNIT_TEST_CHECK(!pictureDepthReceiver.getFrameSize(width, height));

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_paired_receivers()
{
	UNIT_TEST_BEGIN("a client whose frames say their published index is read in order, each under its own index")

	FakeRemoteClientHostPtr host= std::make_shared<FakeRemoteClientHost>();
	RemoteClientHostHolderPtr hostHolder= std::make_shared<RemoteClientHostHolder>();
	hostHolder->host= host;

	RemoteClientSettings settings;
	settings.streamLayout= eRemoteClientStreamLayout::client;
	const RemoteClientInvitationId invitationId= host->openInvitation(settings);

	RemoteClientPictureFeedPtr feed= std::make_shared<RemoteClientPictureFeed>(hostHolder, invitationId);
	RemoteVideoTextureReceiver colorReceiver(feed, eRemoteClientPicturePlane::color);
	RemoteVideoTextureReceiver depthReceiver(feed, eRemoteClientPicturePlane::depth);
	RemoteVideoTextureReceiver shadowReceiver(feed, eRemoteClientPicturePlane::shadow);
	const auto consumeAll= [&](int64_t frameIndex)
	{
		colorReceiver.discardFrame(frameIndex);
		depthReceiver.discardFrame(frameIndex);
		shadowReceiver.discardFrame(frameIndex);
	};

	// Until a picture says its index nothing is announced, and a picture that says none never is
	int64_t arrivedFrameIndex= 0;
	success&= UNIT_TEST_CHECK(!colorReceiver.announcesFrames());
	success&= UNIT_TEST_CHECK(!colorReceiver.peekArrivedFrame(arrivedFrameIndex));
	host->setClientPicture(invitationId, 64, 32, 1);
	success&= UNIT_TEST_CHECK(!colorReceiver.peekArrivedFrame(arrivedFrameIndex));
	success&= UNIT_TEST_CHECK(!colorReceiver.announcesFrames());
	success&= UNIT_TEST_CHECK(colorReceiver.hasFrame(777));
	consumeAll(777);

	// The first picture that says its index is announced under it, for every buffer
	host->addPairedClientPicture(invitationId, 64, 32, 2, 100);
	success&= UNIT_TEST_CHECK(colorReceiver.peekArrivedFrame(arrivedFrameIndex));
	success&= UNIT_TEST_CHECK(arrivedFrameIndex == 100);
	success&= UNIT_TEST_CHECK(colorReceiver.announcesFrames() && depthReceiver.announcesFrames());
	success&=
		UNIT_TEST_CHECK(colorReceiver.hasFrame(100) && depthReceiver.hasFrame(100) && shadowReceiver.hasFrame(100));

	// It is that frame and no other, so the index of a publish that crossed ahead reads nothing
	success&= UNIT_TEST_CHECK(!colorReceiver.hasFrame(101));
	success&= UNIT_TEST_CHECK(!colorReceiver.hasFrame(-1));

	// Two more arrive before it is consumed. It is not passed over for them.
	host->addPairedClientPicture(invitationId, 64, 32, 3, 101);
	host->addPairedClientPicture(invitationId, 64, 32, 4, 102);
	success&= UNIT_TEST_CHECK(colorReceiver.peekArrivedFrame(arrivedFrameIndex) && arrivedFrameIndex == 100);
	success&= UNIT_TEST_CHECK(depthReceiver.hasFrame(100));

	// Consumed, the next in order follows, and the one after it: none twice, none skipped
	consumeAll(100);
	success&= UNIT_TEST_CHECK(colorReceiver.peekArrivedFrame(arrivedFrameIndex) && arrivedFrameIndex == 101);
	success&= UNIT_TEST_CHECK(shadowReceiver.hasFrame(101) && !shadowReceiver.hasFrame(102));
	consumeAll(101);
	success&= UNIT_TEST_CHECK(colorReceiver.peekArrivedFrame(arrivedFrameIndex) && arrivedFrameIndex == 102);
	consumeAll(102);
	success&= UNIT_TEST_CHECK(!colorReceiver.peekArrivedFrame(arrivedFrameIndex));

	// A frame the client published under no index is announced as -1, a free-running frame
	host->addPairedClientPicture(invitationId, 64, 32, 5, -1);
	success&= UNIT_TEST_CHECK(colorReceiver.peekArrivedFrame(arrivedFrameIndex) && arrivedFrameIndex == -1);
	success&= UNIT_TEST_CHECK(colorReceiver.hasFrame(-1));
	consumeAll(-1);

	// A closed invitation announces nothing
	host->addPairedClientPicture(invitationId, 64, 32, 6, 103);
	host->closeInvitation(invitationId);
	success&= UNIT_TEST_CHECK(!colorReceiver.peekArrivedFrame(arrivedFrameIndex));

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_frame_event_interval()
{
	UNIT_TEST_BEGIN("a connection held to a pace of frame events is sent nothing for the frames over it")

	const std::chrono::steady_clock::time_point start= std::chrono::steady_clock::now();
	const auto at= [start](int milliseconds) { return start + std::chrono::milliseconds(milliseconds); };

	// With no interval every frame event goes
	ClientCameraEventGate openGate;
	success&= UNIT_TEST_CHECK(openGate.admitFrameEvent(0, at(0)));
	success&= UNIT_TEST_CHECK(openGate.admitFrameEvent(0, at(1)));

	// A 60 fps video's frames go about every other one: over two seconds, half of them and no
	// more than the pace allows
	ClientCameraEventGate gate;
	gate.setFrameEventPace(std::chrono::milliseconds(30), std::chrono::milliseconds(16));
	int admittedCount= 0;
	for (int frame= 0; frame < 120; ++frame)
	{
		admittedCount+= gate.admitFrameEvent(0, at(frame * 50 / 3)) ? 1 : 0;
	}
	success&= UNIT_TEST_CHECK(admittedCount >= 60 && admittedCount <= 67);

	// A 30 fps video's frames all go, one that follows a late one closely among them
	success&= UNIT_TEST_CHECK(gate.admitFrameEvent(1, at(0)));
	success&= UNIT_TEST_CHECK(gate.admitFrameEvent(1, at(47)));
	success&= UNIT_TEST_CHECK(gate.admitFrameEvent(1, at(67)));
	success&= UNIT_TEST_CHECK(gate.admitFrameEvent(1, at(100)));
	success&= UNIT_TEST_CHECK(gate.admitFrameEvent(1, at(133)));

	// But no burst gets past the pace
	success&= UNIT_TEST_CHECK(!gate.admitFrameEvent(1, at(135)));
	success&= UNIT_TEST_CHECK(!gate.admitFrameEvent(1, at(140)));

	// Each camera has its own turn
	success&= UNIT_TEST_CHECK(gate.admitFrameEvent(2, at(136)));

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_frame_lag()
{
	UNIT_TEST_BEGIN("the worst lag of a client's frames lately is what the video frame queue has to cover")

	const std::chrono::steady_clock::time_point start= std::chrono::steady_clock::now();
	const auto at= [start](int milliseconds) { return start + std::chrono::milliseconds(milliseconds); };

	// Nothing has landed
	ClientFrameLagTracker tracker;
	success&= UNIT_TEST_CHECK(!tracker.hasFrame());
	success&= UNIT_TEST_CHECK(tracker.getRecentWorstLagFrames(at(0)) == -1);
	success&= UNIT_TEST_CHECK(tracker.getNeededQueueSize(at(0)) == 0);

	// A frame that lands while its own video frame is the newest needs a queue of one
	tracker.noteFrame(0, at(0));
	success&= UNIT_TEST_CHECK(tracker.hasFrame() && tracker.getLastLagFrames() == 0);
	success&= UNIT_TEST_CHECK(tracker.getNeededQueueSize(at(0)) == 1);

	// The worst stands over the frames that follow it, whatever the last one was
	tracker.noteFrame(3, at(100));
	tracker.noteFrame(1, at(200));
	success&= UNIT_TEST_CHECK(tracker.getLastLagFrames() == 1);
	success&= UNIT_TEST_CHECK(tracker.getRecentWorstLagFrames(at(200)) == 3);
	success&= UNIT_TEST_CHECK(tracker.getNeededQueueSize(at(200)) == 4);

	// It is still the worst one window later, and gone the window after
	tracker.noteFrame(1, at(3100));
	success&= UNIT_TEST_CHECK(tracker.getRecentWorstLagFrames(at(3100)) == 3);
	tracker.noteFrame(1, at(6100));
	success&= UNIT_TEST_CHECK(tracker.getRecentWorstLagFrames(at(6100)) == 1);
	success&= UNIT_TEST_CHECK(tracker.getNeededQueueSize(at(6100)) == 2);

	// With no frame for longer than it reaches back, there is no worst
	success&= UNIT_TEST_CHECK(tracker.getRecentWorstLagFrames(at(20000)) == -1);
	success&= UNIT_TEST_CHECK(tracker.hasFrame());

	// A frame from ahead of the newest video frame is not behind it
	tracker.noteFrame(-2, at(20100));
	success&= UNIT_TEST_CHECK(tracker.getLastLagFrames() == 0);

	// A client that goes back to running free has no lag
	tracker.reset();
	success&= UNIT_TEST_CHECK(!tracker.hasFrame());
	success&= UNIT_TEST_CHECK(tracker.getNeededQueueSize(at(20200)) == 0);

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_allowed_requests()
{
	UNIT_TEST_BEGIN("a remote connection reaches the requests it needs to read the editor's state, and no others")

	ServiceHarness harness;
	const RemoteClientInvitationId invitationId= harness.openConnectedInvitation();
	const std::string connectionId= RemoteClientMessageTransport::makeConnectionId(invitationId);
	IClientMessageTransportPtr transport= harness.service.getMessageTransport();

	const std::vector<std::string> allowedMethods= {
		InitClientRequest::staticGetArchetype().getName(),
		DisposeClientRequest::staticGetArchetype().getName(),
		GetComponentListRequest::staticGetArchetype().getName(),
		GetCameraProperties::staticGetArchetype().getName(),
		AllocateCameraRenderTargetTextures::staticGetArchetype().getName(),
		PublishCameraRenderTargetTextures::staticGetArchetype().getName(),
		FreeCameraRenderTargetTextures::staticGetArchetype().getName(),
		GetAppStageInfo::staticGetArchetype().getName(),
		ComponentGetValuesRequest::staticGetArchetype().getName(),
		SystemGetValuesRequest::staticGetArchetype().getName(),
		SetPropertyNotifyMode::staticGetArchetype().getName(),
		SetLightDMXDataSubcription::staticGetArchetype().getName(),
	};
	for (const std::string& method : allowedMethods)
	{
		success&= UNIT_TEST_CHECK(transport->isMethodAllowed(connectionId, method));
	}

	success&= UNIT_TEST_CHECK(!transport->isMethodAllowed(connectionId, k_refusedMethod));
	success&= UNIT_TEST_CHECK(
		!transport->isMethodAllowed(connectionId, PropertySetValueRequest::staticGetArchetype().getName()));

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_camera_event_gate()
{
	UNIT_TEST_BEGIN("a connection that takes no frame events is sent a camera's properties only when they change")

	// A local connection takes every frame event
	ClientCameraEventGate localGate;
	success&= UNIT_TEST_CHECK(localGate.getTakesFrameEvents());

	ClientCameraEventGate remoteGate;
	remoteGate.setTakesFrameEvents(false);
	success&= UNIT_TEST_CHECK(!remoteGate.getTakesFrameEvents());

	// The first frame sends the properties, and frames that change nothing send nothing
	success&= UNIT_TEST_CHECK(remoteGate.admitPropertiesEvent(0, "properties A"));
	success&= UNIT_TEST_CHECK(!remoteGate.admitPropertiesEvent(0, "properties A"));
	success&= UNIT_TEST_CHECK(!remoteGate.admitPropertiesEvent(0, "properties A"));

	// A change sends them once
	success&= UNIT_TEST_CHECK(remoteGate.admitPropertiesEvent(0, "properties B"));
	success&= UNIT_TEST_CHECK(!remoteGate.admitPropertiesEvent(0, "properties B"));

	// Each camera is compared against its own
	success&= UNIT_TEST_CHECK(remoteGate.admitPropertiesEvent(1, "properties B"));

	// A properties event sent for its own sake counts as the last one sent
	remoteGate.notePropertiesEventSent(0, "properties C");
	success&= UNIT_TEST_CHECK(!remoteGate.admitPropertiesEvent(0, "properties C"));

	// An event that failed to serialize is never sent
	success&= UNIT_TEST_CHECK(!remoteGate.admitPropertiesEvent(2, ""));

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_file_requests()
{
	UNIT_TEST_BEGIN("a client's request for a /geometry/ file is answered with its bytes, and any other is refused")

	ServiceHarness harness;
	const std::vector<uint8_t> glbBytes= {'g', 'l', 'T', 'F', 2, 0, 0, 0};

	std::vector<int32_t> resolvedComponentIds;
	harness.service.setGeometryResolver(
		[&glbBytes, &resolvedComponentIds](eModelGeometryKind kind, int32_t componentId,
										   ModelGeometryPayload& outPayload)
		{
			resolvedComponentIds.push_back(componentId);
			if (kind != eModelGeometryKind::shape || componentId != 5)
			{
				return eModelGeometryQueryResult::notFound;
			}

			outPayload.etag= "abc";
			outPayload.glbBytes= std::make_shared<const std::vector<uint8_t>>(glbBytes);
			return eModelGeometryQueryResult::found;
		});

	const RemoteClientInvitationId invitationId= harness.openConnectedInvitation();

	// A component's geometry_url, query and all
	harness.host->requestFile(invitationId, "1", "/geometry/shape/5?v=abc");
	harness.host->requestFile(invitationId, "2", "/scripts/main.lua");
	harness.host->requestFile(invitationId, "3", "/geometry/shape/6");
	harness.tick();

	std::map<std::string, std::vector<uint8_t>>& sentFiles= harness.host->sentFiles[invitationId];
	std::map<std::string, std::string>& refusedFiles= harness.host->refusedFiles[invitationId];

	success&= UNIT_TEST_CHECK(sentFiles.size() == 1);
	success&= UNIT_TEST_CHECK(sentFiles.count("1") == 1 && sentFiles["1"] == glbBytes);
	success&= UNIT_TEST_CHECK(refusedFiles.size() == 2);
	success&= UNIT_TEST_CHECK(refusedFiles.count("2") == 1 && !refusedFiles["2"].empty());
	success&= UNIT_TEST_CHECK(refusedFiles.count("3") == 1 && !refusedFiles["3"].empty());
	// A path outside the route never reaches the resolver
	success&= UNIT_TEST_CHECK(resolvedComponentIds.size() == 2);

	// A picture invitation serves no files
	std::string error;
	const RemoteClientInvitationId pictureId= harness.service.openInvitation(makePictureRequest(), error);
	harness.host->setState(pictureId, eRemoteClientState::connected);
	harness.host->requestFile(pictureId, "4", "/geometry/shape/5");
	harness.tick();

	success&= UNIT_TEST_CHECK(harness.host->sentFiles[pictureId].empty());
	success&= UNIT_TEST_CHECK(harness.host->refusedFiles[pictureId].count("4") == 1);

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_connected_client_id()
{
	UNIT_TEST_BEGIN("a client invitation's client id is its connection's, not the sender's display name")

	ServiceHarness harness;
	std::string error;
	std::string resolvedConnectionId;
	std::string clientId;

	// What the client server would know of the connection: nothing until the client's init
	// request, then the id it gave
	harness.service.setClientIdResolver(
		[&](const std::string& connectionId)
		{
			resolvedConnectionId= connectionId;
			return clientId;
		});

	const RemoteClientInvitationId invitationId= harness.service.openInvitation(makeClientRequest(), error);
	harness.host->setClientName(invitationId, "LivingRoomPC");

	// No connection, so no client id and nothing asked
	harness.host->setState(invitationId, eRemoteClientState::clientWaiting);
	harness.tick();
	success&= UNIT_TEST_CHECK(harness.service.getConnectedClientId(invitationId).empty());
	success&= UNIT_TEST_CHECK(resolvedConnectionId.empty());

	// Connected, and the client has yet to say who it is
	harness.host->setState(invitationId, eRemoteClientState::connected);
	harness.tick();
	success&= UNIT_TEST_CHECK(harness.service.getConnectedClientId(invitationId).empty());
	success&= UNIT_TEST_CHECK(resolvedConnectionId == RemoteClientMessageTransport::makeConnectionId(invitationId));

	// The id is the one the client gave, whatever the machine that sends it is called
	clientId= "MikanStudio";
	success&= UNIT_TEST_CHECK(harness.service.getConnectedClientId(invitationId) == "MikanStudio");

	RemoteClientStatus status;
	success&= UNIT_TEST_CHECK(harness.service.getStatus(invitationId, status) && status.clientName == "LivingRoomPC");

	// Gone with the connection
	harness.host->setState(invitationId, eRemoteClientState::ended);
	harness.tick();
	success&= UNIT_TEST_CHECK(harness.service.getConnectedClientId(invitationId).empty());

	// And an invitation that was never opened has none
	success&= UNIT_TEST_CHECK(harness.service.getConnectedClientId(invitationId + 100).empty());

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_source_standing()
{
	UNIT_TEST_BEGIN("a remote source's standing follows its invitation, its link and whether pictures arrive")

	RemoteClientStatus status;

	// No invitation, whatever the status left behind says
	status.state= eRemoteClientState::connected;
	success&= UNIT_TEST_CHECK(getRemoteSourceStanding(false, status, true) == eRemoteSourceStanding::notInvited);

	status.state= eRemoteClientState::opening;
	success&= UNIT_TEST_CHECK(getRemoteSourceStanding(true, status, false) == eRemoteSourceStanding::waitingForClient);
	status.state= eRemoteClientState::waitingForClient;
	success&= UNIT_TEST_CHECK(getRemoteSourceStanding(true, status, false) == eRemoteSourceStanding::waitingForClient);
	status.state= eRemoteClientState::clientWaiting;
	success&= UNIT_TEST_CHECK(getRemoteSourceStanding(true, status, false) == eRemoteSourceStanding::clientWaiting);
	status.state= eRemoteClientState::connecting;
	success&= UNIT_TEST_CHECK(getRemoteSourceStanding(true, status, false) == eRemoteSourceStanding::connecting);

	// Connected: no picture, then pictures, then pictures over a link too slow
	status.state= eRemoteClientState::connected;
	success&= UNIT_TEST_CHECK(getRemoteSourceStanding(true, status, false) == eRemoteSourceStanding::noPicture);
	success&= UNIT_TEST_CHECK(getRemoteSourceStanding(true, status, true) == eRemoteSourceStanding::receiving);
	status.bIsLinkTooSlow= true;
	success&= UNIT_TEST_CHECK(getRemoteSourceStanding(true, status, true) == eRemoteSourceStanding::linkTooSlow);
	// A slow link with no picture yet is still no picture
	success&= UNIT_TEST_CHECK(getRemoteSourceStanding(true, status, false) == eRemoteSourceStanding::noPicture);

	status.state= eRemoteClientState::ended;
	success&= UNIT_TEST_CHECK(getRemoteSourceStanding(true, status, true) == eRemoteSourceStanding::ended);

	// A source with no invitation reports the same through the component
	auto source= std::make_shared<RemoteSharedTextureSourceComponent>(MikanObjectWeakPtr());
	source->setDefinition(std::make_shared<RemoteSharedTextureSourceDefinition>());
	success&= UNIT_TEST_CHECK(source->getStanding() == eRemoteSourceStanding::notInvited);
	success&= UNIT_TEST_CHECK(std::string(getRemoteSourceStandingName(source->getStanding())) == "not_invited");

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_frame_rate()
{
	UNIT_TEST_BEGIN("a remote source's frame rate is its received frames over a second, and none without a client")

	RemoteFrameRateMeter meter;
	success&= UNIT_TEST_CHECK(meter.getFramesPerSecond() == 0.f);

	// Ten ticks of a tenth of a second, three frames each. The first tick opens the window.
	uint64_t framesReceived= 100;
	meter.update(true, framesReceived, 0.1f);
	for (int tick= 0; tick < 9; ++tick)
	{
		framesReceived+= 3;
		meter.update(true, framesReceived, 0.1f);
	}
	// Nothing is reported before a window has closed
	success&= UNIT_TEST_CHECK(meter.getFramesPerSecond() == 0.f);

	// The tick that fills the window closes it
	framesReceived+= 3;
	meter.update(true, framesReceived, 0.11f);
	success&= UNIT_TEST_CHECK(meter.getFramesPerSecond() > 29.f && meter.getFramesPerSecond() < 31.f);

	// A stream that stops arriving reads zero a window later
	for (int tick= 0; tick < 11; ++tick)
	{
		meter.update(true, framesReceived, 0.1f);
	}
	success&= UNIT_TEST_CHECK(meter.getFramesPerSecond() == 0.f);

	// A client that leaves has no rate at once
	for (int tick= 0; tick < 11; ++tick)
	{
		framesReceived+= 6;
		meter.update(true, framesReceived, 0.1f);
	}
	success&= UNIT_TEST_CHECK(meter.getFramesPerSecond() > 50.f);
	meter.update(false, framesReceived, 0.1f);
	success&= UNIT_TEST_CHECK(meter.getFramesPerSecond() == 0.f);

	// The next client's count starts over, and is not measured against the last one's
	meter.update(true, 5, 0.1f);
	meter.update(true, 0, 0.1f);
	success&= UNIT_TEST_CHECK(meter.getFramesPerSecond() == 0.f);

	UNIT_TEST_COMPLETE()
}

template <class t_component>
bool hasFunction(const std::string& functionName)
{
	std::vector<FunctionDescriptorConstPtr> descriptors;
	t_component::getFunctionDescriptors(descriptors);

	return std::any_of(descriptors.begin(), descriptors.end(),
					   [&functionName](const FunctionDescriptorConstPtr& descriptor)
					   { return descriptor->getFunctionName() == functionName; });
}

bool remote_client_service_test_source_preview()
{
	UNIT_TEST_BEGIN("a remote source offers the settings stage, with the buffers its kind carries")

	// Both sources offer the function the settings stage opens from, beside their own four
	success&= UNIT_TEST_CHECK(
		hasFunction<RemoteSharedTextureSourceComponent>(TextureSourceComponent::k_showTextureSourceSettingsFunctionId));
	success&= UNIT_TEST_CHECK(
		hasFunction<RemoteClientTextureSourceComponent>(TextureSourceComponent::k_showTextureSourceSettingsFunctionId));
	success&= UNIT_TEST_CHECK(hasFunction<RemoteClientTextureSourceComponent>(
		RemoteInvitationTextureSourceComponent::k_openInvitationFunctionId));

	// A shared texture picture is color and alpha. A client's has depth and shadow too.
	auto pictureSource= std::make_shared<RemoteSharedTextureSourceComponent>(MikanObjectWeakPtr());
	auto clientSource= std::make_shared<RemoteClientTextureSourceComponent>(MikanObjectWeakPtr());
	success&= UNIT_TEST_CHECK(!pictureSource->getHasDepthAndShadowSources());
	success&= UNIT_TEST_CHECK(clientSource->getHasDepthAndShadowSources());
	// With no client there is no camera to keep rendering
	success&= UNIT_TEST_CHECK(clientSource->getPreviewCameraId() == INVALID_MIKAN_ID);

	const auto pictureBuffers= getOfferedDisplayBuffers(pictureSource->getHasDepthAndShadowSources());
	success&= UNIT_TEST_CHECK(pictureBuffers.size() == 2);
	success&= UNIT_TEST_CHECK(isDisplayBufferOffered(eTextureSourceDisplayBufferType::Alpha, false));
	success&= UNIT_TEST_CHECK(!isDisplayBufferOffered(eTextureSourceDisplayBufferType::Depth, false));
	success&= UNIT_TEST_CHECK(!isDisplayBufferOffered(eTextureSourceDisplayBufferType::Shadow, false));

	const auto clientBuffers= getOfferedDisplayBuffers(clientSource->getHasDepthAndShadowSources());
	success&= UNIT_TEST_CHECK(clientBuffers.size() == 4);
	success&= UNIT_TEST_CHECK(isDisplayBufferOffered(eTextureSourceDisplayBufferType::Depth, true));
	success&= UNIT_TEST_CHECK(isDisplayBufferOffered(eTextureSourceDisplayBufferType::Shadow, true));

	// Each buffer's command name reads back as the buffer, and nothing else does
	for (eTextureSourceDisplayBufferType bufferType : clientBuffers)
	{
		eTextureSourceDisplayBufferType parsed= eTextureSourceDisplayBufferType::Color;
		success&= UNIT_TEST_CHECK(tryParseDisplayBufferName(getDisplayBufferName(bufferType), parsed));
		success&= UNIT_TEST_CHECK(parsed == bufferType);
	}
	eTextureSourceDisplayBufferType unparsed= eTextureSourceDisplayBufferType::Color;
	success&= UNIT_TEST_CHECK(!tryParseDisplayBufferName("atlas", unparsed));

	UNIT_TEST_COMPLETE()
}

bool run_remote_client_service_tests()
{
	UNIT_TEST_MODULE_BEGIN("remote_client_service")
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_connect_event);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_message_dispatch);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_refused_method);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_unconnected_message_dropped);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_ended_disconnect);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_close_connected);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_unavailable);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_name_in_use);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_texture_receiver);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_picture_invitation);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_picture_names);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_request_settings);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_source_requests);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_keeper_opens);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_keeper_backs_off);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_picture_passthrough);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_invitation_holder);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_stream_layout);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_client_receivers);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_paired_receivers);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_frame_event_interval);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_frame_lag);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_allowed_requests);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_camera_event_gate);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_file_requests);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_connected_client_id);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_source_standing);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_frame_rate);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_source_preview);
	UNIT_TEST_MODULE_END()
}
