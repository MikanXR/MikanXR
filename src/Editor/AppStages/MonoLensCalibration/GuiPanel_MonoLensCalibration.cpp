// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "MonoLensCalibration/GuiPanel_MonoLensCalibration.h"

#include "imgui.h"
#include "LocText.h"

void GuiPanel_MonoLensCalibration::setCaptureCounts(int capturedCount, int desiredCount, int tiltedCount,
													int tiltedNeededCount)
{
	m_capturedCount= capturedCount;
	m_desiredCount= desiredCount;
	m_tiltedCount= tiltedCount;
	m_tiltedNeededCount= tiltedNeededCount;
}

void GuiPanel_MonoLensCalibration::resetCalibrationState()
{
	m_calibrationPercent= 0.f;
	m_reprojectionError= 0.f;
	m_areCurrentImagePointsValid= false;
	m_capturedCount= 0;
	m_tiltedCount= 0;
	m_stabilityFraction= 0.f;
	m_wantsTiltedSample= false;
	m_droppedSampleCount= 0;
}

void GuiPanel_MonoLensCalibration::onGui()
{
	switch (m_menuState)
	{
	case eMonoLensCalibrationMenuState::capture:
	{
		ImGui::Text(locText("monoLensCalibration.patternDetectedFmt"), m_areCurrentImagePointsValid
																		   ? locText("monoLensCalibration.yes")
																		   : locText("monoLensCalibration.no"));
		ImGui::Text(locText("monoLensCalibration.captureProgressFmt"), m_capturedCount, m_desiredCount, m_tiltedCount,
					m_tiltedNeededCount);
		if (m_droppedSampleCount > 0)
			ImGui::TextWrapped(locText("monoLensCalibration.droppedSamplesFmt"), m_droppedSampleCount);
		ImGui::Spacing();
		ImGui::TextWrapped("%s", locText("monoLensCalibration.holdBoardSteady"));
		ImGui::Spacing();
		if (m_wantsTiltedSample)
		{
			ImGui::TextWrapped("%s", locText("monoLensCalibration.tiltPrompt"));
			ImGui::TextWrapped("%s", locText("monoLensCalibration.tiltExplanation"));
		}
		else if (m_areCurrentImagePointsValid)
		{
			ImGui::Text(locText("monoLensCalibration.holdSteadyFmt"), (int)(m_stabilityFraction * 100.f));
		}
		ImGui::Spacing();
		ImGui::ProgressBar(m_calibrationPercent / 100.f);
		ImGui::Spacing();
		if (ImGui::Button(locLabel("common.cancel")))
		{
			if (OnCancelEvent)
				OnCancelEvent();
		}
	}
	break;

	case eMonoLensCalibrationMenuState::processingCalibration:
	{
		ImGui::TextUnformatted(locText("monoLensCalibration.processingCalibration"));
	}
	break;

	case eMonoLensCalibrationMenuState::testCalibration:
	{
		ImGui::TextUnformatted(locText("monoLensCalibration.calibrationComplete"));
		ImGui::Text(locText("monoLensCalibration.reprojectionErrorFmt"), m_reprojectionError);
		ImGui::Spacing();
		if (ImGui::Button(locLabel("monoLensCalibration.restart")))
		{
			if (OnRestartEvent)
				OnRestartEvent();
		}
		ImGui::SameLine();
		if (ImGui::Button(locLabel("common.ok")))
		{
			if (OnReturnEvent)
				OnReturnEvent();
		}
	}
	break;

	case eMonoLensCalibrationMenuState::failedCalibration:
	{
		ImGui::TextWrapped("%s", locText("monoLensCalibration.calibrationFailed"));
		ImGui::Spacing();
		if (ImGui::Button(locLabel("monoLensCalibration.restart")))
		{
			if (OnRestartEvent)
				OnRestartEvent();
		}
		ImGui::SameLine();
		if (ImGui::Button(locLabel("common.ok")))
		{
			if (OnReturnEvent)
				OnReturnEvent();
		}
	}
	break;

	case eMonoLensCalibrationMenuState::failedVideoStartStreamRequest:
	{
		ImGui::TextWrapped("%s", locText("monoLensCalibration.failedVideoStream"));
		ImGui::Spacing();
		if (ImGui::Button(locLabel("common.cancel")))
		{
			if (OnCancelEvent)
				OnCancelEvent();
		}
	}
	break;

	default:
		break;
	}
}
