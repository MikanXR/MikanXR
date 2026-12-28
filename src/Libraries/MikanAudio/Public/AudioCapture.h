// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "AudioStemKind.h"
#include "AudioStreamFormat.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// A sound device a stem can be recorded from
struct AudioDeviceInfo
{
	// Stable across runs, and what an audio source stores
	std::string id;
	std::string name;
	bool bIsDefault= false;
};

struct AudioCaptureRequest
{
	// Input captures a recording device. Loopback captures what an output device plays.
	eAudioStemKind kind= eAudioStemKind::INVALID;
	// Empty names the default device of the kind
	std::string deviceId;
	// A loopback stream delivers nothing while nothing plays, so by default it plays
	// digital silence on the device for as long as it runs
	bool bRenderSilence= true;
};

// One buffer of interleaved frames in the stream's format
struct AudioCaptureBuffer
{
	// Null when the buffer is silent
	const void* frames= nullptr;
	uint64_t frameCount= 0;
	// When the first frame was captured, in microseconds of std::chrono::steady_clock
	// since its epoch
	int64_t firstSampleTimeUs= 0;
	// The device reported a break before this buffer
	bool bDiscontinuity= false;
	bool bSilent= false;
};

// Called on the stream's capture thread
class IAudioCaptureListener
{
public:
	virtual ~IAudioCaptureListener()= default;

	virtual void onAudioBuffer(const AudioCaptureBuffer& buffer)= 0;
	// The device went away. No buffer follows.
	virtual void onAudioDeviceLost(int64_t timeUs)= 0;
};

class IAudioCaptureStream
{
public:
	virtual ~IAudioCaptureStream()= default;

	// The device's own shared mode format, which the buffers arrive in
	virtual const AudioStreamFormat& getFormat() const= 0;
	virtual const std::string& getDeviceName() const= 0;

	virtual bool start(IAudioCaptureListener* listener)= 0;
	// Returns once the capture thread has ended, so no listener call follows
	virtual void stop()= 0;
	virtual bool isDeviceLost() const= 0;
};

namespace AudioCapture
{
// Input lists the recording devices, Loopback the output devices. Empty where the
// platform has no backend.
std::vector<AudioDeviceInfo> listDevices(eAudioStemKind kind);

// The id of the default device of a kind, read without listing the others. Empty when
// there is none or the platform has no backend.
std::string getDefaultDeviceId(eAudioStemKind kind);

// Null with the reason in outError when the device cannot be opened
std::unique_ptr<IAudioCaptureStream> openStream(const AudioCaptureRequest& request, std::string& outError);
}; // namespace AudioCapture
