// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "Constants_StencilAlignment.h"
#include "Shared/GuiPanel.h"

#include <functional>

class AppStage;

class GuiPanel_StencilAlignment : public GuiPanel
{
public:
	GuiPanel_StencilAlignment(AppStage* ownerAppStage)
		: GuiPanel(ownerAppStage)
	{
	}
	virtual void onGui() override;

	eStencilAlignmentMenuState getMenuState() const { return m_menuState; }
	void setMenuState(eStencilAlignmentMenuState newState) { m_menuState= newState; }

	// What the panel lists and edits while a frame is held. The stage owns it.
	void setStencilAligner(class StencilAligner* stencilAligner) { m_stencilAligner= stencilAligner; }
	void setCaptureFailed(bool bCaptureFailed) { m_bCaptureFailed= bCaptureFailed; }

	std::function<void()> OnBeginEvent;
	std::function<void()> OnRestartEvent;
	std::function<void()> OnApplyEvent;
	std::function<void()> OnCancelEvent;
	std::function<void(eStencilAlignmentMenuState)> OnChangeStateEvent;

private:
	void drawCaptureStep();
	void drawPointList();
	void drawResult();

	eStencilAlignmentMenuState m_menuState= eStencilAlignmentMenuState::inactive;
	class StencilAligner* m_stencilAligner= nullptr;
	bool m_bCaptureFailed= false;
};
