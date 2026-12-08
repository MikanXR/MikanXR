#include "RemoteClientServiceTests.h"
#include "unit_test.h"

#include "InterprocessMessageServerMux.h"
#include "MikanClientRequests.h"
#include "RemoteClientInvitation.h"
#include "RemoteClientMessageTransport.h"
#include "RemoteClientService.h"
#include "RemoteInvitationKeeper.h"
#include "RemoteVideoTextureReceiver.h"
#include "ServerResponseHelpers.h"
#include "Version.h"

#include <algorithm>
#include <map>
#include <memory>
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

	bool takeNewestPicture(RemoteClientInvitationId invitationId, bool bHasLastFrameIndex, uint32_t lastFrameIndex,
						   RemoteClientPicture& outPicture) override
	{
		auto it= m_invitations.find(invitationId);
		if (it == m_invitations.end() || !it->second.bHasPicture)
			return false;

		if (bHasLastFrameIndex && it->second.picture.frameIndex <= lastFrameIndex)
			return false;

		outPicture= it->second.picture;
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

	void setPicture(RemoteClientInvitationId invitationId, uint32_t width, uint32_t height, uint32_t frameIndex)
	{
		Invitation& invitation= m_invitations[invitationId];
		invitation.bHasPicture= true;
		invitation.picture.width= width;
		invitation.picture.height= height;
		invitation.picture.frameIndex= frameIndex;
		invitation.picture.pixels.assign((size_t)width * height * 4, 0x80);
	}

	const std::vector<std::string>& getSentMessages(RemoteClientInvitationId invitationId)
	{
		return m_invitations[invitationId].sentMessages;
	}

	std::vector<RemoteClientInvitationId> closedInvitationIds;
	std::map<RemoteClientInvitationId, std::string> rejectReasons;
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
	RemoteVideoTextureReceiver receiver(hostHolder, invitationId);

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
	RemoteVideoTextureReceiver orphanReceiver(hostHolder, invitationId);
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
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_keeper_opens);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_keeper_backs_off);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_picture_passthrough);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_invitation_holder);
	UNIT_TEST_MODULE_END()
}
