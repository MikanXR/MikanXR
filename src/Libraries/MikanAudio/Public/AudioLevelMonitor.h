// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "AudioCapture.h"
#include "AudioStemKind.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

enum class eAudioLevelMonitorState : int
{
	INVALID= -1,

	// No stream yet, or one open for less than k_silentStreamUs that has delivered nothing
	Opening,
	// A buffer arrived within the last k_silentStreamUs
	Receiving,
	// Open, but no buffer within the last k_silentStreamUs, as a loopback of an idle output is
	SilentStream,
	// The device could not be opened or was lost, and is tried again each retry interval
	Failed,

	COUNT
};

// Opens one device for metering alone, on its own thread, and keeps it open: a failed open
// or a lost device is tried again each retry interval, and a request for the default device
// follows the default as it changes. The owner takes the peak and reads the state from its
// own thread. A stop never blocks the owner, except in the destructor, which waits for the
// thread to finish.
class AudioLevelMonitor
{
public:
	using StreamOpener=
		std::function<std::unique_ptr<IAudioCaptureStream>(const AudioCaptureRequest& request, std::string& outError)>;
	// The id of the current default device of a kind, empty when it cannot be read
	using DefaultDeviceReader= std::function<std::string(eAudioStemKind kind)>;

	static constexpr int64_t k_defaultRetryIntervalUs= 2000000;
	static constexpr int64_t k_silentStreamUs= 500000;

	// Starts the thread. An empty opener opens through AudioCapture::openStream, and an empty
	// reader reads AudioCapture::getDefaultDeviceId. The request's
	// bRenderSilence is ignored, so metering a loopback does not keep its output awake.
	AudioLevelMonitor(const AudioCaptureRequest& request, StreamOpener opener= StreamOpener(),
					  DefaultDeviceReader defaultDeviceReader= DefaultDeviceReader(),
					  int64_t retryIntervalUs= k_defaultRetryIntervalUs);
	// Requests a stop and waits for the thread to finish
	~AudioLevelMonitor();

	AudioLevelMonitor(const AudioLevelMonitor&)= delete;
	AudioLevelMonitor& operator=(const AudioLevelMonitor&)= delete;

	// Returns at once. The thread closes the stream and finishes on its own.
	void requestStop();
	// True once the thread has finished and the stream is gone
	bool isStopped() const;

	// The largest linear peak delivered since the last call, 0 when no buffer arrived
	// within the last k_silentStreamUs
	float takePeak();
	eAudioLevelMonitorState getState() const;
	// Why the state is Failed, empty otherwise
	std::string getError() const;

private:
	struct Impl;
	std::unique_ptr<Impl> m_impl;
};
