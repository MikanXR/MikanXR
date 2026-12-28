// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include <cstdint>
#include <vector>

// Ties a frame of a stem to a time: the steady clock while recording, plate time in a shot's manifest
struct AudioStemAnchor
{
	int64_t frameIndex= 0;
	int64_t timeUs= 0;
};

// A plate frame's capture time on the steady clock and its time in the take
struct AudioPlateRecord
{
	int64_t captureTimestampUs= 0;
	int64_t timeUs= 0;
};

// Maps each anchor's steady time to plate time by linear interpolation between the
// neighbouring records, which are sorted by capture time. Past either end the nearest
// segment's slope carries on, and a single record maps with slope 1. No records maps
// nothing, so the result is empty.
std::vector<AudioStemAnchor> convertAnchorsToPlateTime(const std::vector<AudioStemAnchor>& steadyAnchors,
													   const std::vector<AudioPlateRecord>& plateRecords);
