// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "AudioLevelMeter.h"

#include <algorithm>
#include <cmath>

float AudioLevelMeter::linearToDb(float linear)
{
	if (!(linear > 0.f))
		return k_floorDb;

	return std::clamp(20.f * std::log10(linear), k_floorDb, k_ceilingDb);
}

void AudioLevelMeter::update(float peakLinear, float deltaSeconds)
{
	const float elapsedSeconds= std::max(deltaSeconds, 0.f);
	const float peakDb= linearToDb(peakLinear);

	m_levelDb= std::clamp(std::max(peakDb, m_levelDb - k_fallDbPerSecond * elapsedSeconds), k_floorDb, k_ceilingDb);

	if (m_levelDb >= m_heldPeakDb)
	{
		m_heldPeakDb= m_levelDb;
		m_holdRemainingSeconds= k_holdSeconds;
	}
	else
	{
		// The part of the update past the end of the hold is the part the held peak falls for
		const float heldSeconds= std::min(m_holdRemainingSeconds, elapsedSeconds);
		m_holdRemainingSeconds-= heldSeconds;
		const float fallSeconds= elapsedSeconds - heldSeconds;
		m_heldPeakDb=
			std::clamp(std::max(m_levelDb, m_heldPeakDb - k_fallDbPerSecond * fallSeconds), k_floorDb, k_ceilingDb);
	}
}

void AudioLevelMeter::reset()
{
	m_levelDb= k_floorDb;
	m_heldPeakDb= k_floorDb;
	m_holdRemainingSeconds= 0.f;
}
