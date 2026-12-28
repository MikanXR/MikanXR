// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "AudioCapture.h"

// The capture backend of a platform with no audio API wired up: no devices, and no stream opens

namespace AudioCapture
{
std::vector<AudioDeviceInfo> listDevices(eAudioStemKind /*kind*/) { return {}; }

std::string getDefaultDeviceId(eAudioStemKind /*kind*/) { return std::string(); }

std::unique_ptr<IAudioCaptureStream> openStream(const AudioCaptureRequest& /*request*/, std::string& outError)
{
	outError= "Audio capture is not available on this platform";
	return nullptr;
}
}; // namespace AudioCapture
