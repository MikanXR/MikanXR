// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "AudioDeviceList.h"
#include "ComponentFwd.h"
#include "Shared/GuiPanel_MikanComponent.h"

struct TakeAudioLevel;
struct TakeAudioSource;

// The property panel of a take recorder output. The rows drawn from the
// component's property and function descriptors (the read-only status and last
// recording rows and the start and stop buttons), then the output folder with its
// picker, then the audio source list, which is edited as a whole, each source with
// a mute button and a level meter. The folder, the sources and the mutes are fixed
// while a take is armed or recording, and the meters keep running then.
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
	// True when the button was clicked
	bool drawMuteButton(bool bMuted);
	// A bar from the meter floor to 0 dB with its held peak and a tick scale under it, or words in place of the
	// level while there is none to show. A null level reads as opening.
	void drawAudioMeter(const TakeAudioLevel* level, bool bMuted);
	TakeRecorderOutputComponentPtr getTakeRecorderOutputComponent() const;

private:
	// Asking the audio system for its devices can take as long as a driver holds it up, so the lists are read on a
	// thread of their own, once on construction and again on request
	AudioDeviceList m_deviceList;
};
