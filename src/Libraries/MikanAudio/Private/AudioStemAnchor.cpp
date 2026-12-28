// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "AudioStemAnchor.h"

#include <algorithm>
#include <cmath>

std::vector<AudioStemAnchor> convertAnchorsToPlateTime(const std::vector<AudioStemAnchor>& steadyAnchors,
													   const std::vector<AudioPlateRecord>& plateRecords)
{
	std::vector<AudioStemAnchor> plateAnchors;
	if (plateRecords.empty())
		return plateAnchors;

	plateAnchors.reserve(steadyAnchors.size());
	for (const AudioStemAnchor& steadyAnchor : steadyAnchors)
	{
		const int64_t steadyUs= steadyAnchor.timeUs;

		size_t segmentStart= 0;
		if (plateRecords.size() >= 2)
		{
			// The first record later than the anchor ends its segment, held to the first and last segments
			const auto laterRecord= std::upper_bound(plateRecords.begin(), plateRecords.end(), steadyUs,
													 [](int64_t timeUs, const AudioPlateRecord& record)
													 { return timeUs < record.captureTimestampUs; });
			const size_t laterIndex= static_cast<size_t>(laterRecord - plateRecords.begin());
			segmentStart= std::min(laterIndex == 0 ? 0 : laterIndex - 1, plateRecords.size() - 2);
		}

		const AudioPlateRecord& startRecord= plateRecords[segmentStart];
		double slope= 1.0;
		if (segmentStart + 1 < plateRecords.size())
		{
			const AudioPlateRecord& endRecord= plateRecords[segmentStart + 1];
			const int64_t captureSpanUs= endRecord.captureTimestampUs - startRecord.captureTimestampUs;
			if (captureSpanUs > 0)
			{
				slope= static_cast<double>(endRecord.timeUs - startRecord.timeUs) / static_cast<double>(captureSpanUs);
			}
		}

		AudioStemAnchor plateAnchor;
		plateAnchor.frameIndex= steadyAnchor.frameIndex;
		plateAnchor.timeUs=
			startRecord.timeUs + std::llround(slope * static_cast<double>(steadyUs - startRecord.captureTimestampUs));
		plateAnchors.push_back(plateAnchor);
	}

	return plateAnchors;
}
