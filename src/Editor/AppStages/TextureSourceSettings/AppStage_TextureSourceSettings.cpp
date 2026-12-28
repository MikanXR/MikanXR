// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

//-- inludes -----
#include "App.h"
#include "ClientTextureSourceComponent.h"
#include "CameraComponent.h"
#include "CameraObjectSystem.h"
#include "CameraRequestHandler.h"
#include "CompositorComponent.h"
#include "CompositorObjectSystem.h"
#include "IMkShaderCache.h"
#include "IMkTexture.h"
#include "IMkTriangulatedMesh.h"
#include "IMkGraphicsContext.h"
#include "TextureSourceSettings/AppStage_TextureSourceSettings.h"
#include "Shared/GuiPanel_ClientTextureSourceComponent.h"
#include "Shared/GuiPanel_RemoteClientTextureSourceComponent.h"
#include "Shared/GuiPanel_RemoteSharedTextureSourceComponent.h"
#include "Shared/GuiPanel_SpoutTextureSourceComponent.h"
#include "LocText.h"
#include "MainMenu/AppStage_MainMenu.h"
#include "MikanTextRenderer.h"
#include "MikanServer.h"
#include "MainWindow.h"
#include "MkGuiScopedWindow.h"
#include "MkMaterialInstance.h"
#include "MkGuiStyleManager.h"
#include "MulticastDelegate.h"
#include "RemoteClientTextureSourceComponent.h"
#include "RemoteSharedTextureSourceComponent.h"
#include "SpoutTextureSourceComponent.h"
#include "ProjectConfig.h"
#include "TextStyle.h"
#include "TextureSourceComponent.h"

#include "imgui.h"

#include <algorithm>
#include "MkGuiDrawUtils.h"

//-- constants -----
namespace
{
const char* getDisplayBufferLabelKey(eTextureSourceDisplayBufferType bufferType)
{
	switch (bufferType)
	{
	case eTextureSourceDisplayBufferType::Color:
		return "componentPanel.displayBufferColor";
	case eTextureSourceDisplayBufferType::Alpha:
		return "componentPanel.displayBufferAlpha";
	case eTextureSourceDisplayBufferType::Depth:
		return "componentPanel.displayBufferDepth";
	case eTextureSourceDisplayBufferType::Shadow:
		return "componentPanel.displayBufferShadow";
	}

	return "componentPanel.displayBufferColor";
}
} // namespace

//-- statics ----__
const char* AppStage_TextureSourceSettings::APP_STAGE_NAME= "TextureSourceSettings";

//-- public methods -----
AppStage_TextureSourceSettings::AppStage_TextureSourceSettings(IEditorWindow* ownerWindow)
	: AppStage(ownerWindow, AppStage_TextureSourceSettings::APP_STAGE_NAME)
{
}

void AppStage_TextureSourceSettings::enter()
{
	AppStage::enter();

	TextureSourceComponentPtr textureSourceComponent= m_textureSourceComponent.lock();

	// Pause all compositor components while in the texture source settings stage
	getObjectSystemOfType<CompositorObjectSystem>()->setAllCompositorsPaused(true);

	// The source's own panel (auto cleaned up on app state exit)
	addTextureSourcePanel(textureSourceComponent);

	// The buffers this source offers
	m_offeredDisplayBuffers= getOfferedDisplayBuffers(getHasDepthAndShadowSources());
	m_displayBufferType= eTextureSourceDisplayBufferType::Color;
	std::vector<std::string> displayBufferLabels;
	for (eTextureSourceDisplayBufferType bufferType : m_offeredDisplayBuffers)
	{
		displayBufferLabels.push_back(locText(getDisplayBufferLabelKey(bufferType)));
	}
	m_displayBufferDataSource.setEntries(displayBufferLabels);
	m_panelGuiStyle= m_ownerWindow->getMkGuiStyleManager()->getStyle("default_component_panel");

	// Create a meshes used to render the video frame
	IMkGraphicsContext* graphicsContext= m_ownerWindow->getGraphicsContext().get();
	IMkShaderCache* shaderCache= graphicsContext->getShaderCache();
	m_fullscreenRGBQuad= createFullscreenQuadMesh(graphicsContext, true, false);
	m_fullscreenRGBAQuad= createFullscreenQuadMesh(graphicsContext, true, true);
	m_fullscreenAlphaQuad= createFullscreenQuadMesh(
		graphicsContext, shaderCache->getMaterialByName(INTERNAL_MATERIAL_PT_FULLSCREEN_ALPHA_AS_GRAY), true);
	m_fullscreenDepthUnpackQuad= createFullscreenQuadMesh(
		graphicsContext, shaderCache->getMaterialByName(INTERNAL_MATERIAL_UNPACK_RGBA_DEPTH_TEXTURE), true);
}

// Each kind of source has a panel of its own type, and the stage shows the one that is the
// source's
void AppStage_TextureSourceSettings::addTextureSourcePanel(TextureSourceComponentPtr textureSourceComponent)
{
	GuiPanel_MikanComponent* panel= nullptr;

	if (std::dynamic_pointer_cast<ClientTextureSourceComponent>(textureSourceComponent))
	{
		panel= addGuiPanel<GuiPanel_ClientTextureSourceComponent>();
	}
	else if (std::dynamic_pointer_cast<SpoutTextureSourceComponent>(textureSourceComponent))
	{
		panel= addGuiPanel<GuiPanel_SpoutTextureSourceComponent>();
	}
	else if (std::dynamic_pointer_cast<RemoteSharedTextureSourceComponent>(textureSourceComponent))
	{
		panel= addGuiPanel<GuiPanel_RemoteSharedTextureSourceComponent>();
	}
	else if (std::dynamic_pointer_cast<RemoteClientTextureSourceComponent>(textureSourceComponent))
	{
		panel= addGuiPanel<GuiPanel_RemoteClientTextureSourceComponent>();
	}

	if (panel != nullptr)
	{
		panel->init();
		panel->setComponent(textureSourceComponent);
	}
}

bool AppStage_TextureSourceSettings::getHasDepthAndShadowSources() const
{
	TextureSourceComponentPtr textureSourceComponent= m_textureSourceComponent.lock();

	return textureSourceComponent != nullptr && textureSourceComponent->getHasDepthAndShadowSources();
}

void AppStage_TextureSourceSettings::update(float deltaSeconds)
{
	AppStage::update(deltaSeconds);

	// Manually publish fake camera frame events that emulate new video frames.
	// This forces a connected client to render new frames. A stage given no camera asks the
	// source for its client's. A client that has yet to render for any camera is waiting to
	// hear of one, and is told of the current scene's, the one it would render for.
	TextureSourceComponentPtr textureSourceComponent= m_textureSourceComponent.lock();
	MikanCameraID cameraId= m_cameraId;
	if (cameraId == INVALID_MIKAN_ID && textureSourceComponent != nullptr)
	{
		cameraId= textureSourceComponent->getPreviewCameraId();

		if (cameraId == INVALID_MIKAN_ID && textureSourceComponent->getHasDepthAndShadowSources())
		{
			CompositorComponentPtr compositor=
				getObjectSystemOfType<CompositorObjectSystem>()->getCurrentSceneCompositor();
			cameraId= compositor != nullptr ? compositor->getCameraId() : INVALID_MIKAN_ID;
		}
	}

	CameraComponentPtr cameraComponent=
		cameraId != INVALID_MIKAN_ID ? getObjectSystemOfType<CameraObjectSystem>()->getCameraById(cameraId) : nullptr;
	if (cameraComponent)
	{
		if (m_newFrameTimer <= 0.f)
		{
			if (MikanCameraNewFrameEvent newFrameEvent;
				cameraComponent->makeNewCameraFrameEvent(-1,        // Skip video frame index
														 1280, 720, // fallback render target size
														 newFrameEvent))
			{
				getOwnerWindow()->getMikanServer()->getCameraRequestHandler()->publishCameraNewFrameEvent(
					newFrameEvent);
				m_frameEventCameraId= cameraId;
			}

			m_newFrameTimer= k_newFrameTimerDuration;
		}
		else
		{
			m_newFrameTimer-= deltaSeconds;
		}
	}
}

void AppStage_TextureSourceSettings::onGui()
{
	AppStage::onGui();

	// The UI scale is ImGui's to tell, so render reads the width from here
	const float panelWidth= 415.f * MkGui::getUiScale();
	m_sidePanelWidth= panelWidth;
	const float displayWidth= m_ownerWindow->getWidth();
	const float displayHeight= m_ownerWindow->getHeight();
	// ImGui positions are desktop pixels, so the panel anchors to the main window
	const ImVec2 mainWorkPos= ImGui::GetMainViewport()->WorkPos;
	ImGui::SetNextWindowPos(ImVec2(mainWorkPos.x + displayWidth - panelWidth, mainWorkPos.y), ImGuiCond_Always);
	ImGui::SetNextWindowSize(ImVec2(panelWidth, displayHeight), ImGuiCond_Always);

	constexpr ImGuiWindowFlags k_flags=
		ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar;

	MkGuiScopedWindow panel("##TextureSourceSettings", nullptr, k_flags);
	if (!panel)
		return;

	if (ImGui::Button(locLabel("textureSourceSettings.return")))
		onReturnEvent();
	ImGui::Separator();

	// Display buffer type selector
	const auto selected= std::find(m_offeredDisplayBuffers.begin(), m_offeredDisplayBuffers.end(), m_displayBufferType);
	int selectedIndex=
		selected != m_offeredDisplayBuffers.end() ? (int)(selected - m_offeredDisplayBuffers.begin()) : 0;
	if (MkGui::drawComboBoxProperty(m_panelGuiStyle, "displayBufferType", locText("componentPanel.displayBuffer"),
									&m_displayBufferDataSource, selectedIndex)
		&& selectedIndex >= 0 && selectedIndex < (int)m_offeredDisplayBuffers.size())
	{
		m_displayBufferType= m_offeredDisplayBuffers[selectedIndex];
	}
	ImGui::Separator();

	for (IGuiPanel* guiPanel : m_guiPanels)
		guiPanel->onGui();
}

AppStage_TextureSourceSettings::DisplayTexture AppStage_TextureSourceSettings::getDisplayTexture() const
{
	DisplayTexture display= {IMkTexturePtr(), IMkTriangulatedMeshPtr(), eUniformSemantic::INVALID};
	TextureSourceComponentPtr textureSourceComponent= m_textureSourceComponent.lock();
	if (textureSourceComponent == nullptr)
	{
		return display;
	}

	switch (m_displayBufferType)
	{
	case eTextureSourceDisplayBufferType::Color:
	{
		display.texture=
			textureSourceComponent->getClientColorSourceTexture(m_cameraId, eTextureSourceColorType::colorRGBA);
		if (display.texture)
		{
			display.fullscreenQuad= m_fullscreenRGBAQuad;
			display.textureSemantic= eUniformSemantic::rgbaTexture;
		}
		else
		{
			display.texture=
				textureSourceComponent->getClientColorSourceTexture(m_cameraId, eTextureSourceColorType::colorRGB);
			display.fullscreenQuad= m_fullscreenRGBQuad;
			display.textureSemantic= eUniformSemantic::rgbTexture;
		}
	}
	break;

	case eTextureSourceDisplayBufferType::Alpha:
	{
		display.texture=
			textureSourceComponent->getClientColorSourceTexture(m_cameraId, eTextureSourceColorType::colorRGBA);
		display.fullscreenQuad= m_fullscreenAlphaQuad;
		display.textureSemantic= eUniformSemantic::rgbaTexture;
	}
	break;

	case eTextureSourceDisplayBufferType::Depth:
	{
		display.texture=
			textureSourceComponent->getClientDepthSourceTexture(m_cameraId, eTextureSourceDepthType::depthPackRGBA);
		display.fullscreenQuad= m_fullscreenDepthUnpackQuad;
		display.textureSemantic= eUniformSemantic::rgbaTexture;
	}
	break;

	// A shadow is a multiplier, drawn as the opaque picture it is
	case eTextureSourceDisplayBufferType::Shadow:
	{
		display.texture=
			textureSourceComponent->getClientColorSourceTexture(m_cameraId, eTextureSourceColorType::shadowRGB);
		display.fullscreenQuad= m_fullscreenRGBQuad;
		display.textureSemantic= eUniformSemantic::rgbTexture;
	}
	break;
	};

	return display;
}

std::string AppStage_TextureSourceSettings::getNoTextureText() const
{
	TextureSourceComponentPtr textureSourceComponent= m_textureSourceComponent.lock();
	auto remoteSource= std::dynamic_pointer_cast<RemoteInvitationTextureSourceComponent>(textureSourceComponent);
	if (remoteSource == nullptr)
	{
		return locText("textureSourceSettings.noTexture");
	}

	const RemoteClientStatus& status= remoteSource->getInvitationStatus();
	switch (remoteSource->getStanding())
	{
	case eRemoteSourceStanding::notInvited:
		return locText("textureSourceSettings.remoteNotInvited");
	case eRemoteSourceStanding::waitingForClient:
		return status.lobbyCode.empty()
				   ? std::string(locText("textureSourceSettings.remoteOpening"))
				   : locFormat("textureSourceSettings.remoteWaitingForClientFmt", status.lobbyCode.c_str());
	case eRemoteSourceStanding::clientWaiting:
		return locFormat("textureSourceSettings.remoteClientWaitingFmt", status.clientName.c_str());
	case eRemoteSourceStanding::connecting:
		return locText("textureSourceSettings.remoteConnecting");
	case eRemoteSourceStanding::noPicture:
		return locText("textureSourceSettings.remoteNoPicture");
	// Pictures arrive, and the client sends none for the chosen buffer
	case eRemoteSourceStanding::linkTooSlow:
	case eRemoteSourceStanding::receiving:
		return locText("textureSourceSettings.remoteNoBuffer");
	case eRemoteSourceStanding::ended:
		break;
	}

	return status.endReason.empty() ? std::string(locText("textureSourceSettings.remoteEnded"))
									: locFormat("textureSourceSettings.remoteEndedFmt", status.endReason.c_str());
}

void AppStage_TextureSourceSettings::render(IMkViewportPtr targetViewport)
{
	AppStage::render(targetViewport);

	const DisplayTexture display= getDisplayTexture();

	if (display.texture && display.fullscreenQuad)
	{
		MkMaterialInstancePtr materialInstance= display.fullscreenQuad->getMaterialInstance();
		MkMaterialConstPtr material= materialInstance->getMaterial();

		if (auto materialBinding= material->bindMaterial())
		{
			// Bind the chosen buffer's texture
			materialInstance->setTextureBySemantic(display.textureSemantic, display.texture);

			// Draw it across the viewport
			if (auto materialInstanceBinding= materialInstance->bindMaterialInstance(materialBinding))
			{
				display.fullscreenQuad->drawElements();
			}
		}
	}
	else
	{
		// Centered in what the side panel leaves of the window
		TextStyle style= getDefaultTextStyle();
		style.horizontalAlignment= eHorizontalTextAlignment::Middle;
		style.verticalAlignment= eVerticalTextAlignment::Middle;
		const glm::vec2 center((m_ownerWindow->getWidth() - m_sidePanelWidth) * 0.5f,
							   m_ownerWindow->getHeight() * 0.5f);
		drawTextAtScreenPosition(getGraphicsContext(), style, center, L"%hs", getNoTextureText().c_str());
	}
}

void AppStage_TextureSourceSettings::exit()
{
	// A client takes a frame event to mean it renders one frame for each. Behind a camera
	// whose clients run free no compositor sends another, so the client is told the camera's
	// properties, which is what returns it to its own clock.
	CameraComponentPtr cameraComponent=
		m_frameEventCameraId != INVALID_MIKAN_ID
			? getObjectSystemOfType<CameraObjectSystem>()->getCameraById(m_frameEventCameraId)
			: nullptr;
	if (cameraComponent != nullptr
		&& cameraComponent->getEffectiveFrameSyncMode() != MikanCameraFrameSyncMode_VideoFrame)
	{
		if (MikanCameraNewPropertiesEvent propertiesEvent;
			cameraComponent->makeCameraPropertiesEvent(0, 0, propertiesEvent))
		{
			getOwnerWindow()->getMikanServer()->getCameraRequestHandler()->publishCameraNewPropertiesEvent(
				propertiesEvent);
		}
	}
	m_frameEventCameraId= INVALID_MIKAN_ID;

	// Resume all compositor components when exiting the texture source settings stage
	getObjectSystemOfType<CompositorObjectSystem>()->setAllCompositorsPaused(false);

	AppStage::exit();
}

void AppStage_TextureSourceSettings::onReturnEvent() { getOwnerWindow()->popAppState(); }

// Remote Control
bool AppStage_TextureSourceSettings::handleRemoteControlCommand(const std::string& command,
																const std::vector<std::string>& parameters,
																std::vector<std::string>& outResults)
{
	if (command == "get_texture_source_component_id")
	{
		return handleGetTextureSourceComponentId(outResults);
	}
	else if (command == "return")
	{
		return handleReturnRequest(outResults);
	}
	else if (command == "get_display_buffer")
	{
		return handleGetDisplayBuffer(outResults);
	}
	else if (command == "set_display_buffer")
	{
		return handleSetDisplayBuffer(parameters, outResults);
	}
	else if (command == "status")
	{
		return handleStatusRequest(outResults);
	}

	return AppStage::handleRemoteControlCommand(command, parameters, outResults);
}

bool AppStage_TextureSourceSettings::handleGetTextureSourceComponentId(std::vector<std::string>& outResults)
{
	TextureSourceComponentPtr textureSource= m_textureSourceComponent.lock();
	MikanTextureSourceID textureSourceId= textureSource ? textureSource->getComponentId() : INVALID_MIKAN_ID;
	outResults.push_back(std::to_string(textureSourceId));

	return true;
}

bool AppStage_TextureSourceSettings::handleReturnRequest(std::vector<std::string>& outResults)
{
	getOwnerWindow()->popAppState();
	outResults.push_back(IRemoteControllable::k_success);
	return true;
}

bool AppStage_TextureSourceSettings::handleGetDisplayBuffer(std::vector<std::string>& outResults)
{
	outResults.push_back(getDisplayBufferName(m_displayBufferType));
	return true;
}

bool AppStage_TextureSourceSettings::handleSetDisplayBuffer(const std::vector<std::string>& parameters,
															std::vector<std::string>& outResults)
{
	eTextureSourceDisplayBufferType bufferType= eTextureSourceDisplayBufferType::Color;
	if (parameters.size() != 1 || !tryParseDisplayBufferName(parameters[0], bufferType))
	{
		outResults.push_back("usage: set_display_buffer <color|alpha|depth|shadow>");
		return false;
	}

	if (!isDisplayBufferOffered(bufferType, getHasDepthAndShadowSources()))
	{
		outResults.push_back("the texture source has no " + parameters[0] + " buffer");
		return false;
	}

	m_displayBufferType= bufferType;
	outResults.push_back(IRemoteControllable::k_success);
	return true;
}

bool AppStage_TextureSourceSettings::handleStatusRequest(std::vector<std::string>& outResults)
{
	const DisplayTexture display= getDisplayTexture();
	const bool bHasTexture= display.texture != nullptr;

	outResults.push_back(std::string("buffer ") + getDisplayBufferName(m_displayBufferType));
	outResults.push_back(std::string("has_texture ") + (bHasTexture ? "true" : "false"));
	outResults.push_back("size " + std::to_string(bHasTexture ? display.texture->getTextureWidth() : 0) + "x"
						 + std::to_string(bHasTexture ? display.texture->getTextureHeight() : 0));

	TextureSourceComponentPtr textureSourceComponent= m_textureSourceComponent.lock();
	if (auto remoteSource= std::dynamic_pointer_cast<RemoteInvitationTextureSourceComponent>(textureSourceComponent))
	{
		outResults.push_back(std::string("standing ") + getRemoteSourceStandingName(remoteSource->getStanding()));
	}

	return true;
}
