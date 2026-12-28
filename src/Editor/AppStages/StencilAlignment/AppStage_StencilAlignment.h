// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

//-- includes -----
#include "AppStage.h"
#include "StencilAligner.h"
#include "ColliderQuery.h"
#include "Constants_StencilAlignment.h"
#include "ComponentFwd.h"
#include "MikanRendererFwd.h"
#include "VideoDisplayConstants.h"
#include <memory>

class GuiPanel_StencilAlignment;

//-- definitions -----
class AppStage_StencilAlignment : public AppStage
{
public:
	static const char* APP_STAGE_NAME;

	AppStage_StencilAlignment(class IEditorWindow* ownerWindow);
	virtual ~AppStage_StencilAlignment();

	inline void setSourceCamera(CameraComponentPtr camera) { m_cameraComponent= camera; }
	inline void setTargetStencil(ModelStencilComponentPtr stencil) { m_targetStencilComponent= stencil; }

	virtual void enter() override;
	virtual void exit() override;
	virtual void update(float deltaSeconds) override;
	virtual void onGui() override;
	virtual void render(IMkViewportPtr targetViewport) override;

	// -- IRemoteControllable Interface -- //
	virtual bool handleRemoteControlCommand(const std::string& command, const std::vector<std::string>& parameters,
											std::vector<std::string>& outResults) override;

protected:
	void setupStencilAligner();
	bool isFrameHeld() const;
	void fitViewportBesidePanel();
	void updateVRCamera();
	void renderStencilScene();
	void setMenuState(eStencilAlignmentMenuState newState);

	// Viewport Events
	void onMouseRayChanged(const glm::vec3& rayOrigin, const glm::vec3& rayDir);
	void onMouseRayButtonUp(const glm::vec3& rayOrigin, const glm::vec3& rayDir, int button);

	// Panel Events
	void onBeginEvent();
	void onRestartEvent();
	void onApplyEvent();
	void onCancelEvent();

	void appendResultLines(std::vector<std::string>& outResults) const;

private:
	class GuiPanel_StencilAlignment* m_calibrationPanel= nullptr;

	CameraComponentPtr m_cameraComponent;
	VideoSourceComponentPtr m_videoSourceComponent;

	StencilAligner* m_stencilAligner;
	class VideoFrameDistortionView* m_monoDistortionView;

	ModelStencilComponentPtr m_targetStencilComponent;
	glm::vec3 m_boundingSphereCenter= glm::vec3(0.f);
	float m_boundingSphereRadius= 1.f;

	ColliderRaycastHitResult m_hoverResult;

	MkScenePtr m_scene;
	MikanCameraPtr m_mkCamera;
	IMkFrameBufferPtr m_frameBuffer;
	IMkTriangulatedMeshPtr m_fullscreenRGBQuad;
};
