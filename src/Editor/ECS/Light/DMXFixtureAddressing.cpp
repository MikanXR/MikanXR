// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#include "DMXFixtureAddressing.h"
#include "DMXFixtureComponent.h"
#include "Logger.h"
#include "ProjectManager.h"
#include "RGBPixelGridComponent.h"
#include "RGBPixelGridSystem.h"
#include "RGBSpotLightComponent.h"
#include "RGBSpotLightSystem.h"

DMXChannelRange getFixtureChannelRange(const DMXFixtureComponentDefinition& definition)
{
	DMXChannelRange range= {};
	range.universe= definition.getDMXUniverse();
	range.startChannel= definition.getDMXStartChannel();

	const auto* gridDefinition= dynamic_cast<const RGBPixelGridDefinition*>(&definition);
	if (gridDefinition != nullptr)
	{
		// What the grid sends, which the stored channel count can trail
		range.channelCount= gridDefinition->getTotalChannels();
		range.bCrossesUniverses= true;
	}
	else if (dynamic_cast<const RGBSpotLightDefinition*>(&definition) != nullptr)
	{
		range.channelCount= RGBSpotLightDefinition::k_dmxChannelCount;
		range.bCrossesUniverses= false;
	}
	else
	{
		range.channelCount= definition.getDMXChannelCount();
		range.bCrossesUniverses= false;
	}

	return range;
}

void gatherProjectFixtureChannelRanges(ProjectManagerPtr projectManager, std::vector<DMXChannelRange>& outRanges)
{
	outRanges.clear();
	if (!projectManager)
		return;

	auto spotLightSystem= projectManager->getSystemOfType<RGBSpotLightSystem>();
	if (spotLightSystem)
	{
		for (const auto& lightPair : spotLightSystem->getComponentMap())
		{
			RGBSpotLightComponentPtr light= lightPair.second.lock();
			if (light && light->getRGBSpotLightDefinition())
				outRanges.push_back(getFixtureChannelRange(*light->getRGBSpotLightDefinition()));
		}
	}

	auto pixelGridSystem= projectManager->getSystemOfType<RGBPixelGridSystem>();
	if (pixelGridSystem)
	{
		for (const auto& gridPair : pixelGridSystem->getComponentMap())
		{
			RGBPixelGridComponentPtr grid= gridPair.second.lock();
			if (grid && grid->getRGBPixelGridDefinitionConst())
				outRanges.push_back(getFixtureChannelRange(*grid->getRGBPixelGridDefinitionConst()));
		}
	}
}

bool assignFirstFreeDMXAddress(const std::vector<DMXChannelRange>& occupiedRanges,
							   DMXFixtureComponentDefinition& definition)
{
	const DMXChannelRange wantedRange= getFixtureChannelRange(definition);

	DMXChannelAddress address= {};
	if (!findFreeDMXChannelAddress(occupiedRanges, wantedRange.channelCount, wantedRange.bCrossesUniverses, address))
	{
		MIKAN_LOG_WARNING("assignFirstFreeDMXAddress")
			<< "No free run of " << wantedRange.channelCount << " DMX channels, keeping universe "
			<< definition.getDMXUniverse() << " channel " << definition.getDMXStartChannel();
		return false;
	}

	definition.setDMXUniverse(address.universe);
	definition.setDMXStartChannel(address.startChannel);
	return true;
}
