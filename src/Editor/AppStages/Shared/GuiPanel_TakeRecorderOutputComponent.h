#pragma once

#include "AudioCapture.h"
#include "ComponentFwd.h"
#include "Shared/GuiPanel_MikanComponent.h"

#include <vector>

struct TakeAudioSource;

// The property panel of a take recorder output. The rows drawn from the
// component's property and function descriptors (the read-only status and last
// recording rows and the start and stop buttons), then the output folder with its
// picker, then the audio source list, which is edited as a whole. The folder and
// the sources are fixed while a take is armed or recording.
class GuiPanel_TakeRecorderOutputComponent : public GuiPanel_MikanComponent
{
public:
	GuiPanel_TakeRecorderOutputComponent(AppStage* ownerAppStage)
		: GuiPanel_MikanComponent(ownerAppStage)
	{
	}

	virtual bool init() override;
	virtual void onConstruct() override;
	virtual void onGui() override;

protected:
	void drawOutputFolder();
	void drawAudioSources();
	// Draws the device combo of one source. True when the source's device changed.
	bool drawDevicePicker(TakeAudioSource& source);
	// Device enumeration asks the audio system, so it runs on construction and on request
	void refreshDevices();
	TakeRecorderOutputComponentPtr getTakeRecorderOutputComponent() const;

private:
	std::vector<AudioDeviceInfo> m_inputDevices;
	std::vector<AudioDeviceInfo> m_loopbackDevices;
};
