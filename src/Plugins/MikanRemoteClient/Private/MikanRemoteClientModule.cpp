// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "MikanRemoteClientModule.h"
#include "RemoteClientHost.h"

#include "Logger.h"

#include <rtc/global.hpp>

#include <chrono>
#include <future>

namespace
{
// How long shutdown waits for libdatachannel's own threads to stop
constexpr std::chrono::seconds k_networkCleanupTimeout(5);
} // namespace

class MikanRemoteClientModule final : public IRemoteClientModule
{
public:
	MikanRemoteClientModule()= default;
	~MikanRemoteClientModule() override { MikanRemoteClientModule::shutdown(); }

	bool startup() override
	{
		MIKAN_LOG_INFO("MikanRemoteClient") << "Initializing MikanRemoteClient";
		m_bIsStarted= true;
		return true;
	}

	// The module is freed before its DLL is unloaded, which unloads datachannel.dll with it, so
	// libdatachannel's threads have to be stopped first. Every host has to be gone by then.
	void shutdown() override
	{
		if (!m_bIsStarted)
		{
			return;
		}

		m_bIsStarted= false;
		if (rtc::Cleanup().wait_for(k_networkCleanupTimeout) != std::future_status::ready)
		{
			MIKAN_LOG_WARNING("MikanRemoteClient") << "libdatachannel did not finish cleaning up";
		}
	}

	IRemoteClientHostPtr createRemoteClientHost() override { return std::make_shared<RemoteClientHost>(); }

private:
	bool m_bIsStarted= false;
};

// C-API
IRemoteClientModule* AllocatePluginModule() { return new MikanRemoteClientModule(); }

void FreePluginModule(IRemoteClientModule* module) { delete module; }
