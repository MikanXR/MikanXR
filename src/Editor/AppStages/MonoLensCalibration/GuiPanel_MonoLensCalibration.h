// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "Constants_MonoLensCalibration.h"
#include "Shared/GuiPanel.h"

#include <functional>

class AppStage;

class GuiPanel_MonoLensCalibration : public GuiPanel
{
public:
	GuiPanel_MonoLensCalibration(AppStage* ownerAppStage)
		: GuiPanel(ownerAppStage)
	{
	}
	virtual void onGui() override;

	bool getBypassCalibrationFlag() const { return m_bypassCalibrationFlag; }
	void setBypassCalibrationFlag(bool flag) { m_bypassCalibrationFlag= flag; }

	eMonoLensCalibrationMenuState getMenuState() const { return m_menuState; }
	void setMenuState(eMonoLensCalibrationMenuState newState) { m_menuState= newState; }

	void setCalibrationFraction(float fraction) { m_calibrationPercent= fraction * 100.f; }

	bool getCurrentImagePointsValid() const { return m_areCurrentImagePointsValid; }
	void setCurrentImagePointsValid(bool valid) { m_areCurrentImagePointsValid= valid; }

	// The boards captured so far against the number wanted, and how many of them
	// were tilted against the number that must be
	void setCaptureCounts(int capturedCount, int desiredCount, int tiltedCount, int tiltedNeededCount);
	// How still the board in view is being held, from 0 to 1. A capture is taken at 1.
	void setStabilityFraction(float fraction) { m_stabilityFraction= fraction; }
	// Whether only a tilted board is being taken now
	void setWantsTiltedSample(bool wantsTilted) { m_wantsTiltedSample= wantsTilted; }
	// The captures the solve has dropped for not fitting the rest
	void setDroppedSampleCount(int droppedCount) { m_droppedSampleCount= droppedCount; }

	float getReprojectionError() const { return m_reprojectionError; }
	void setReprojectionError(float error) { m_reprojectionError= error; }

	void resetCalibrationState();

	std::function<void()> OnCancelEvent;
	std::function<void()> OnRestartEvent;
	std::function<void()> OnReturnEvent;

private:
	eMonoLensCalibrationMenuState m_menuState= eMonoLensCalibrationMenuState::inactive;
	bool m_areCurrentImagePointsValid= false;
	int m_capturedCount= 0;
	int m_desiredCount= 0;
	int m_tiltedCount= 0;
	int m_tiltedNeededCount= 0;
	float m_stabilityFraction= 0.f;
	bool m_wantsTiltedSample= false;
	int m_droppedSampleCount= 0;
	float m_calibrationPercent= 0.f;
	float m_reprojectionError= 0.f;
	bool m_bypassCalibrationFlag= false;
};
