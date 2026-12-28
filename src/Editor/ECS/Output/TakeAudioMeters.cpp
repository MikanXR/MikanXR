// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "TakeAudioMeters.h"
#include "TakeAudioStems.h"

#include <algorithm>
#include <chrono>
#include <utility>

namespace
{
int64_t getMeterSteadyClockUs()
{
	return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch())
		.count();
}
} // namespace

TakeAudioMeters::TakeAudioMeters() {}

TakeAudioMeters::~TakeAudioMeters() { shutdown(); }

void TakeAudioMeters::update(float deltaSeconds, const std::vector<TakeAudioSource>& sources, TakeAudioStems& stems,
							 bool bWanted)
{
	destroyStoppedMonitors();

	// Each source takes the meter of its label, or else the unclaimed meter of the same device, which a rename leaves
	std::map<std::string, SourceMeter> previousMeters;
	previousMeters.swap(m_sourceMeters);
	std::vector<const TakeAudioSource*> unclaimedSources;
	for (const TakeAudioSource& source : sources)
	{
		auto meterIt= previousMeters.find(source.label);
		if (meterIt != previousMeters.end())
		{
			m_sourceMeters[source.label]= std::move(meterIt->second);
			previousMeters.erase(meterIt);
		}
		else
		{
			unclaimedSources.push_back(&source);
		}
	}
	for (const TakeAudioSource* source : unclaimedSources)
	{
		auto meterIt= std::find_if(
			previousMeters.begin(), previousMeters.end(), [source](const auto& meterPair)
			{ return meterPair.second.kind == source->kind && meterPair.second.deviceId == source->deviceId; });
		if (meterIt != previousMeters.end())
		{
			m_sourceMeters[source->label]= std::move(meterIt->second);
			previousMeters.erase(meterIt);
		}
		else
		{
			SourceMeter& sourceMeter= m_sourceMeters[source->label];
			sourceMeter.kind= source->kind;
			sourceMeter.deviceId= source->deviceId;
		}
	}
	for (auto& meterPair : previousMeters)
	{
		stopMonitor(meterPair.second);
	}

	const int64_t nowUs= getMeterSteadyClockUs();
	for (const TakeAudioSource& source : sources)
	{
		SourceMeter& sourceMeter= m_sourceMeters[source.label];
		if (sourceMeter.kind != source.kind || sourceMeter.deviceId != source.deviceId)
		{
			stopMonitor(sourceMeter);
			sourceMeter.kind= source.kind;
			sourceMeter.deviceId= source.deviceId;
			sourceMeter.meter.reset();
		}

		TakeAudioLevel& level= sourceMeter.level;
		level.error.clear();
		float peak= 0.f;
		if (stems.isSourceOpening(source.label))
		{
			// The stem's device is opening, so a monitor would open it a second time. The silence
			// a stem is allowed before it reads as such counts from the open.
			stopMonitor(sourceMeter);
			sourceMeter.stemsSinceUs= 0;
			level.state= eAudioLevelMonitorState::Opening;
		}
		else if (stems.holdsSource(source.label))
		{
			stopMonitor(sourceMeter);
			if (sourceMeter.stemsSinceUs == 0)
			{
				sourceMeter.stemsSinceUs= nowUs;
			}

			// Taken while not wanted too, so a peak from long ago does not show once meters are wanted again
			peak= stems.takePeak(source.label);
			if (stems.isDeviceLost(source.label))
			{
				level.state= eAudioLevelMonitorState::Failed;
				level.error= "The device was lost";
			}
			else if (stems.hasAudioArrived(source.label))
			{
				level.state= eAudioLevelMonitorState::Receiving;
			}
			else
			{
				level.state= nowUs - sourceMeter.stemsSinceUs < AudioLevelMonitor::k_silentStreamUs
								 ? eAudioLevelMonitorState::Opening
								 : eAudioLevelMonitorState::SilentStream;
			}
		}
		else
		{
			sourceMeter.stemsSinceUs= 0;
			if (bWanted)
			{
				if (!sourceMeter.monitor)
				{
					AudioCaptureRequest request;
					request.kind= source.kind;
					request.deviceId= source.deviceId;
					sourceMeter.monitor= std::make_unique<AudioLevelMonitor>(request, m_streamOpener,
																			 m_defaultDeviceReader, m_retryIntervalUs);
				}

				peak= sourceMeter.monitor->takePeak();
				level.state= sourceMeter.monitor->getState();
				level.error= sourceMeter.monitor->getError();
			}
			else
			{
				stopMonitor(sourceMeter);
				level.state= eAudioLevelMonitorState::Opening;
			}
		}

		if (bWanted)
		{
			sourceMeter.meter.update(peak, deltaSeconds);
		}
		else
		{
			sourceMeter.meter.reset();
		}
		level.levelDb= sourceMeter.meter.getLevelDb();
		level.heldPeakDb= sourceMeter.meter.getHeldPeakDb();
	}
}

void TakeAudioMeters::shutdown()
{
	for (auto& meterPair : m_sourceMeters)
	{
		stopMonitor(meterPair.second);
	}
	m_sourceMeters.clear();

	// Every thread is told to stop before any is waited for
	m_stoppingMonitors.clear();
}

bool TakeAudioMeters::getLevel(const std::string& label, TakeAudioLevel& outLevel) const
{
	auto meterIt= m_sourceMeters.find(label);
	if (meterIt == m_sourceMeters.end())
		return false;

	outLevel= meterIt->second.level;
	return true;
}

bool TakeAudioMeters::hasMonitor(const std::string& label) const
{
	auto meterIt= m_sourceMeters.find(label);
	return meterIt != m_sourceMeters.end() && meterIt->second.monitor != nullptr;
}

size_t TakeAudioMeters::getMonitorCount() const
{
	return static_cast<size_t>(std::count_if(m_sourceMeters.begin(), m_sourceMeters.end(), [](const auto& meterPair)
											 { return meterPair.second.monitor != nullptr; }));
}

void TakeAudioMeters::stopMonitor(SourceMeter& sourceMeter)
{
	if (!sourceMeter.monitor)
		return;

	sourceMeter.monitor->requestStop();
	m_stoppingMonitors.push_back(std::move(sourceMeter.monitor));
}

void TakeAudioMeters::destroyStoppedMonitors()
{
	m_stoppingMonitors.erase(std::remove_if(m_stoppingMonitors.begin(), m_stoppingMonitors.end(),
											[](const std::unique_ptr<AudioLevelMonitor>& monitor)
											{ return monitor->isStopped(); }),
							 m_stoppingMonitors.end());
}
