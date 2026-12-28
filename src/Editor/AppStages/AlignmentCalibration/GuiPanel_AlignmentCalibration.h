// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "Constants_AlignmentCalibration.h"
#include "HandEyeMath.h"
#include "MonoLensHandEyeCalibrator.h"
#include "TemporalAlignmentMath.h"
#include "Shared/GuiPanel.h"

#include <functional>

class AppStage;

class GuiPanel_AlignmentCalibration : public GuiPanel
{
public:
	GuiPanel_AlignmentCalibration(AppStage* ownerAppStage)
		: GuiPanel(ownerAppStage)
	{
	}
	virtual void onGui() override;

	bool getBypassCalibrationFlag() const { return m_bypassCalibrationFlag; }
	void setBypassCalibrationFlag(bool flag) { m_bypassCalibrationFlag= flag; }

	eAlignmentCalibrationMenuState getMenuState() const { return m_menuState; }
	void setMenuState(eAlignmentCalibrationMenuState newState) { m_menuState= newState; }

	void setCalibrationFraction(float fraction) { m_calibrationPercent= fraction * 100.f; }

	// A single-puck alignment has its own instructions, capture readout, and fit quality
	void setHandEyeMode(bool bHandEyeMode) { m_bHandEyeMode= bHandEyeMode; }
	void setHandEyeCaptureStatus(int sampleCount, int desiredSampleCount, float rotationCoverageFraction,
								 eHandEyeCaptureHint hint);
	void setHandEyeCornerCount(int detectedCornerCount, int boardCornerCount);
	void setHandEyeSolveQuality(float rmsErrorPixels, bool bIsPoorFit);
	void setHandEyeSolveFailure(eHandEyeSolveStatus status);
	void clearHandEyeSolveResults();

	// The recording a delay measurement makes, then what it measured
	void setDelayRecordingStatus(float progressFraction, bool bPatternVisible, int detectedCornerCount,
								 int boardCornerCount);
	void setDelayMeasurement(const SignalDelayResults& results);
	void clearDelayMeasurement() { m_bHasDelayMeasurement= false; }

	bool getCurrentChessboardValid() const { return m_isCurrentChessboardValid; }
	void setCurrentChessboardValid(bool valid);

	bool getCurrentChessboardStable() const { return m_isCurrentChessboardStable; }
	void setCurrentChessboardStable(bool stable);
	void updateChessboardStabilityTimer(float deltaTime);

	std::function<void()> OnBeginEvent;
	std::function<void()> OnRestartEvent;
	std::function<void()> OnCancelEvent;
	std::function<void()> OnReturnEvent;
	std::function<void(bool)> OnChessboardStabilityChangedEvent;
	std::function<void()> OnDelayAcceptEvent;
	std::function<void()> OnDelayRetryEvent;
	std::function<void()> OnDelayCancelEvent;

private:
	static constexpr float k_chessboardStabilityDuration= 1.0f;

	eAlignmentCalibrationMenuState m_menuState= eAlignmentCalibrationMenuState::inactive;
	float m_calibrationPercent= 0.f;
	bool m_bypassCalibrationFlag= false;
	bool m_isCurrentChessboardValid= false;
	bool m_isCurrentChessboardStable= false;
	float m_chessboardStabilityTimer= 0.f;

	bool m_bHandEyeMode= false;
	int m_handEyeSampleCount= 0;
	int m_handEyeDesiredSampleCount= 0;
	float m_handEyeRotationCoverageFraction= 0.f;
	eHandEyeCaptureHint m_handEyeHint= eHandEyeCaptureHint::patternNotVisible;
	int m_handEyeDetectedCornerCount= 0;
	int m_handEyeBoardCornerCount= 0;
	bool m_bHasHandEyeSolveQuality= false;
	float m_handEyeRmsErrorPixels= 0.f;
	bool m_bHandEyePoorFit= false;
	// The reason the last solve failed, success while there is none to report
	eHandEyeSolveStatus m_handEyeSolveFailure= eHandEyeSolveStatus::success;

	float m_delayRecordingFraction= 0.f;
	bool m_bDelayPatternVisible= false;
	int m_delayDetectedCornerCount= 0;
	int m_delayBoardCornerCount= 0;
	bool m_bHasDelayMeasurement= false;
	SignalDelayResults m_delayMeasurement;
};
