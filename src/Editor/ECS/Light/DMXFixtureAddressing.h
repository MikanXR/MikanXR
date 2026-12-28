// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "DMXChannelSearch.h"
#include "LightSystemFwd.h"
#include "ObjectSystemFwd.h"

#include <vector>

// The channels a fixture sends to: a pixel grid's whole stream, continuing
// into the next universes as the grid sends it, and a spot light's channels
// within its own universe
DMXChannelRange getFixtureChannelRange(const DMXFixtureComponentDefinition& definition);

// The channel ranges of every spot light and pixel grid of the project, on any
// stage, disabled ones included
void gatherProjectFixtureChannelRanges(ProjectManagerPtr projectManager, std::vector<DMXChannelRange>& outRanges);

// Moves the fixture to the first address where its channels overlap none of
// the occupied ranges. A pixel grid may cross universes and a spot light may
// not. When nothing fits, the address stays as it was and this returns false.
bool assignFirstFreeDMXAddress(const std::vector<DMXChannelRange>& occupiedRanges,
							   DMXFixtureComponentDefinition& definition);
