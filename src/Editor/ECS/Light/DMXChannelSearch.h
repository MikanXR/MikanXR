// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include <cstdint>
#include <vector>

// The DMX address space a fixture is placed in: E1.31 universes of 512
// channels, numbered from 1 to the highest universe sACN allows
static constexpr int k_dmxChannelsPerUniverse= 512;
static constexpr int k_dmxFirstUniverse= 1;
static constexpr int k_dmxLastUniverse= 63999;

// A run of channels a fixture sends to. A range that crosses universes
// continues into the next one at channel 1, as a pixel grid sends its data. A
// range that does not cross ends at the last channel of its universe.
struct DMXChannelRange
{
	int universe= k_dmxFirstUniverse;
	int startChannel= 1; // 1-based
	int channelCount= 0;
	bool bCrossesUniverses= false;
};

struct DMXChannelAddress
{
	uint16_t universe= k_dmxFirstUniverse;
	uint16_t startChannel= 1; // 1-based
};

// The lowest address where channelCount channels overlap none of the occupied
// ranges. The occupied ranges may be unsorted, overlap, or be empty. A range
// that may not cross universes has to fit in one. Returns false, leaving
// outAddress untouched, when no free run of that size ends at or below the
// last universe, or when a range that may not cross is longer than a universe.
// A count below 1 needs no channels and gets universe 1, channel 1.
bool findFreeDMXChannelAddress(const std::vector<DMXChannelRange>& occupiedRanges, int channelCount,
							   bool bMayCrossUniverses, DMXChannelAddress& outAddress);
