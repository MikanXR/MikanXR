#include "ServiceAdvertiser.h"

#include <algorithm>
#include <sstream>

// The parts of the advertisement that are the same on every platform: what the service is
// called and what its record says. The registration itself is per platform.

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
