// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

//-- includes -----
#include "AppStage.h"
#include "ComponentFwd.h"
#include "Constants_MonoLensCalibration.h"
#include "MikanVideoSourceTypes.h"
#include "VideoDisplayConstants.h"
#include <memory>

class GuiPanel_MonoLensCalibration;
class GuiPanel_MonoCameraSettings;

//-- definitions -----
class AppStage_MonoLensCalibration : public AppStage
{
public:
	static const char* APP_STAGE_NAME;

	AppStage_MonoLensCalibration(class IEditorWindow* ownerWindow);
	virtual ~AppStage_MonoLensCalibration();

	void setBypassCalibrationFlag(bool flag);
	void setVideoSourceComponent(VideoSourceComponentPtr videoSourceComponent);

	virtual void enter() override;
	virtual void exit() override;
	virtual void update(float deltaSeconds) override;
	virtual void onGui() override;
	virtual void render(IMkViewportPtr targetViewport) override;

protected:
	void setMenuState(eMonoLensCalibrationMenuState newState);
	void setupMonoLensCalibrator();

	// Calibration Model UI Events
	void onRestartEvent();
	void onReturnEvent();
	void onCancelEvent();

	// Camera Settings Model UI Events
	void onVideoDisplayModeChanged(eVideoDisplayMode newDisplayMode);

	// Remote Control
	virtual bool handleRemoteControlCommand(const std::string& command, const std::vector<std::string>& parameters,
											std::vector<std::string>& outResults) override;
	bool handleGetStateCommand(std::vector<std::string>& outResults);
	bool handleGetSamplesNeededCommand(std::vector<std::string>& outResults);

private:
	class GuiPanel_MonoLensCalibration* m_calibrationPanel= nullptr;
	class GuiPanel_MonoCameraSettings* m_cameraSettingsPanel= nullptr;

	bool m_bypassCalibrationFlag= false;
	VideoSourceComponentPtr m_videoSourceComponent;
	class MonoLensDistortionCalibrator* m_monoLensCalibrator;
	// Draws what the calibrator's finder found over the view. The calibrator owns the finder.
	class VideoFramePatternFinder* m_patternOverlay= nullptr;
	class VideoFrameDistortionView* m_monoDistortionView;
	// The lens the video source had on entry, which a restart puts back on the view
	MikanMonoIntrinsics m_originalIntrinsics;
};