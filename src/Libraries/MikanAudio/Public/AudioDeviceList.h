// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "AudioCapture.h"
#include "AudioStemKind.h"

#include <functional>
#include <memory>
#include <vector>

// The input and loopback device lists, read on a thread of their own, since asking the audio
// system can take as long as a driver holds it up. The owner asks for a read and takes the
// lists from its own thread once the read has finished.
//
// A read the owner no longer waits for runs to its end on its own: the thread holds the state
// it writes to, so the destructor never waits for it and cannot freeze the owner. After the
// read the thread touches only that state.
class AudioDeviceList
{
public:
	// The devices of a kind: AudioCapture::listDevices unless a test injects one
	using DeviceLister= std::function<std::vector<AudioDeviceInfo>(eAudioStemKind kind)>;

	// An empty lister lists through AudioCapture::listDevices
	AudioDeviceList(DeviceLister lister= DeviceLister());
	// Returns at once, leaving a read under way to finish on its own
	~AudioDeviceList();

	AudioDeviceList(const AudioDeviceList&)= delete;
	AudioDeviceList& operator=(const AudioDeviceList&)= delete;

	// Starts a read of both kinds, or, with one under way, asks for one more once it finishes
	void requestRefresh();
	// Takes a finished read. True when it changed the lists, which the first read always does.
	bool update();

	// The devices of the last read, empty before the first
	const std::vector<AudioDeviceInfo>& getDevices(eAudioStemKind kind) const;
	// A read has finished and been taken
	bool hasLoaded() const { return m_bLoaded; }
	// A read is under way
	bool isReading() const { return m_bReading; }

private:
	struct ReadState;

	void startRead();

	DeviceLister m_lister;
	// The state of the read under way, null with none
	std::shared_ptr<ReadState> m_readState;
	bool m_bReading= false;
	bool m_bRefreshPending= false;
	bool m_bLoaded= false;
	std::vector<AudioDeviceInfo> m_inputDevices;
	std::vector<AudioDeviceInfo> m_loopbackDevices;
};
