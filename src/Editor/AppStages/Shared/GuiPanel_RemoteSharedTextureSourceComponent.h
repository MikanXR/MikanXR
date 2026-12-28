// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "Shared/GuiPanel_RemoteInvitationTextureSourceComponent.h"

// The property panel of a Remote Shared texture source
class GuiPanel_RemoteSharedTextureSourceComponent : public GuiPanel_RemoteInvitationTextureSourceComponent
{
public:
	GuiPanel_RemoteSharedTextureSourceComponent(AppStage* ownerAppStage)
		: GuiPanel_RemoteInvitationTextureSourceComponent(ownerAppStage)
	{
	}

	// -- IGuiPanel
	virtual bool init() override;
};
