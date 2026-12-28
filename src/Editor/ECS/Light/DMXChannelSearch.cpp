// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "DMXChannelSearch.h"

#include <algorithm>
#include <utility>

namespace
{
// Channels counted from 0 at universe 1, channel 1, so a range that crosses
// universes is one contiguous run
using ChannelSpan= std::pair<int64_t, int64_t>; // [begin, end)

ChannelSpan toAbsoluteSpan(const DMXChannelRange& range)
{
	const int64_t begin=
		(int64_t)(range.universe - k_dmxFirstUniverse) * k_dmxChannelsPerUniverse + (int64_t)(range.startChannel - 1);
	int64_t count= range.channelCount;
	if (!range.bCrossesUniverses)
	{
		// A fixture that stays in its universe drops what would run past its end
		const int64_t slotInUniverse=
			((begin % k_dmxChannelsPerUniverse) + k_dmxChannelsPerUniverse) % k_dmxChannelsPerUniverse;
		count= std::min(count, (int64_t)k_dmxChannelsPerUniverse - slotInUniverse);
	}

	return {begin, begin + count};
}
} // namespace

bool findFreeDMXChannelAddress(const std::vector<DMXChannelRange>& occupiedRanges, int channelCount,
							   bool bMayCrossUniverses, DMXChannelAddress& outAddress)
{
	if (channelCount < 1)
	{
		outAddress= DMXChannelAddress();
		return true;
	}

	if (!bMayCrossUniverses && channelCount > k_dmxChannelsPerUniverse)
		return false;

	std::vector<ChannelSpan> occupiedSpans;
	occupiedSpans.reserve(occupiedRanges.size());
	for (const DMXChannelRange& range : occupiedRanges)
	{
		if (range.channelCount < 1)
			continue;

		const ChannelSpan span= toAbsoluteSpan(range);
		if (span.second > span.first)
			occupiedSpans.push_back(span);
	}
	std::sort(occupiedSpans.begin(), occupiedSpans.end());

	const int64_t addressSpaceEnd=
		(int64_t)(k_dmxLastUniverse - k_dmxFirstUniverse + 1) * (int64_t)k_dmxChannelsPerUniverse;

	// Sorted by begin, so every span that can block a candidate at or after
	// the previous one is still ahead of spanIndex
	int64_t candidate= 0;
	size_t spanIndex= 0;
	while (true)
	{
		if (!bMayCrossUniverses)
		{
			const int64_t slotInUniverse= candidate % k_dmxChannelsPerUniverse;
			if (slotInUniverse + channelCount > k_dmxChannelsPerUniverse)
				candidate+= k_dmxChannelsPerUniverse - slotInUniverse;
		}

		const int64_t candidateEnd= candidate + channelCount;
		if (candidateEnd > addressSpaceEnd)
			return false;

		// Skip spans that end at or before the candidate
		while (spanIndex < occupiedSpans.size() && occupiedSpans[spanIndex].second <= candidate)
			++spanIndex;

		// Look for the first span that overlaps [candidate, candidateEnd)
		bool bBlocked= false;
		int64_t blockedUntil= candidate;
		for (size_t i= spanIndex; i < occupiedSpans.size() && occupiedSpans[i].first < candidateEnd; ++i)
		{
			if (occupiedSpans[i].second > candidate)
			{
				bBlocked= true;
				blockedUntil= std::max(blockedUntil, occupiedSpans[i].second);
			}
		}

		if (!bBlocked)
			break;

		candidate= blockedUntil;
	}

	outAddress.universe= (uint16_t)(k_dmxFirstUniverse + candidate / k_dmxChannelsPerUniverse);
	outAddress.startChannel= (uint16_t)(candidate % k_dmxChannelsPerUniverse + 1);
	return true;
}
