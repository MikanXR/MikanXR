#pragma once

#include "Shared/GuiPanel_RemoteInvitationTextureSourceComponent.h"

// The property panel of a Remote Spout texture source
class GuiPanel_RemoteSpoutTextureSourceComponent : public GuiPanel_RemoteInvitationTextureSourceComponent
{
public:
	GuiPanel_RemoteSpoutTextureSourceComponent(AppStage* ownerAppStage)
		: GuiPanel_RemoteInvitationTextureSourceComponent(ownerAppStage)
	{
	}

	// -- IGuiPanel
	virtual bool init() override;
};
