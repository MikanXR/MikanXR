// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "ComponentFwd.h"
#include "Constants_AlignmentCalibration.h"
#include "Shared/GuiPanel.h"

#include <functional>

class AppStage;

class GuiPanel_AlignmentCameraSettings : public GuiPanel
{
public:
	GuiPanel_AlignmentCameraSettings(AppStage* ownerAppStage)
		: GuiPanel(ownerAppStage)
	{
	}
	void setCameraDefinition(CameraDefinitionConstPtr cameraDefinition);
	virtual void onGui() override;

	eAlignmentCalibrationMenuState getMenuState() const { return m_menuState; }
	void setMenuState(eAlignmentCalibrationMenuState newState) { m_menuState= newState; }

	eAlignmentCalibrationViewpointMode getViewpointMode() const { return m_viewpointMode; }
	void setViewpointMode(eAlignmentCalibrationViewpointMode mode) { m_viewpointMode= mode; }

	float getTrackingDelaySeconds() const { return m_trackingDelayMilliseconds / 1000.f; }
	void setTrackingDelaySeconds(float delaySeconds) { m_trackingDelayMilliseconds= delaySeconds * 1000.f; }

	std::function<void(eAlignmentCalibrationViewpointMode)> OnViewpointModeChanged;
	std::function<void(float)> OnTrackingDelayChanged; // seconds
	std::function<void()> OnMeasureDelayEvent;

private:
	eAlignmentCalibrationMenuState m_menuState= eAlignmentCalibrationMenuState::inactive;
	eAlignmentCalibrationViewpointMode m_viewpointMode= eAlignmentCalibrationViewpointMode::calibration;
	float m_trackingDelayMilliseconds= 0.f;
};
