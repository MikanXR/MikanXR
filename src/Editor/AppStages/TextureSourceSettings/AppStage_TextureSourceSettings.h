// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

//-- includes -----
#include "AppStage.h"
#include "ComponentFwd.h"
#include "IMkGuiStyle.h"
#include "MkRendererFwd.h"
#include "MkShaderConstants.h"
#include "Shared/GuiDataSource_StringList.h"
#include "TextureSourceSettings/TextureSourceDisplayBuffer.h"

#include <memory>
#include <string>
#include <vector>

//-- definitions -----
// Draws one buffer of a texture source across the viewport, beside the source's own panel.
// It serves every kind of texture source through the base component's texture getters.
class AppStage_TextureSourceSettings : public AppStage
{
public:
	AppStage_TextureSourceSettings(class IEditorWindow* ownerWindow);

	inline void setSourceCameraId(MikanCameraID cameraId) { m_cameraId= cameraId; }

	inline void setTextureSourceComponent(TextureSourceComponentPtr textureSourceComponent)
	{
		m_textureSourceComponent= textureSourceComponent;
	}

	virtual void enter() override;
	virtual void update(float deltaSeconds) override;
	virtual void onGui() override;
	virtual void render(IMkViewportPtr targetViewport) override;
	virtual void exit() override;

	static const char* APP_STAGE_NAME;

protected:
	// What render draws for the chosen buffer. The texture is null when the source has none.
	struct DisplayTexture
	{
		IMkTexturePtr texture;
		IMkTriangulatedMeshPtr fullscreenQuad;
		eUniformSemantic textureSemantic;
	};
	DisplayTexture getDisplayTexture() const;
	// The line the viewport shows in place of a missing texture
	std::string getNoTextureText() const;
	void addTextureSourcePanel(TextureSourceComponentPtr textureSourceComponent);
	bool getHasDepthAndShadowSources() const;

	// UI Events
	void onReturnEvent();

	// Remote Control
	bool handleRemoteControlCommand(const std::string& command, const std::vector<std::string>& parameters,
									std::vector<std::string>& outResults);
	bool handleGetTextureSourceComponentId(std::vector<std::string>& outResults);
	bool handleReturnRequest(std::vector<std::string>& outResults);
	bool handleGetDisplayBuffer(std::vector<std::string>& outResults);
	bool handleSetDisplayBuffer(const std::vector<std::string>& parameters, std::vector<std::string>& outResults);
	bool handleStatusRequest(std::vector<std::string>& outResults);

	MikanCameraID m_cameraId= INVALID_MIKAN_ID;
	TextureSourceComponentWeakPtr m_textureSourceComponent;
	IMkTriangulatedMeshPtr m_fullscreenRGBQuad;
	IMkTriangulatedMeshPtr m_fullscreenRGBAQuad;
	IMkTriangulatedMeshPtr m_fullscreenAlphaQuad;
	IMkTriangulatedMeshPtr m_fullscreenDepthUnpackQuad;

	// The buffers the source offers, in the order the combo lists them
	std::vector<eTextureSourceDisplayBufferType> m_offeredDisplayBuffers;
	eTextureSourceDisplayBufferType m_displayBufferType= eTextureSourceDisplayBufferType::Color;
	GuiDataSource_StringList m_displayBufferDataSource;
	MkGuiStyleConstPtr m_panelGuiStyle;
	// The side panel's width in pixels, as last drawn
	float m_sidePanelWidth= 0.f;

	float m_newFrameTimer= 0.f;
	// The camera the stage last sent a frame event for
	MikanCameraID m_frameEventCameraId= INVALID_MIKAN_ID;
	static constexpr float k_newFrameTimerDuration= 1.f / 30.f;
};
