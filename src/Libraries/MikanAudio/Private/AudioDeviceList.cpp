// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "AudioDeviceList.h"

#include <mutex>
#include <thread>
#include <utility>

namespace
{
bool areDeviceListsEqual(const std::vector<AudioDeviceInfo>& a, const std::vector<AudioDeviceInfo>& b)
{
	if (a.size() != b.size())
		return false;

	for (size_t index= 0; index < a.size(); ++index)
	{
		if (a[index].id != b[index].id || a[index].name != b[index].name || a[index].bIsDefault != b[index].bIsDefault)
			return false;
	}
	return true;
}
} // namespace

struct AudioDeviceList::ReadState
{
	std::mutex mutex;
	// Under the mutex
	bool bFinished= false;
	std::vector<AudioDeviceInfo> inputDevices;
	std::vector<AudioDeviceInfo> loopbackDevices;
};

AudioDeviceList::AudioDeviceList(DeviceLister lister)
	: m_lister(std::move(lister))
{
	if (!m_lister)
	{
		m_lister= &AudioCapture::listDevices;
	}
}

AudioDeviceList::~AudioDeviceList() {}

void AudioDeviceList::requestRefresh()
{
	if (m_bReading)
	{
		m_bRefreshPending= true;
		return;
	}

	startRead();
}

bool AudioDeviceList::update()
{
	if (!m_bReading)
		return false;

	std::vector<AudioDeviceInfo> inputDevices;
	std::vector<AudioDeviceInfo> loopbackDevices;
	{
		std::lock_guard<std::mutex> lock(m_readState->mutex);
		if (!m_readState->bFinished)
			return false;

		inputDevices= std::move(m_readState->inputDevices);
		loopbackDevices= std::move(m_readState->loopbackDevices);
	}
	m_readState.reset();
	m_bReading= false;

	const bool bChanged= !m_bLoaded || !areDeviceListsEqual(inputDevices, m_inputDevices)
						 || !areDeviceListsEqual(loopbackDevices, m_loopbackDevices);
	m_inputDevices= std::move(inputDevices);
	m_loopbackDevices= std::move(loopbackDevices);
	m_bLoaded= true;

	if (m_bRefreshPending)
	{
		m_bRefreshPending= false;
		startRead();
	}

	return bChanged;
}

const std::vector<AudioDeviceInfo>& AudioDeviceList::getDevices(eAudioStemKind kind) const
{
	return kind == eAudioStemKind::Loopback ? m_loopbackDevices : m_inputDevices;
}

// Each read has a state of its own, so a read left behind by the owner writes to nothing the owner still reads
void AudioDeviceList::startRead()
{
	m_readState= std::make_shared<ReadState>();
	m_bReading= true;

	std::thread(
		[state= m_readState, lister= m_lister]()
		{
			std::vector<AudioDeviceInfo> inputDevices= lister(eAudioStemKind::Input);
			std::vector<AudioDeviceInfo> loopbackDevices= lister(eAudioStemKind::Loopback);

			std::lock_guard<std::mutex> lock(state->mutex);
			state->inputDevices= std::move(inputDevices);
			state->loopbackDevices= std::move(loopbackDevices);
			state->bFinished= true;
		})
		.detach();
}
