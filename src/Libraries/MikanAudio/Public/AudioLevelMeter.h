// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

// The ballistics of a dB meter, fed one linear peak at a time with the time that peak
// covers. The level rises to a louder peak at once and falls at k_fallDbPerSecond, never
// below the peak it was last fed. The held peak keeps the highest level for k_holdSeconds,
// then falls at the same rate, never below the level. Both stay within the floor and the
// ceiling.
class AudioLevelMeter
{
public:
	static constexpr float k_floorDb= -60.f;
	static constexpr float k_ceilingDb= 0.f;
	static constexpr float k_fallDbPerSecond= 20.f;
	static constexpr float k_holdSeconds= 1.5f;

	// A linear amplitude in dB within the floor and the ceiling. Zero, below zero, and NaN read as the floor.
	static float linearToDb(float linear);

	void update(float peakLinear, float deltaSeconds);
	// Back to the floor with no peak held
	void reset();

	float getLevelDb() const { return m_levelDb; }
	float getHeldPeakDb() const { return m_heldPeakDb; }

private:
	float m_levelDb= k_floorDb;
	float m_heldPeakDb= k_floorDb;
	float m_holdRemainingSeconds= 0.f;
};
