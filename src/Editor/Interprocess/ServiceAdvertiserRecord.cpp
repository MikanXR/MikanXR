// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "ServiceAdvertiser.h"
#include "App.h"
#include "AppSettingsConfig.h"
#include "ARKitVideoSourceSystem.h"
#include "InterprocessMessageServerInterface.h"
#include "MainWindow.h"
#include "ProjectManager.h"

#include <algorithm>
#include <sstream>

// The parts of the advertisement that are the same on every platform: what the service is
// called, what its record says, and what the editor's settings ask to have advertised.
// The registration itself is per platform.

const char* ServiceAdvertiser::k_serviceType= "_mikanxr._tcp";

ServiceAdvertiser::TxtRecord ServiceAdvertiser::buildTxtRecord(const std::vector<int>& arkitBasePorts,
															   int websocketPort)
{
	std::vector<int> sortedPorts= arkitBasePorts;
	std::sort(sortedPorts.begin(), sortedPorts.end());
	sortedPorts.erase(std::unique(sortedPorts.begin(), sortedPorts.end()), sortedPorts.end());

	std::ostringstream portList;
	for (size_t index= 0; index < sortedPorts.size(); ++index)
	{
		if (index > 0)
			portList << ",";
		portList << sortedPorts[index];
	}

	TxtRecord record;
	record.emplace_back("txtvers", std::to_string(k_txtVersion));
	record.emplace_back("arkit", portList.str());
	record.emplace_back("ws", std::to_string(websocketPort));
	return record;
}

std::string ServiceAdvertiser::buildInstanceLabel(const std::string& computerName)
{
	return "MikanXR (" + computerName + ")";
}

ServiceAdvertiser::AdvertisedState ServiceAdvertiser::gatherDesiredState() const
{
	AdvertisedState state;

	AppSettingsConfigPtr appSettings= m_ownerWindow->getOwnerApp()->getAppSettings();
	state.bEnabled= appSettings->getHttpServerAllowRemote();
	if (!state.bEnabled)
		return state;

	state.httpPort= appSettings->getHttpServerPort();
	state.websocketPort= WEBSOCKET_SERVER_PORT_NUMBER;

	ProjectManagerPtr projectManager= m_ownerWindow->getProjectManager();
	ARKitVideoSourceSystemPtr arkitSystem=
		projectManager ? projectManager->getSystemOfType<ARKitVideoSourceSystem>() : nullptr;
	if (arkitSystem)
	{
		for (const auto& entry : arkitSystem->getComponentMap())
		{
			ARKitVideoSourceComponentPtr source= entry.second.lock();
			if (source)
				state.arkitBasePorts.push_back(source->getARKitVideoSourceDefinition()->getBasePort());
		}
	}
	std::sort(state.arkitBasePorts.begin(), state.arkitBasePorts.end());

	return state;
}
