// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "NetworkVideoSourceSystemTests.h"
#include "unit_test.h"

#include "MikanModuleManager.h"
#include "NetworkVideoSourceSystem.h"

#include <chrono>
#include <memory>
#include <thread>

namespace
{
using eManagerState= NetworkVideoSourceSystem::eNetworkVideoManagerState;

constexpr std::chrono::seconds k_managerLoadTimeout(30);

NetworkVideoSourceSystemPtr createNetworkVideoSourceSystem()
{
	// The editor makes the module manager at startup, which MikanCmd does not
	if (!initMikanModuleManager())
	{
		return NetworkVideoSourceSystemPtr();
	}

	return std::make_shared<NetworkVideoSourceSystem>(ProjectManagerPtr());
}

bool waitForManagerLoad(NetworkVideoSourceSystem& system)
{
	const auto deadline= std::chrono::steady_clock::now() + k_managerLoadTimeout;
	while (system.isLoading() && std::chrono::steady_clock::now() < deadline)
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
		system.update(0.01f);
	}

	const eManagerState state= system.getNetworkVideoManagerState();
	return state == eManagerState::ready || state == eManagerState::failed;
}
} // namespace

bool network_video_source_system_test_dispose_during_load()
{
	UNIT_TEST_BEGIN("a project switch during the plugin load")

	NetworkVideoSourceSystemPtr system= createNetworkVideoSourceSystem();
	success&= UNIT_TEST_CHECK(system != nullptr);
	if (system == nullptr)
	{
		UNIT_TEST_COMPLETE()
	}

	system->update(0.01f);
	const eManagerState stateBeforeDispose= system->getNetworkVideoManagerState();
	success&= UNIT_TEST_CHECK(stateBeforeDispose != eManagerState::uninitialized);

	system->dispose();
	success&= UNIT_TEST_CHECK(system->getNetworkVideoManagerState() == stateBeforeDispose);

	system->update(0.01f);
	success&= UNIT_TEST_CHECK(waitForManagerLoad(*system));

	const bool bIsReady= system->getNetworkVideoManagerState() == eManagerState::ready;
	success&= UNIT_TEST_CHECK((system->getNetworkVideoDeviceManager() != nullptr) == bIsReady);

	UNIT_TEST_COMPLETE()
}

bool network_video_source_system_test_dispose_after_load()
{
	UNIT_TEST_BEGIN("a project switch after the plugin load")

	NetworkVideoSourceSystemPtr system= createNetworkVideoSourceSystem();
	success&= UNIT_TEST_CHECK(system != nullptr);
	if (system == nullptr)
	{
		UNIT_TEST_COMPLETE()
	}

	system->update(0.01f);
	success&= UNIT_TEST_CHECK(waitForManagerLoad(*system));
	const eManagerState loadedState= system->getNetworkVideoManagerState();
	const INetworkVideoDeviceManagerPtr loadedManager= system->getNetworkVideoDeviceManager();

	system->dispose();
	system->update(0.01f);
	success&= UNIT_TEST_CHECK(system->getNetworkVideoManagerState() == loadedState);
	success&= UNIT_TEST_CHECK(system->getNetworkVideoDeviceManager() == loadedManager);

	UNIT_TEST_COMPLETE()
}

bool network_video_source_system_test_destroy_during_load()
{
	UNIT_TEST_BEGIN("the editor closing during the plugin load")

	NetworkVideoSourceSystemPtr system= createNetworkVideoSourceSystem();
	success&= UNIT_TEST_CHECK(system != nullptr);
	if (system == nullptr)
	{
		UNIT_TEST_COMPLETE()
	}

	const std::weak_ptr<NetworkVideoSourceSystem> weakSystem= system;
	system->update(0.01f);
	system->dispose();
	system= nullptr;
	success&= UNIT_TEST_CHECK(weakSystem.expired());

	UNIT_TEST_COMPLETE()
}

bool run_network_video_source_system_tests()
{
	UNIT_TEST_MODULE_BEGIN("network_video_source_system")
	UNIT_TEST_MODULE_CALL_TEST(network_video_source_system_test_dispose_during_load);
	UNIT_TEST_MODULE_CALL_TEST(network_video_source_system_test_dispose_after_load);
	UNIT_TEST_MODULE_CALL_TEST(network_video_source_system_test_destroy_during_load);
	UNIT_TEST_MODULE_END()
}
