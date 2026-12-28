// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "RemoteClientModuleTests.h"
#include "unit_test.h"

#include "IRemoteClientHost.h"
#include "MikanModuleManager.h"

#include <chrono>
#include <string>
#include <thread>
#include <vector>

namespace
{
const char* k_remoteClientModuleName= "MikanRemoteClient";
// Nothing listens on the discard port of the loopback address, so the relay cannot be reached
const char* k_unreachableRelayUrl= "ws://127.0.0.1:9";
// A refused connection on Windows reports after its connect retries, about two seconds
constexpr std::chrono::seconds k_endTimeout(10);

IRemoteClientModule* loadRemoteClientModule()
{
	// The editor makes the module manager at startup, which MikanCmd does not
	if (!initMikanModuleManager())
	{
		return nullptr;
	}

	return getMikanModuleManager()->getModule<IRemoteClientModule>(k_remoteClientModuleName);
}

IRemoteClientHostPtr createRemoteClientHost()
{
	IRemoteClientModule* module= loadRemoteClientModule();
	return module != nullptr ? module->createRemoteClientHost() : IRemoteClientHostPtr();
}

RemoteClientSettings makeUnreachableSettings()
{
	RemoteClientSettings settings;
	settings.relayUrl= k_unreachableRelayUrl;
	settings.hostName= "remote_client_module_test";
	return settings;
}
} // namespace

bool remote_client_module_test_load_and_create_host()
{
	UNIT_TEST_BEGIN("load and create host")

	IRemoteClientModule* module= loadRemoteClientModule();
	success&= UNIT_TEST_CHECK(module != nullptr);
	if (module == nullptr)
	{
		UNIT_TEST_COMPLETE()
	}

	IRemoteClientHostPtr host= module->createRemoteClientHost();
	success&= UNIT_TEST_CHECK(host != nullptr);

	UNIT_TEST_COMPLETE()
}

bool remote_client_module_test_unreachable_relay_ends()
{
	UNIT_TEST_BEGIN("unreachable relay ends the invitation")

	IRemoteClientHostPtr host= createRemoteClientHost();
	success&= UNIT_TEST_CHECK(host != nullptr);
	if (host == nullptr)
	{
		UNIT_TEST_COMPLETE()
	}

	const RemoteClientInvitationId invitationId= host->openInvitation(makeUnreachableSettings());
	success&= UNIT_TEST_CHECK(invitationId != k_invalidRemoteClientInvitationId);

	bool bSawStatusChanged= false;
	RemoteClientStatus status;
	const auto deadline= std::chrono::steady_clock::now() + k_endTimeout;
	while (std::chrono::steady_clock::now() < deadline)
	{
		std::vector<RemoteClientEvent> events;
		host->pollEvents(events);
		for (const RemoteClientEvent& event : events)
		{
			if (event.invitationId == invitationId && event.type == eRemoteClientEventType::statusChanged)
			{
				bSawStatusChanged= true;
			}
		}

		if (host->getStatus(invitationId, status) && status.state == eRemoteClientState::ended && bSawStatusChanged)
		{
			break;
		}

		std::this_thread::sleep_for(std::chrono::milliseconds(20));
	}

	success&= UNIT_TEST_CHECK(host->getStatus(invitationId, status));
	success&= UNIT_TEST_CHECK(status.state == eRemoteClientState::ended);
	success&= UNIT_TEST_CHECK(!status.endReason.empty());
	success&= UNIT_TEST_CHECK(bSawStatusChanged);
	if (!status.endReason.empty())
	{
		fprintf(stdout, "      end reason: %s\n", status.endReason.c_str());
	}

	host->closeInvitation(invitationId);

	UNIT_TEST_COMPLETE()
}

bool remote_client_module_test_unknown_and_closed_ids()
{
	UNIT_TEST_BEGIN("unknown and closed invitation ids")

	IRemoteClientHostPtr host= createRemoteClientHost();
	success&= UNIT_TEST_CHECK(host != nullptr);
	if (host == nullptr)
	{
		UNIT_TEST_COMPLETE()
	}

	const RemoteClientInvitationId closedId= host->openInvitation(makeUnreachableSettings());
	host->closeInvitation(closedId);

	const RemoteClientInvitationId unknownId= closedId + 100;
	for (RemoteClientInvitationId invitationId : {unknownId, closedId, k_invalidRemoteClientInvitationId})
	{
		RemoteClientStatus status;
		success&= UNIT_TEST_CHECK(!host->getStatus(invitationId, status));
		success&= UNIT_TEST_CHECK(!host->sendMessage(invitationId, "hello"));

		RemoteClientPicture picture;
		picture.width= 7;
		picture.pixels.assign(4, 0xAB);
		success&= UNIT_TEST_CHECK(!host->takeNewestPicture(invitationId, false, 0, picture));
		success&= UNIT_TEST_CHECK(picture.width == 7 && picture.pixels.size() == 4);

		host->acceptClient(invitationId);
		host->rejectClient(invitationId, "test");
	}

	// A closed invitation reports nothing more, and its id is not given out again
	std::vector<RemoteClientEvent> events;
	host->pollEvents(events);
	for (const RemoteClientEvent& event : events)
	{
		success&= UNIT_TEST_CHECK(event.invitationId != closedId);
	}

	const RemoteClientInvitationId nextId= host->openInvitation(makeUnreachableSettings());
	success&= UNIT_TEST_CHECK(nextId != closedId);
	host->closeInvitation(nextId);

	UNIT_TEST_COMPLETE()
}

bool remote_client_module_test_close_twice()
{
	UNIT_TEST_BEGIN("close an invitation twice")

	IRemoteClientHostPtr host= createRemoteClientHost();
	success&= UNIT_TEST_CHECK(host != nullptr);
	if (host == nullptr)
	{
		UNIT_TEST_COMPLETE()
	}

	const RemoteClientInvitationId invitationId= host->openInvitation(makeUnreachableSettings());
	host->closeInvitation(invitationId);
	host->closeInvitation(invitationId);

	RemoteClientStatus status;
	success&= UNIT_TEST_CHECK(!host->getStatus(invitationId, status));

	UNIT_TEST_COMPLETE()
}

bool run_remote_client_module_tests()
{
	UNIT_TEST_MODULE_BEGIN("remote_client_module")
	UNIT_TEST_MODULE_CALL_TEST(remote_client_module_test_load_and_create_host);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_module_test_unreachable_relay_ends);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_module_test_unknown_and_closed_ids);
	UNIT_TEST_MODULE_CALL_TEST(remote_client_module_test_close_twice);

	// Every host made above is gone, so the plugin can be unloaded
	if (IRemoteClientModule* module= loadRemoteClientModule())
	{
		getMikanModuleManager()->disposeModule(module);
	}
	UNIT_TEST_MODULE_END()
}
