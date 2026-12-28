// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "Shared/GuiPanel_RemoteInvitationTextureSourceComponent.h"

// The property panel of a Remote Client texture source
class GuiPanel_RemoteClientTextureSourceComponent : public GuiPanel_RemoteInvitationTextureSourceComponent
{
public:
	GuiPanel_RemoteClientTextureSourceComponent(AppStage* ownerAppStage)
		: GuiPanel_RemoteInvitationTextureSourceComponent(ownerAppStage)
	{
	}

	// -- IGuiPanel
	virtual bool init() override;

protected:
	// How the client's frames stand against the video, and the queue that takes
	virtual void drawConnectedRows(const RemoteInvitationTextureSourceComponentPtr& component) override;
};
