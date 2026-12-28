// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "AudioLevelMeter.h"
#include "AudioLevelMonitor.h"
#include "AudioStemKind.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

class TakeAudioStems;
struct TakeAudioSource;

// What a source's meter shows
struct TakeAudioLevel
{
	eAudioLevelMonitorState state= eAudioLevelMonitorState::Opening;
	float levelDb= AudioLevelMeter::k_floorDb;
	float heldPeakDb= AudioLevelMeter::k_floorDb;
	// Why the state is Failed, empty otherwise
	std::string error;
};

// The level meters of a take recorder's audio sources. A source whose stem is open is metered
// from its stem's stream, one whose stem is still opening reads Opening, and any other
// source, while meters are wanted, from an AudioLevelMonitor of its own, so a device is
// never opened twice by the recorder.
//
// Called from one owning thread. A monitor's destructor waits for its thread, which a driver
// can hold up, so a monitor that is no longer needed is asked to stop and destroyed once it
// has, and only shutdown() waits.
class TakeAudioMeters
{
public:
	using StreamOpener= AudioLevelMonitor::StreamOpener;
	using DefaultDeviceReader= AudioLevelMonitor::DefaultDeviceReader;

	TakeAudioMeters();
	// Waits for every monitor to stop
	~TakeAudioMeters();
	TakeAudioMeters(const TakeAudioMeters&)= delete;
	TakeAudioMeters& operator=(const TakeAudioMeters&)= delete;

	// Lets a test meter streams of its own in place of the sound devices. Monitors opened
	// before the call keep what they were opened with.
	void setStreamOpener(StreamOpener opener) { m_streamOpener= std::move(opener); }
	void setDefaultDeviceReader(DefaultDeviceReader reader) { m_defaultDeviceReader= std::move(reader); }
	void setRetryIntervalUs(int64_t retryIntervalUs) { m_retryIntervalUs= retryIntervalUs; }

	// Matches the open monitors to the sources and takes each source's peak once. A source the
	// stems hold is read from them and has no monitor. Any other source has a monitor while
	// bWanted. A source whose device or kind changed gets a new monitor, a renamed one keeps
	// its own. Without bWanted every monitor stops and every meter rests at the floor.
	void update(float deltaSeconds, const std::vector<TakeAudioSource>& sources, TakeAudioStems& stems, bool bWanted);
	// Stops every monitor and waits for each to finish
	void shutdown();

	// The level of the last update, false for a label it did not meter
	bool getLevel(const std::string& label, TakeAudioLevel& outLevel) const;

	// The source has a monitor open
	bool hasMonitor(const std::string& label) const;
	// The monitors open, and those asked to stop that have not finished yet
	size_t getMonitorCount() const;
	size_t getStoppingMonitorCount() const { return m_stoppingMonitors.size(); }

private:
	struct SourceMeter
	{
		eAudioStemKind kind= eAudioStemKind::INVALID;
		std::string deviceId;
		AudioLevelMeter meter;
		std::unique_ptr<AudioLevelMonitor> monitor;
		// Steady clock time the stems took the source over, 0 while they do not hold it
		int64_t stemsSinceUs= 0;
		TakeAudioLevel level;
	};

	void stopMonitor(SourceMeter& sourceMeter);
	void destroyStoppedMonitors();

	StreamOpener m_streamOpener;
	DefaultDeviceReader m_defaultDeviceReader;
	int64_t m_retryIntervalUs= AudioLevelMonitor::k_defaultRetryIntervalUs;

	std::map<std::string, SourceMeter> m_sourceMeters;
	std::vector<std::unique_ptr<AudioLevelMonitor>> m_stoppingMonitors;
};
