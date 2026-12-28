// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include <algorithm>
#include <chrono>

// How late a client's frames land, counted in video frames: when a frame rendered for video
// frame N lands while video frame N + L is the newest one queued, its lag is L. The compositor
// draws video frame N once a queue of Q frames stands behind it, so a frame of lag L is in time
// for a queue of L + 1 or more. The worst lag over the last few seconds is what a queue has to
// cover, and it is kept in two halves so an old spike leaves without a history of every frame.
class ClientFrameLagTracker
{
public:
	// How far back the worst lag reaches, at least this and at most twice it
	static constexpr std::chrono::seconds k_windowLength{3};

	void noteFrame(int lagFrames, std::chrono::steady_clock::time_point now)
	{
		rollWindow(now);
		m_bHasFrame= true;
		m_lastLagFrames= std::max(lagFrames, 0);
		m_currentWorstLagFrames= std::max(m_currentWorstLagFrames, m_lastLagFrames);
	}

	// The client's frames stopped saying which video frame they are for
	void reset() { *this= ClientFrameLagTracker(); }

	// False until a frame has landed
	bool hasFrame() const { return m_bHasFrame; }
	int getLastLagFrames() const { return m_lastLagFrames; }
	// -1 when no frame landed in the window
	int getRecentWorstLagFrames(std::chrono::steady_clock::time_point now)
	{
		rollWindow(now);
		return std::max(m_currentWorstLagFrames, m_previousWorstLagFrames);
	}
	// The shortest video frame queue that covers the recent worst lag. 0 when none is known.
	int getNeededQueueSize(std::chrono::steady_clock::time_point now) { return getRecentWorstLagFrames(now) + 1; }

private:
	void rollWindow(std::chrono::steady_clock::time_point now)
	{
		if (!m_bHasWindow)
		{
			m_bHasWindow= true;
			m_windowStart= now;
		}

		// A gap longer than both halves leaves nothing of either
		if (now - m_windowStart >= 2 * k_windowLength)
		{
			m_previousWorstLagFrames= -1;
			m_currentWorstLagFrames= -1;
			m_windowStart= now;
		}
		else if (now - m_windowStart >= k_windowLength)
		{
			m_previousWorstLagFrames= m_currentWorstLagFrames;
			m_currentWorstLagFrames= -1;
			m_windowStart+= k_windowLength;
		}
	}

	bool m_bHasFrame= false;
	int m_lastLagFrames= 0;
	bool m_bHasWindow= false;
	std::chrono::steady_clock::time_point m_windowStart;
	int m_currentWorstLagFrames= -1;
	int m_previousWorstLagFrames= -1;
};
