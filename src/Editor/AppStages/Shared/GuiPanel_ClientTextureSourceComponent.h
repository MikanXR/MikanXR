// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "Shared/GuiPanel_MikanComponent.h"
#include "ClientTextureSourceComponent.h"

class GuiPanel_ClientTextureSourceComponent : public GuiPanel_MikanComponent
{
public:
	GuiPanel_ClientTextureSourceComponent(AppStage* ownerAppStage)
		: GuiPanel_MikanComponent(ownerAppStage)
	{
	}
	virtual bool init() override;
};
