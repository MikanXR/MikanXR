// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

//-- includes -----
#include "AppStage.h"
#include "ComponentFwd.h"
#include "Constants_AlignmentCalibration.h"
#include "MikanRendererFwd.h"
#include "VideoDisplayConstants.h"
#include "VRDevicePoseView.h"

#include <memory>

class GuiPanel_AlignmentCalibration;
class GuiPanel_AlignmentCameraSettings;

//-- definitions -----
class AppStage_AlignmentCalibration : public AppStage
{
public:
	static const char* APP_STAGE_NAME;

	AppStage_AlignmentCalibration(class IEditorWindow* ownerWindow);
	virtual ~AppStage_AlignmentCalibration();

	static bool tryEnterAlignmentCalibration(AppStage* fromAppStage, CameraComponentPtr forCameraComponent);

	void setBypassCalibrationFlag(bool flag);
	void setTargetCameraComponent(CameraComponentPtr cameraComponent);
	void setVideoSourceComponent(VideoSourceComponentPtr videoSourceComponent);
	void setCameraPuckPose(VRDevicePoseViewPtr cameraPuckPose);
	void setMatPuckPose(VRDevicePoseViewPtr matPuckPose);

	// -- AppStage -- //
	virtual void enter() override;
	virtual void exit() override;
	virtual void update(float deltaSeconds) override;
	virtual void onGui() override;
	virtual void render(IMkViewportPtr targetViewport) override;

protected:
	void setupTrackerPoseCalibrator();
	void updateHandEyeCaptureStatus();
	void onHandEyeSolveFailed();
	void updateXRViewTransform();
	void renderVRDevices(IMkCameraConstPtr camera);
	void renderVRStageViewDebug();
	void setMenuState(eAlignmentCalibrationMenuState newState);

	// Calibration Model UI Events
	void onBeginEvent();
	void onRestartEvent();
	void onCancelEvent();
	void onReturnEvent();
	void onChessboardStabilityChangedEvent(bool bIsStable);
	void onMeasureDelayEvent();
	void onDelayAcceptEvent();
	void onDelayRetryEvent();
	void onDelayCancelEvent();

	bool tryBeginCapture();
	bool tryRestartCapture();
	bool tryBeginMeasureDelay();
	void endMeasureDelay();

	// Camera Settings Model UI Events
	void onViewportModeChanged(eAlignmentCalibrationViewpointMode newViewMode);
	void onTrackingDelayChanged(float newTrackingDelaySeconds);

	// Remote Control
	virtual bool handleRemoteControlCommand(const std::string& command, const std::vector<std::string>& parameters,
											std::vector<std::string>& outResults) override;
	bool handleGetStateCommand(std::vector<std::string>& outResults);
	bool handleGetChessboardStabilityCommand(std::vector<std::string>& outResults);
	bool handleBeginCommand(std::vector<std::string>& outResults);
	bool handleRestartCommand(std::vector<std::string>& outResults);
	bool handleMeasureDelayCommand(std::vector<std::string>& outResults);

private:
	class GuiPanel_AlignmentCalibration* m_calibrationPanel= nullptr;
	class GuiPanel_AlignmentCameraSettings* m_cameraSettingsPanel= nullptr;

	bool m_bypassCalibrationFlag= false;
	CameraComponentPtr m_targetCameraComponent;
	VideoSourceComponentPtr m_videoSourceComponent;

	// Tracking pucks used for calibration. A volume with no ChArUco mat mount has
	// no mat puck, and the alignment is then solved from the camera puck alone.
	VRDevicePoseViewPtr m_cameraPuckPose_VRSystemSpace;
	VRDevicePoseViewPtr m_matPuckPose_VRSystemSpace;

	class ITrackerPoseCalibrator* m_trackerPoseCalibrator;
	// The same calibrator when it is the single-puck one, null otherwise
	class MonoLensHandEyeCalibrator* m_handEyeCalibrator= nullptr;
	// Measures the delay between the video and the camera puck
	class TrackerDelayCalibrator* m_delayCalibrator= nullptr;
	// The state a delay measurement returns to
	eAlignmentCalibrationMenuState m_stateBeforeMeasureDelay= eAlignmentCalibrationMenuState::verifySetup;
	class VideoFrameDistortionView* m_monoDistortionView;

	MkScenePtr m_scene;
	MikanCameraPtr m_mkCalibrationView;
	MikanCameraPtr m_mkStageView;
	MikanCameraPtr m_mkXRView;
	IMkFrameBufferPtr m_frameBuffer;
	IMkTriangulatedMeshPtr m_fullscreenRGBQuad;
};