#include "RemoteClientServiceTests.h"
#include "unit_test.h"

#include "CameraComponent.h"
#include "CameraObjectSystem.h"
#include "InterprocessMessageServerMux.h"
#include "JsonRpc.h"
#include "MikanCameraRequests.h"
#include "MikanClientRequests.h"
#include "MikanPropertyRequests.h"
#include "RemoteClientMessageTransport.h"
#include "RemoteClientService.h"
#include "RemoteVideoTextureReceiver.h"
#include "ServerResponseHelpers.h"
#include "Version.h"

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

private:
	RemoteClientInvitationId m_nextInvitationId= 1;
	std::map<RemoteClientInvitationId, Invitation> m_invitations;
	std::vector<RemoteClientEvent> m_pendingEvents;
};
using FakeRemoteClientHostPtr= std::shared_ptr<FakeRemoteClientHost>;

const std::string k_refusedMethod= "RemoteClientServiceTestRefusedRequest";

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
		const RemoteClientInvitationId invitationId= service.openInvitation(false, error);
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

// The frames the MikanTap app sends, byte for byte. A change that breaks one of these cases
// breaks every tap already deployed.
const std::string k_tapInitClientFrame=
	R"({"jsonrpc":"2.0","method":"InitClientRequest","params":{"clientInfo":{"clientId":"MikanTap-Studio","engineName":"Spout2","engineVersion":"2.007h","applicationName":"MikanTap","applicationVersion":"1","xrDeviceName":"","graphicsAPI":"UNKNOWN","supportsRGB24":false,"supportsRGBA32":true,"supportsBGRA32":false,"supportsDepth":false}},"id":1})";
const std::string k_tapGetComponentListFrame=
	R"({"jsonrpc":"2.0","method":"GetComponentListRequest","params":{"ownerSystem":"CameraObjectSystem","componentClassName":"CameraComponent"},"id":2})";
const std::string k_tapGetCameraPropertiesFrame=
	R"({"jsonrpc":"2.0","method":"GetCameraProperties","params":{"camera_id":0},"id":3})";
const std::string k_tapAllocateFrame=
	R"({"jsonrpc":"2.0","method":"AllocateCameraRenderTargetTextures","params":{"camera_id":0,"descriptor":{"color_buffer_type":"RGBA32","depth_buffer_type":"NODEPTH","shadow_buffer_type":"NOSHADOW","width":1280,"height":720,"aux_width":0,"aux_height":0,"graphicsAPI":"UNKNOWN"}},"id":4})";
const std::string k_tapPublishFrame=
	R"({"jsonrpc":"2.0","method":"PublishCameraRenderTargetTextures","params":{"camera_id":0,"frame_index":-1},"id":5})";
const std::string k_tapFreeFrame=
	R"({"jsonrpc":"2.0","method":"FreeCameraRenderTargetTextures","params":{"camera_id":0},"id":6})";
const std::string k_tapDisposeClientFrame=
	R"({"jsonrpc":"2.0","method":"DisposeClientRequest","params":{"clientId":"MikanTap-Studio"},"id":7})";

// Reads a tap frame as the server does: the JSON-RPC envelope, the remote transport's allowed
// set, and the request struct's strict deserializer over the params
template <typename t_request>
bool readTapFrame(const std::string& frameText, int expectedId, t_request& outRequest)
{
	JsonRpcFrame frame;
	bool bRead= UNIT_TEST_CHECK(JsonRpc::parseIncoming(frameText, frame) == eJsonRpcFrameKind::request);
	bRead&= UNIT_TEST_CHECK(frame.request.method == t_request::staticGetArchetype().getName());
	bRead&= UNIT_TEST_CHECK(frame.request.id.has_value() && *frame.request.id == expectedId);

	RemoteClientService service(std::make_shared<FakeRemoteClientHost>());
	bRead&= UNIT_TEST_CHECK(service.getMessageTransport()->isMethodAllowed("remote-1", frame.request.method));

	bRead&= UNIT_TEST_CHECK(frame.request.params.is_object());
	bRead&= UNIT_TEST_CHECK(readTypedRequest(frame.request.params.dump(), outRequest));
	return bRead;
}
} // namespace

bool remote_client_service_test_connect_event()
{
	UNIT_TEST_BEGIN("a connected invitation raises one connect event for its connection")

	ServiceHarness harness;
	std::string error;
	const RemoteClientInvitationId invitationId= harness.service.openInvitation(false, error);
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
	const RemoteClientInvitationId invitationId= harness.service.openInvitation(false, error);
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
	success&= UNIT_TEST_CHECK(service.openInvitation(false, error) == k_invalidRemoteClientInvitationId);
	success&= UNIT_TEST_CHECK(error == reason);
	success&= UNIT_TEST_CHECK(service.getInvitationIds().empty());

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_name_in_use()
{
	UNIT_TEST_BEGIN("a client waiting under a name another client holds is turned away")

	ServiceHarness harness;
	std::string error;

	const RemoteClientInvitationId firstId= harness.service.openInvitation(false, error);
	harness.host->setClientName(firstId, "Jasper");
	harness.host->setState(firstId, eRemoteClientState::clientWaiting);
	harness.tick();

	// The first of a name waits for a person's answer
	success&= UNIT_TEST_CHECK(harness.host->rejectReasons.empty());
	success&= UNIT_TEST_CHECK(harness.service.isClientAwaitingAnswer(firstId));

	harness.host->setState(firstId, eRemoteClientState::connected);
	harness.tick();

	const RemoteClientInvitationId secondId= harness.service.openInvitation(false, error);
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
	const RemoteClientInvitationId thirdId= harness.service.openInvitation(false, error);
	harness.host->setClientName(thirdId, "Mochi");
	harness.host->setState(thirdId, eRemoteClientState::clientWaiting);
	harness.tick();

	success&= UNIT_TEST_CHECK(harness.host->rejectReasons.count(thirdId) == 0);
	success&= UNIT_TEST_CHECK(harness.service.isClientAwaitingAnswer(thirdId));

	// Once the holder of the name has gone, the name is free again
	harness.host->setState(firstId, eRemoteClientState::ended, "the other end closed the link");
	harness.tick();

	const RemoteClientInvitationId fourthId= harness.service.openInvitation(false, error);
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

bool remote_client_service_test_tap_init_client()
{
	UNIT_TEST_BEGIN("MikanTap's InitClientRequest frame reads into its request")

	InitClientRequest request;
	success&= UNIT_TEST_CHECK(readTapFrame(k_tapInitClientFrame, 1, request));
	success&= UNIT_TEST_CHECK(std::string(request.clientInfo.clientId.getUtf8Value()) == "MikanTap-Studio");
	success&= UNIT_TEST_CHECK(request.clientInfo.supportsRGBA32);
	success&= UNIT_TEST_CHECK(!request.clientInfo.supportsDepth);

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_tap_get_component_list()
{
	UNIT_TEST_BEGIN("MikanTap's GetComponentListRequest frame names the camera system and component")

	GetComponentListRequest request;
	success&= UNIT_TEST_CHECK(readTapFrame(k_tapGetComponentListFrame, 2, request));
	success&=
		UNIT_TEST_CHECK(std::string(request.ownerSystem.getUtf8Value()) == CameraObjectSystem::k_objectSystemClassName);
	success&= UNIT_TEST_CHECK(std::string(request.componentClassName.getUtf8Value())
							  == CameraComponent::k_componentClassName);

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_tap_get_camera_properties()
{
	UNIT_TEST_BEGIN("MikanTap's GetCameraProperties frame reads into its request")

	GetCameraProperties request;
	success&= UNIT_TEST_CHECK(readTapFrame(k_tapGetCameraPropertiesFrame, 3, request));
	success&= UNIT_TEST_CHECK(request.camera_id == 0);

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_tap_allocate()
{
	UNIT_TEST_BEGIN("MikanTap's AllocateCameraRenderTargetTextures frame reads into its request")

	AllocateCameraRenderTargetTextures request;
	success&= UNIT_TEST_CHECK(readTapFrame(k_tapAllocateFrame, 4, request));
	success&= UNIT_TEST_CHECK(request.camera_id == 0);
	success&= UNIT_TEST_CHECK(request.descriptor.color_buffer_type == MikanColorBuffer_RGBA32);
	success&= UNIT_TEST_CHECK(request.descriptor.depth_buffer_type == MikanDepthBuffer_NODEPTH);
	success&= UNIT_TEST_CHECK(request.descriptor.shadow_buffer_type == MikanShadowBuffer_NOSHADOW);
	success&= UNIT_TEST_CHECK(request.descriptor.width == 1280);
	success&= UNIT_TEST_CHECK(request.descriptor.height == 720);

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_tap_publish()
{
	UNIT_TEST_BEGIN("MikanTap's PublishCameraRenderTargetTextures frame reads into its request")

	PublishCameraRenderTargetTextures request;
	success&= UNIT_TEST_CHECK(readTapFrame(k_tapPublishFrame, 5, request));
	success&= UNIT_TEST_CHECK(request.camera_id == 0);
	success&= UNIT_TEST_CHECK(request.frame_index == -1);

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_tap_free()
{
	UNIT_TEST_BEGIN("MikanTap's FreeCameraRenderTargetTextures frame reads into its request")

	FreeCameraRenderTargetTextures request;
	success&= UNIT_TEST_CHECK(readTapFrame(k_tapFreeFrame, 6, request));
	success&= UNIT_TEST_CHECK(request.camera_id == 0);

	UNIT_TEST_COMPLETE()
}

bool remote_client_service_test_tap_dispose_client()
{
	UNIT_TEST_BEGIN("MikanTap's DisposeClientRequest frame reads into its request")

	DisposeClientRequest request;
	success&= UNIT_TEST_CHECK(readTapFrame(k_tapDisposeClientFrame, 7, request));
	success&= UNIT_TEST_CHECK(std::string(request.clientId.getUtf8Value()) == "MikanTap-Studio");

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
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_tap_init_client);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_tap_get_component_list);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_tap_get_camera_properties);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_tap_allocate);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_tap_publish);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_tap_free);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_service_test_tap_dispose_client);
	UNIT_TEST_MODULE_END()
}
