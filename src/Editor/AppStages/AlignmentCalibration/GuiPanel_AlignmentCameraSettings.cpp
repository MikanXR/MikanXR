// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "AlignmentCalibration/GuiPanel_AlignmentCameraSettings.h"
#include "CameraComponent.h"

#include "imgui.h"
#include "LocText.h"

void GuiPanel_AlignmentCameraSettings::setCameraDefinition(CameraDefinitionConstPtr cameraDefinition)
{
	if (cameraDefinition)
	{
		setTrackingDelaySeconds(cameraDefinition->getTrackingDelaySeconds());
	}
}

void GuiPanel_AlignmentCameraSettings::onGui()
{
	// Only show camera settings during capture and test states
	if (m_menuState != eAlignmentCalibrationMenuState::verifySetup
		&& m_menuState != eAlignmentCalibrationMenuState::testCalibration)
	{
		return;
	}

	ImGui::Separator();
	ImGui::TextUnformatted(locText("alignmentCalibration.cameraSettings"));
	ImGui::Spacing();

	// Viewpoint mode radio buttons
	const eAlignmentCalibrationViewpointMode prevMode= m_viewpointMode;

	int modeInt= (int)m_viewpointMode;
	if (m_menuState == eAlignmentCalibrationMenuState::verifySetup)
	{
		ImGui::RadioButton(locLabel("alignmentCalibration.viewpointCalibration"), &modeInt,
						   (int)eAlignmentCalibrationViewpointMode::calibration);
	}
	ImGui::RadioButton(locLabel("alignmentCalibration.viewpointStageView"), &modeInt,
					   (int)eAlignmentCalibrationViewpointMode::stageView);
	ImGui::RadioButton(locLabel("alignmentCalibration.viewpointXrView"), &modeInt,
					   (int)eAlignmentCalibrationViewpointMode::xrView);

	if ((eAlignmentCalibrationViewpointMode)modeInt != prevMode)
	{
		m_viewpointMode= (eAlignmentCalibrationViewpointMode)modeInt;
		if (OnViewpointModeChanged)
			OnViewpointModeChanged(m_viewpointMode);
	}

	ImGui::Spacing();

	// Tracking delay slider
	const float prevDelayMilliseconds= m_trackingDelayMilliseconds;
	ImGui::SliderFloat(locLabel("alignmentCalibration.trackingDelay"), &m_trackingDelayMilliseconds, 0.f,
					   CameraDefinition::k_maxTrackingDelaySeconds * 1000.f, "%.0f");
	if (m_trackingDelayMilliseconds != prevDelayMilliseconds)
	{
		if (OnTrackingDelayChanged)
			OnTrackingDelayChanged(getTrackingDelaySeconds());
	}

	// Measures the delay from the camera's own motion instead of setting it by eye
	if (ImGui::Button(locLabel("alignmentCalibration.measureDelay")))
	{
		if (OnMeasureDelayEvent)
			OnMeasureDelayEvent();
	}
}
