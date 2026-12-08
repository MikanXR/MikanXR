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
};
