// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "AlignmentCalibration/GuiPanel_AlignmentCalibration.h"

#include "imgui.h"
#include "LocText.h"

void GuiPanel_AlignmentCalibration::setCurrentChessboardValid(bool valid)
{
	if (m_isCurrentChessboardStable && !valid)
	{
		setCurrentChessboardStable(false);
	}
	m_isCurrentChessboardValid= valid;
}

void GuiPanel_AlignmentCalibration::setCurrentChessboardStable(bool stable)
{
	if (!stable)
		m_chessboardStabilityTimer= 0.f;

	if (m_isCurrentChessboardStable != stable)
	{
		m_isCurrentChessboardStable= stable;
		if (OnChessboardStabilityChangedEvent)
			OnChessboardStabilityChangedEvent(m_isCurrentChessboardStable);
	}
}

void GuiPanel_AlignmentCalibration::updateChessboardStabilityTimer(float deltaTime)
{
	if (m_isCurrentChessboardValid && !m_isCurrentChessboardStable)
	{
		m_chessboardStabilityTimer+= deltaTime;
		if (m_chessboardStabilityTimer >= k_chessboardStabilityDuration)
		{
			setCurrentChessboardStable(true);
		}
	}
}

void GuiPanel_AlignmentCalibration::setHandEyeCaptureStatus(int sampleCount, int desiredSampleCount,
															float rotationCoverageFraction, eHandEyeCaptureHint hint)
{
	m_handEyeSampleCount= sampleCount;
	m_handEyeDesiredSampleCount= desiredSampleCount;
	m_handEyeRotationCoverageFraction= rotationCoverageFraction;
	m_handEyeHint= hint;
}

void GuiPanel_AlignmentCalibration::setHandEyeCornerCount(int detectedCornerCount, int boardCornerCount)
{
	m_handEyeDetectedCornerCount= detectedCornerCount;
	m_handEyeBoardCornerCount= boardCornerCount;
}

void GuiPanel_AlignmentCalibration::setHandEyeSolveQuality(float rmsErrorPixels, bool bIsPoorFit)
{
	m_bHasHandEyeSolveQuality= true;
	m_handEyeRmsErrorPixels= rmsErrorPixels;
	m_bHandEyePoorFit= bIsPoorFit;
}

void GuiPanel_AlignmentCalibration::setHandEyeSolveFailure(eHandEyeSolveStatus status)
{
	m_handEyeSolveFailure= status;
}

void GuiPanel_AlignmentCalibration::clearHandEyeSolveResults()
{
	m_bHasHandEyeSolveQuality= false;
	m_handEyeSolveFailure= eHandEyeSolveStatus::success;
}

static const char* getHandEyeHintText(eHandEyeCaptureHint hint)
{
	switch (hint)
	{
	case eHandEyeCaptureHint::holdStill:
		return locText("alignmentCalibration.handEyeHintHoldStill");
	case eHandEyeCaptureHint::moveToNewAngle:
		return locText("alignmentCalibration.handEyeHintMoveToNewAngle");
	case eHandEyeCaptureHint::rotateAboutAnotherAxis:
		return locText("alignmentCalibration.handEyeHintRotateAboutAnotherAxis");
	case eHandEyeCaptureHint::captured:
		return locText("alignmentCalibration.handEyeHintCaptured");
	case eHandEyeCaptureHint::patternNotVisible:
		break;
	}
	return locText("alignmentCalibration.handEyeHintPatternNotVisible");
}

static const char* getHandEyeSolveFailureText(eHandEyeSolveStatus status)
{
	switch (status)
	{
	case eHandEyeSolveStatus::tooFewSamples:
		return locText("alignmentCalibration.handEyeFailedTooFewSamples");
	case eHandEyeSolveStatus::insufficientRotation:
		return locText("alignmentCalibration.handEyeFailedInsufficientRotation");
	case eHandEyeSolveStatus::solveFailed:
	case eHandEyeSolveStatus::success:
		break;
	}
	return locText("alignmentCalibration.handEyeFailedNoSolution");
}

void GuiPanel_AlignmentCalibration::setDelayRecordingStatus(float progressFraction, bool bPatternVisible,
															int detectedCornerCount, int boardCornerCount)
{
	m_delayRecordingFraction= progressFraction;
	m_bDelayPatternVisible= bPatternVisible;
	m_delayDetectedCornerCount= detectedCornerCount;
	m_delayBoardCornerCount= boardCornerCount;
}

void GuiPanel_AlignmentCalibration::setDelayMeasurement(const SignalDelayResults& results)
{
	m_bHasDelayMeasurement= true;
	m_delayMeasurement= results;
}

static const char* getDelayFailureText(eSignalDelayStatus status)
{
	switch (status)
	{
	case eSignalDelayStatus::tooShort:
		return locText("alignmentCalibration.measureDelayFailedTooShort");
	case eSignalDelayStatus::tooLittleMotion:
		return locText("alignmentCalibration.measureDelayFailedTooLittleMotion");
	case eSignalDelayStatus::ambiguous:
		return locText("alignmentCalibration.measureDelayFailedAmbiguous");
	case eSignalDelayStatus::weakCorrelation:
	case eSignalDelayStatus::success:
		break;
	}
	return locText("alignmentCalibration.measureDelayFailedWeakCorrelation");
}

void GuiPanel_AlignmentCalibration::onGui()
{
	switch (m_menuState)
	{
	case eAlignmentCalibrationMenuState::pendingVideoStart:
	{
		ImGui::TextWrapped("%s", locText("alignmentCalibration.startingVideoStream"));
		ImGui::Spacing();
		if (ImGui::Button(locLabel("common.cancel")))
		{
			if (OnCancelEvent)
				OnCancelEvent();
		}
	}
	break;

	case eAlignmentCalibrationMenuState::verifySetup:
	{
		ImGui::TextWrapped("%s", locText(m_bHandEyeMode ? "alignmentCalibration.handEyePositionBoard"
														: "alignmentCalibration.positionChessboard"));
		if (m_handEyeSolveFailure != eHandEyeSolveStatus::success)
		{
			ImGui::Spacing();
			ImGui::TextWrapped("%s", getHandEyeSolveFailureText(m_handEyeSolveFailure));
		}
		ImGui::Spacing();
		ImGui::Text(locText("alignmentCalibration.chessboardDetectedFmt"), m_isCurrentChessboardValid
																			   ? locText("alignmentCalibration.yes")
																			   : locText("alignmentCalibration.no"));
		ImGui::Text(locText("alignmentCalibration.chessboardStableFmt"), m_isCurrentChessboardStable
																			 ? locText("alignmentCalibration.yes")
																			 : locText("alignmentCalibration.no"));
		if (m_bHandEyeMode)
		{
			ImGui::Text(locText("alignmentCalibration.cornersFoundFmt"), m_handEyeDetectedCornerCount,
						m_handEyeBoardCornerCount);
		}
		ImGui::Spacing();
		if (!m_isCurrentChessboardStable)
			ImGui::BeginDisabled();
		if (ImGui::Button(locLabel("alignmentCalibration.begin")))
		{
			if (OnBeginEvent)
				OnBeginEvent();
		}
		if (!m_isCurrentChessboardStable)
			ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button(locLabel("common.cancel")))
		{
			if (OnCancelEvent)
				OnCancelEvent();
		}
	}
	break;

	case eAlignmentCalibrationMenuState::capture:
	{
		if (m_bHandEyeMode)
		{
			ImGui::Text(locText("alignmentCalibration.handEyeSamplesFmt"), m_handEyeSampleCount,
						m_handEyeDesiredSampleCount);
			ImGui::ProgressBar(m_calibrationPercent / 100.f);
			ImGui::TextUnformatted(locText("alignmentCalibration.handEyeRotationCoverage"));
			ImGui::ProgressBar(m_handEyeRotationCoverageFraction);
			ImGui::Text(locText("alignmentCalibration.cornersFoundFmt"), m_handEyeDetectedCornerCount,
						m_handEyeBoardCornerCount);
			ImGui::Spacing();
			ImGui::TextWrapped("%s", getHandEyeHintText(m_handEyeHint));
		}
		else
		{
			ImGui::TextUnformatted(locText("alignmentCalibration.capturingSamples"));
			ImGui::Spacing();
			ImGui::ProgressBar(m_calibrationPercent / 100.f);
		}
		ImGui::Spacing();
		if (ImGui::Button(locLabel("common.cancel")))
		{
			if (OnCancelEvent)
				OnCancelEvent();
		}
	}
	break;

	case eAlignmentCalibrationMenuState::testCalibration:
	{
		ImGui::TextUnformatted(locText("alignmentCalibration.calibratedSuccessfully"));
		if (m_bHasHandEyeSolveQuality)
		{
			ImGui::Text(locText("alignmentCalibration.handEyeReprojectionErrorFmt"), m_handEyeRmsErrorPixels);
			if (m_bHandEyePoorFit)
				ImGui::TextWrapped("%s", locText("alignmentCalibration.handEyePoorFitWarning"));
		}
		ImGui::Spacing();
		if (ImGui::Button(locLabel("alignmentCalibration.restart")))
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

	case eAlignmentCalibrationMenuState::measureDelay:
	{
		if (!m_bHasDelayMeasurement)
		{
			ImGui::TextWrapped("%s", locText("alignmentCalibration.measureDelayPrompt"));
			ImGui::Spacing();
			ImGui::ProgressBar(m_delayRecordingFraction);
			ImGui::Text(locText("alignmentCalibration.cornersFoundFmt"), m_delayDetectedCornerCount,
						m_delayBoardCornerCount);
			if (!m_bDelayPatternVisible)
				ImGui::TextWrapped("%s", locText("alignmentCalibration.handEyeHintPatternNotVisible"));
		}
		else if (m_delayMeasurement.bIsValid)
		{
			ImGui::Text(locText("alignmentCalibration.measureDelayResultFmt"),
						(float)(m_delayMeasurement.delaySeconds * 1000.0),
						(float)(m_delayMeasurement.correlation * 100.0));
		}
		else
		{
			ImGui::TextWrapped("%s", getDelayFailureText(m_delayMeasurement.status));
		}
		ImGui::Spacing();

		if (m_bHasDelayMeasurement)
		{
			if (m_delayMeasurement.bIsValid)
			{
				if (ImGui::Button(locLabel("alignmentCalibration.measureDelayAccept")))
				{
					if (OnDelayAcceptEvent)
						OnDelayAcceptEvent();
				}
				ImGui::SameLine();
			}
			if (ImGui::Button(locLabel("alignmentCalibration.measureDelayRetry")))
			{
				if (OnDelayRetryEvent)
					OnDelayRetryEvent();
			}
			ImGui::SameLine();
		}
		if (ImGui::Button(locLabel("common.cancel")))
		{
			if (OnDelayCancelEvent)
				OnDelayCancelEvent();
		}
	}
	break;

	case eAlignmentCalibrationMenuState::failedVideoStartStreamRequest:
	{
		ImGui::TextWrapped("%s", locText("alignmentCalibration.failedVideoStream"));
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
