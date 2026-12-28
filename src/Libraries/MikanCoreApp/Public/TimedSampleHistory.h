// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include <cstddef>
#include <vector>

// A fixed-size ring of samples, each stamped with the time it was taken. Samples are
// added in time order, and a lookup finds the pair on either side of a time so that
// the caller can interpolate between them.
template <typename t_sample>
class TimedSampleHistory
{
public:
	// The samples on either side of a time. blend is 0 at the older one and 1 at the
	// newer one. Both point at the same sample, with a blend of 0, when the time is
	// the newest sample's or falls outside of what the history holds.
	struct Bracket
	{
		const t_sample* older= nullptr;
		const t_sample* newer= nullptr;
		double blend= 0.0;
	};

	explicit TimedSampleHistory(size_t capacity)
		: m_entries(capacity)
	{
	}

	// Overwrites the oldest sample once the history is full
	t_sample& addSample(double timeSeconds)
	{
		m_head= (m_head + 1) % m_entries.size();
		if (m_size < m_entries.size())
		{
			m_size++;
		}

		m_entries[m_head].timeSeconds= timeSeconds;

		return m_entries[m_head].sample;
	}

	void reset()
	{
		m_head= 0;
		m_size= 0;
	}

	bool isEmpty() const { return m_size == 0; }
	size_t size() const { return m_size; }
	size_t capacity() const { return m_entries.size(); }

	// Only meaningful while the history is not empty
	double getNewestTimeSeconds() const { return m_entries[m_head].timeSeconds; }

	// A time newer than every sample gives the newest one, and a time older than
	// every sample gives the oldest one. False only when the history is empty.
	bool findBracket(double timeSeconds, Bracket& outBracket) const
	{
		if (isEmpty())
			return false;

		// Walk back from the newest sample to the first one taken at or before the time
		const Entry* newer= nullptr;
		for (size_t age= 0; age < m_size; ++age)
		{
			const Entry& entry= getEntryOfAge(age);

			if (entry.timeSeconds <= timeSeconds)
			{
				if (newer == nullptr)
				{
					outBracket.older= &entry.sample;
					outBracket.newer= &entry.sample;
					outBracket.blend= 0.0;
				}
				else
				{
					const double span= newer->timeSeconds - entry.timeSeconds;

					outBracket.older= &entry.sample;
					outBracket.newer= &newer->sample;
					outBracket.blend= (span > 0.0) ? (timeSeconds - entry.timeSeconds) / span : 0.0;
				}
				return true;
			}

			newer= &entry;
		}

		// Older than everything held: newer is left on the oldest sample
		outBracket.older= &newer->sample;
		outBracket.newer= &newer->sample;
		outBracket.blend= 0.0;

		return true;
	}

private:
	struct Entry
	{
		t_sample sample= {};
		double timeSeconds= 0.0;
	};

	// Age 0 is the newest sample
	const Entry& getEntryOfAge(size_t age) const
	{
		return m_entries[(m_head + m_entries.size() - age) % m_entries.size()];
	}

	std::vector<Entry> m_entries;
	size_t m_head= 0;
	size_t m_size= 0;
};
