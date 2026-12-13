#pragma once

#include "Shared/GuiPanel_MikanComponent.h"

// The property panel of a take recorder output. Every row is drawn from the
// component's property and function descriptors: the read-only status row and
// the start and stop buttons.
class GuiPanel_TakeRecorderOutputComponent : public GuiPanel_MikanComponent
{
public:
	GuiPanel_TakeRecorderOutputComponent(AppStage* ownerAppStage)
		: GuiPanel_MikanComponent(ownerAppStage)
	{
	}

	virtual bool init() override;
};
