// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include <algorithm>

/// When the next attempt to connect to SteamVR is due. Attempts never stop: the wait after
/// a failure doubles up to a steady interval, and a connection sets it back to the start.
class SteamVRReconnectSchedule
{
public:
	static constexpr float k_firstRetrySeconds= 1.f;
	static constexpr float k_steadyRetrySeconds= 5.f;
	// SteamVR takes this long to exit after it says it is quitting, and connecting to it
	// in that time would hold its exit up
	static constexpr float k_quitHoldOffSeconds= 10.f;

	inline void onAttemptFailed()
	{
		m_retrySeconds=
			m_failureCount == 0 ? k_firstRetrySeconds : std::min(m_retrySeconds * 2.f, k_steadyRetrySeconds);
		m_secondsUntilAttempt= m_retrySeconds;
		m_failureCount++;
	}

	inline void onConnected()
	{
		m_failureCount= 0;
		m_secondsUntilAttempt= 0.f;
	}

	inline void onRuntimeQuit()
	{
		m_failureCount= 0;
		m_secondsUntilAttempt= k_quitHoldOffSeconds;
	}

	/// Counts time while disconnected. True when an attempt is due, once per wait.
	inline bool update(float deltaSeconds)
	{
		if (m_secondsUntilAttempt <= 0.f)
			return false;

		m_secondsUntilAttempt-= deltaSeconds;
		return m_secondsUntilAttempt <= 0.f;
	}

	inline int getFailureCount() const { return m_failureCount; }
	inline float getSecondsUntilAttempt() const { return m_secondsUntilAttempt; }

private:
	float m_retrySeconds= 0.f;
	float m_secondsUntilAttempt= 0.f;
	int m_failureCount= 0;
};
