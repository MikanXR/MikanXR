// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

//-- includes -----
#include "StencilAlignment/AppStage_StencilAlignment.h"
#include "StencilAlignment/GuiPanel_StencilAlignment.h"
#include "App.h"
#include "CameraComponent.h"
#include "Colors.h"
#include "CalibrationRenderHelpers.h"
#include "MikanCamera.h"
#include "IMkFrameBuffer.h"
#include "IMkGraphicsContext.h"
#include "MikanLineRenderer.h"
#include "MkMaterial.h"
#include "MkMaterialInstance.h"
#include "MikanModelResourceManager.h"
#include "MikanRenderModelResource.h"
#include "MkScopedObjectBinding.h"
#include "IMkStaticMeshInstance.h"
#include "MkScene.h"
#include "MkStateModifiers.h"
#include "MkStateStack.h"
#include "MikanTextRenderer.h"
#include "IMkLineRenderer.h"
#include "IMkTextRenderer.h"
#include "IMkTriangulatedMesh.h"
#include "MikanViewport.h"
#include "IMkWireframeMesh.h"
#include "InputManager.h"
#include "MainWindow.h"
#include "MathTypeConversion.h"
#include "MathUtility.h"
#include "MeshColliderComponent.h"
#include "ModelStencilComponent.h"
#include "ProjectConfig.h"
#include "StencilUtils.h"
#include "StencilComponent.h"
#include "StringUtils.h"
#include "TextStyle.h"
#include "VideoFrameDistortionView.h"
#include "VRObjectSystem.h"
#include "VRDeviceComponent.h"
#include "VideoSourceComponent.h"

#include "glm/gtc/quaternion.hpp"

#include "MkGuiScopedWindow.h"

#include "imgui.h"
#include "MkGuiDrawUtils.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

//-- statics ----
const char* AppStage_StencilAlignment::APP_STAGE_NAME= "StencilAlignment";

static float getPanelWidth() { return 415.f * MkGui::getUiScale(); }

//-- public methods -----
AppStage_StencilAlignment::AppStage_StencilAlignment(IEditorWindow* ownerWindow)
	: AppStage(ownerWindow, AppStage_StencilAlignment::APP_STAGE_NAME)
	, m_videoSourceComponent()
	, m_stencilAligner(nullptr)
	, m_monoDistortionView(nullptr)
	, m_scene(std::make_shared<MkScene>())
	, m_mkCamera(nullptr)
	, m_frameBuffer(createMkFrameBuffer())
	, m_fullscreenRGBQuad(createFullscreenQuadMesh(ownerWindow->getGraphicsContext().get(), false))
{
}

AppStage_StencilAlignment::~AppStage_StencilAlignment() {}

void AppStage_StencilAlignment::enter()
{
	AppStage::enter();

	assert(m_cameraComponent);
	m_videoSourceComponent= m_cameraComponent->getVideoSourceComponent();
	assert(m_videoSourceComponent);

	// Listen for mouse ray events
	MikanViewportPtr viewport= getFirstViewport();
	viewport->OnMouseRayChanged+= MakeDelegate(this, &AppStage_StencilAlignment::onMouseRayChanged);
	viewport->OnMouseRayButtonUp+= MakeDelegate(this, &AppStage_StencilAlignment::onMouseRayButtonUp);

	// Create a new camera to view the scene
	m_mkCamera= viewport->getCurrentMikanCamera();
	m_mkCamera->setCameraMovementMode(eCameraMovementMode::stationary);

	// Center the orbit camera on the stencil model
	updateVRCamera();

	// Make sure the camera doing the 3d rendering has the same
	// fov and aspect ration as the real camera
	MikanVideoSourceIntrinsics cameraIntrinsics;
	m_videoSourceComponent->getCameraIntrinsics(cameraIntrinsics);
	m_mkCamera->applyMonoCameraIntrinsics(&cameraIntrinsics);

	// Create a frame buffer to render the scene into using the resolution and fov from the camera intrinsics
	const MikanMonoIntrinsics& monoIntrinsics= cameraIntrinsics.getMonoIntrinsics();
	m_frameBuffer->setName("StencilAlignment");
	m_frameBuffer->setSize(monoIntrinsics.pixel_width, monoIntrinsics.pixel_height);
	m_frameBuffer->setFrameBufferType(IMkFrameBuffer::eFrameBufferType::COLOR);
	m_frameBuffer->createResources();

	// Add the stencil's wireframe meshes to the scene. The wireframe is this stage's view of the
	// stencil whatever display mode the project view left it in.
	if (m_targetStencilComponent)
	{
		for (IMkStaticMeshInstancePtr meshInstance : m_targetStencilComponent->getWireframeMeshes())
		{
			meshInstance->setVisible(true);
			m_scene->addInstance(meshInstance);
		}
	}

	// Create the distortion view (acts as stream ownership token)
	m_monoDistortionView= new VideoFrameDistortionView(m_videoSourceComponent, eVideoFrameProcessorMode::CALIBRATION);
	m_monoDistortionView->setVideoDisplayMode(eVideoDisplayMode::mode_undistored);

	// Register as a stream consumer — update() drives the retry loop
	m_videoSourceComponent->startVideoStream(m_monoDistortionView);
	eStencilAlignmentMenuState newState= eStencilAlignmentMenuState::pendingVideoStart;

	// Create app stage GUI panels
	// (Auto cleaned up on app state exit)
	{
		m_calibrationPanel= addGuiPanel<GuiPanel_StencilAlignment>();
		m_calibrationPanel->OnBeginEvent= [this]() { onBeginEvent(); };
		m_calibrationPanel->OnRestartEvent= [this]() { onRestartEvent(); };
		m_calibrationPanel->OnApplyEvent= [this]() { onApplyEvent(); };
		m_calibrationPanel->OnCancelEvent= [this]() { onCancelEvent(); };
		m_calibrationPanel->OnChangeStateEvent= [this](eStencilAlignmentMenuState newMenuState)
		{ setMenuState(newMenuState); };
	}

	setMenuState(newState);
}

void AppStage_StencilAlignment::exit()
{
	setMenuState(eStencilAlignmentMenuState::inactive);

	// Stop listening to mouse ray events
	MikanViewportPtr viewport= getFirstViewport();
	viewport->OnMouseRayChanged-= MakeDelegate(this, &AppStage_StencilAlignment::onMouseRayChanged);
	viewport->OnMouseRayButtonUp-= MakeDelegate(this, &AppStage_StencilAlignment::onMouseRayButtonUp);

	// Hand the wireframe back in its idle color, since hovering here recolors it
	if (m_targetStencilComponent)
	{
		for (IMkStaticMeshInstancePtr meshInstance : m_targetStencilComponent->getWireframeMeshes())
		{
			meshInstance->getMaterialInstance()->setVec4BySemantic(eUniformSemantic::diffuseColorRGBA,
																   glm::vec4(Colors::DarkGray, 1.f));
		}
	}

	// Forget about the stencil we were aligning
	m_targetStencilComponent= nullptr;

	// Forget about the camera
	m_mkCamera= nullptr;

	// Forget about the stencil model we added
	m_scene->removeAllInstances();

	// Free the aligner
	if (m_stencilAligner != nullptr)
	{
		delete m_stencilAligner;
		m_stencilAligner= nullptr;
	}

	if (m_videoSourceComponent)
	{
		// Release stream ownership then free the view
		if (m_monoDistortionView != nullptr)
		{
			m_videoSourceComponent->stopVideoStream(m_monoDistortionView);
			delete m_monoDistortionView;
			m_monoDistortionView= nullptr;
		}
		m_videoSourceComponent= nullptr;
	}

	AppStage::exit();
}

void AppStage_StencilAlignment::setupStencilAligner()
{
	// Create a aligner to calibrate the stencil
	// (m_monoDistortionView is already created in enter())
	m_stencilAligner= new StencilAligner(m_cameraComponent, m_monoDistortionView, m_targetStencilComponent);
	m_calibrationPanel->setStencilAligner(m_stencilAligner);
}

void AppStage_StencilAlignment::fitViewportBesidePanel()
{
	// The panel would hide a third of the picture, so the picture takes the space left of it,
	// at its own aspect ratio
	const float areaWidth= std::max(m_ownerWindow->getWidth() - getPanelWidth(), 1.f);
	const float areaHeight= std::max((float)m_ownerWindow->getHeight(), 1.f);
	const float pictureWidth= (float)m_frameBuffer->getWidth();
	const float pictureHeight= (float)m_frameBuffer->getHeight();
	const float scale= std::min(areaWidth / pictureWidth, areaHeight / pictureHeight);

	const glm::vec2 viewportSize(pictureWidth * scale, pictureHeight * scale);
	const glm::vec2 viewportOrigin= (glm::vec2(areaWidth, areaHeight) - viewportSize) * 0.5f;
	getFirstViewport()->setViewport(glm::i32vec2(viewportOrigin), glm::i32vec2(viewportSize));
}

bool AppStage_StencilAlignment::isFrameHeld() const
{
	return m_calibrationPanel->getMenuState() >= eStencilAlignmentMenuState::capturePixel;
}

void AppStage_StencilAlignment::updateVRCamera()
{
	if (!m_targetStencilComponent)
		return;

	bool bValidBoundingSphere= false;

	m_boundingSphereCenter= glm::vec3();
	m_boundingSphereRadius= 1.f;

	for (auto colliderComponent : m_targetStencilComponent->getColliderComponents())
	{
		glm::vec3 colliderCenter;
		float colliderRadius;
		if (colliderComponent->getBoundingSphere(colliderCenter, colliderRadius))
		{
			if (bValidBoundingSphere)
			{
				glm_sphere_union(m_boundingSphereCenter, m_boundingSphereRadius, colliderCenter, colliderRadius,
								 m_boundingSphereCenter, m_boundingSphereRadius);
			}
			else
			{
				m_boundingSphereCenter= colliderCenter;
				m_boundingSphereRadius= colliderRadius;
				bValidBoundingSphere= true;
			}
		}
	}

	if (bValidBoundingSphere)
	{
		m_mkCamera->setOrbitTargetPosition(m_boundingSphereCenter);
		m_mkCamera->setOrbitLocation(0.f, 0.f, m_boundingSphereRadius * 5.0f);
	}
}

void AppStage_StencilAlignment::update(float deltaSeconds)
{
	AppStage::update(deltaSeconds);

	// Every frame, since the window can be resized and the UI scale changed
	fitViewportBesidePanel();

	switch (m_calibrationPanel->getMenuState())
	{
	case eStencilAlignmentMenuState::pendingVideoStart:
	{
		// Wait until the distortion view has a valid frame size (stream started + first frame size known)
		if (m_monoDistortionView->isReceivingFrames())
		{
			setupStencilAligner();
			setMenuState(eStencilAlignmentMenuState::verifyInitialCameraSetup);
		}
		else if (m_videoSourceComponent->getVideoStreamingStatus() == eVideoStreamingStatus::failed)
		{
			setMenuState(eStencilAlignmentMenuState::failedVideoStartStreamRequest);
		}
	}
	break;
	case eStencilAlignmentMenuState::verifyInitialCameraSetup:
	{
		m_monoDistortionView->readAndProcessVideoFrame();
	}
	break;
	default:
		// The last frame stays up while the user marks it
		break;
	}
}

void AppStage_StencilAlignment::render(IMkViewportPtr targetViewport)
{
	IMkGraphicsContext* graphicsContext= getGraphicsContext();

	// Render the scene into the frame buffer
	if (m_frameBuffer->isValid())
	{
		MkScopedObjectBinding colorFramebufferBinding(graphicsContext->getMkStateStack().getCurrentState(),
													  "Color Framebuffer Scope", m_frameBuffer);

		if (colorFramebufferBinding)
		{
			switch (m_calibrationPanel->getMenuState())
			{
			case eStencilAlignmentMenuState::verifyInitialCameraSetup:
			{
				m_monoDistortionView->renderSelectedVideoBuffers();
			}
			break;
			case eStencilAlignmentMenuState::capturePixel:
			case eStencilAlignmentMenuState::traceOutline:
			case eStencilAlignmentMenuState::review:
			{
				m_monoDistortionView->renderSelectedVideoBuffers();
				m_stencilAligner->renderPictureMarks();
			}
			break;
			case eStencilAlignmentMenuState::captureVertex:
			{
				renderStencilScene();
				m_stencilAligner->renderModelMarks();
			}
			break;
			default:
				break;
			}

			// Render any lines and text that were added to the scene by the calibrator in the frame buffer's viewport
			graphicsContext->getLineRenderer()->render(true);
			graphicsContext->getTextRenderer()->render();
		}
	}

	// Render the frame buffer to the screen
	if (m_frameBuffer->isValid())
	{
		MkMaterialInstancePtr materialInstance= m_fullscreenRGBQuad->getMaterialInstance();
		MkMaterialConstPtr material= materialInstance->getMaterial();

		if (auto materialBinding= material->bindMaterial())
		{
			auto colorTexture= m_frameBuffer->getColorTexture();

			// Bind the color texture
			materialInstance->setTextureBySemantic(eUniformSemantic::rgbTexture, colorTexture);

			// Draw the color texture
			if (auto materialInstanceBinding= materialInstance->bindMaterialInstance(materialBinding))
			{
				m_fullscreenRGBQuad->drawElements();
			}
		}
	}
}

void AppStage_StencilAlignment::renderStencilScene()
{
	IMkGraphicsContext* graphicsContext= getGraphicsContext();

	// Clear the depth buffer so the scene draws over the video frame
	mkStateClearBuffer(graphicsContext->getMkStateStack().getCurrentState(), eMkClearFlags::depth);

	m_scene->render(m_mkCamera, graphicsContext->getMkStateStack());

	if (m_targetStencilComponent)
	{
		// Draw the stencil's local axes
		glm::mat4 stencilXform= m_targetStencilComponent->getWorldTransform();
		drawTransformedAxes(graphicsContext, stencilXform, m_boundingSphereRadius * 1.1f, true);

		if (m_hoverResult.hitValid)
		{
			// Draw collision normal
			drawSegment(graphicsContext, glm::mat4(1.f), m_hoverResult.hitLocation,
						m_hoverResult.hitLocation + m_hoverResult.hitNormal * 0.01f, Colors::Green);

			// Mark the vertex a click would take
			if (m_hoverResult.closestVertexValid)
			{
				drawPoint(graphicsContext, glm::mat4(1.f), m_hoverResult.closestVertexWorld, Colors::Orange, 10.f);
			}
		}
	}
}

void AppStage_StencilAlignment::onGui()
{
	AppStage::onGui();

	const float panelWidth= getPanelWidth();
	const float displayWidth= m_ownerWindow->getWidth();
	const float displayHeight= m_ownerWindow->getHeight();
	// ImGui positions are desktop pixels, so the panel anchors to the main window
	const ImVec2 mainWorkPos= ImGui::GetMainViewport()->WorkPos;
	ImGui::SetNextWindowPos(ImVec2(mainWorkPos.x + displayWidth - panelWidth, mainWorkPos.y), ImGuiCond_Always);
	ImGui::SetNextWindowSize(ImVec2(panelWidth, displayHeight), ImGuiCond_Always);

	constexpr ImGuiWindowFlags k_flags=
		ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar;

	MkGuiScopedWindow panel("##StencilAlignment", nullptr, k_flags);
	if (!panel)
		return;

	for (IGuiPanel* guiPanel : m_guiPanels)
		guiPanel->onGui();
}

void AppStage_StencilAlignment::setMenuState(eStencilAlignmentMenuState newState)
{
	eStencilAlignmentMenuState oldState= m_calibrationPanel->getMenuState();

	if (oldState != newState)
	{
		switch (newState)
		{
		case eStencilAlignmentMenuState::captureVertex:
			m_mkCamera->setCameraMovementMode(eCameraMovementMode::orbit);
			break;
		default:
			m_mkCamera->setCameraMovementMode(eCameraMovementMode::stationary);
		}

		// The vertex under the cursor was found in the view being left
		m_hoverResult= ColliderRaycastHitResult();

		// Update menu state on the data models
		m_calibrationPanel->setMenuState(newState);
	}
}

// Viewpoint Events
void AppStage_StencilAlignment::onMouseRayChanged(const glm::vec3& rayOrigin, const glm::vec3& rayDir)
{
	eStencilAlignmentMenuState menuState= m_calibrationPanel->getMenuState();
	if (menuState == eStencilAlignmentMenuState::captureVertex)
	{
		m_hoverResult= ColliderRaycastHitResult();

		if (m_targetStencilComponent)
		{
			float closestDistance= std::numeric_limits<float>::max();

			for (auto colliderComponent : m_targetStencilComponent->getColliderComponents())
			{
				ColliderRaycastHitRequest request= {rayOrigin, rayDir};
				ColliderRaycastHitResult result;

				if (colliderComponent->computeRayIntersection(request, result) && result.hitDistance < closestDistance)
				{
					m_hoverResult= result;
					closestDistance= result.hitDistance;
				}
			}

			// Update the color of the wireframe meshes based on the hover result
			glm::vec3 newColor= m_hoverResult.hitValid ? Colors::LightGray : Colors::DarkGray;
			for (IMkStaticMeshInstancePtr meshInstance : m_targetStencilComponent->getWireframeMeshes())
			{
				meshInstance->getMaterialInstance()->setVec4BySemantic(eUniformSemantic::diffuseColorRGBA,
																	   glm::vec4(newColor, 1.f));
			}
		}
	}
}

void AppStage_StencilAlignment::onMouseRayButtonUp(const glm::vec3& rayOrigin, const glm::vec3& rayDir, int button)
{
	if (button != MkMouseButton::LEFT)
		return;

	switch (m_calibrationPanel->getMenuState())
	{
	case eStencilAlignmentMenuState::capturePixel:
	case eStencilAlignmentMenuState::traceOutline:
	{
		MikanViewportPtr viewport= getFirstViewport();

		// Get the cursor position in the window viewport
		glm::vec2 viewportPixel;
		if (viewport->getCursorViewportPixelPos(viewportPixel))
		{
			// Remap from window viewport size to the frame buffer size
			glm::i32vec2 windowViewportSize= viewport->getViewportSize();
			glm::vec2 frameBufferPixel=
				remapPointIntoTarget((float)windowViewportSize.x, (float)windowViewportSize.y, 0.f, 0.f,
									 m_frameBuffer->getWidth(), m_frameBuffer->getHeight(), viewportPixel);

			if (m_calibrationPanel->getMenuState() == eStencilAlignmentMenuState::capturePixel)
			{
				m_stencilAligner->samplePixel(frameBufferPixel);
				setMenuState(eStencilAlignmentMenuState::captureVertex);
			}
			else
			{
				m_stencilAligner->addOutlinePoint(frameBufferPixel);
			}
		}
	}
	break;
	case eStencilAlignmentMenuState::captureVertex:
	{
		if (m_hoverResult.closestVertexValid)
		{
			m_stencilAligner->sampleVertex(m_hoverResult.closestVertexLocal);
			setMenuState(eStencilAlignmentMenuState::capturePixel);
		}
	}
	break;
	default:
		break;
	}
}

// Panel Events
void AppStage_StencilAlignment::onBeginEvent()
{
	const bool bCaptured= m_stencilAligner->beginCapture();

	m_calibrationPanel->setCaptureFailed(!bCaptured);
	if (bCaptured)
	{
		setMenuState(eStencilAlignmentMenuState::capturePixel);
	}
}

void AppStage_StencilAlignment::onRestartEvent()
{
	// Back to live video. Beginning again discards what was marked.
	setMenuState(eStencilAlignmentMenuState::verifyInitialCameraSetup);
}

void AppStage_StencilAlignment::onApplyEvent()
{
	m_targetStencilComponent->setWorldTransform(m_stencilAligner->getStencilTransform());
	m_ownerWindow->popAppState();
}

void AppStage_StencilAlignment::onCancelEvent() { m_ownerWindow->popAppState(); }

// -- IRemoteControllable Interface -- //
static bool parse_floats(const std::vector<std::string>& parameters, std::vector<float>& outValues)
{
	for (const std::string& parameter : parameters)
	{
		char* end= nullptr;
		const float value= std::strtof(parameter.c_str(), &end);
		if (end == parameter.c_str() || *end != '\0' || !std::isfinite(value))
			return false;
		outValues.push_back(value);
	}
	return true;
}

void AppStage_StencilAlignment::appendResultLines(std::vector<std::string>& outResults) const
{
	static const char* k_statusNames[(int)eStencilPoseStatus::COUNT]= {"solved", "not_enough_input", "undetermined",
																	   "no_fit"};
	static const char* k_sourceNames[(int)StencilAligner::ePoseSource::COUNT]= {"original", "points", "outline"};

	const StencilPoseResult& result= m_stencilAligner->getResult();
	const bool bHasResult= result.status != eStencilPoseStatus::INVALID;
	outResults.push_back(std::string("status ") + (bHasResult ? k_statusNames[(int)result.status] : "none"));
	outResults.push_back(std::string("pose_source ") + k_sourceNames[(int)m_stencilAligner->getPoseSource()]);
	outResults.push_back(std::string("upright ") + (m_stencilAligner->getUpright() ? "1" : "0"));
	outResults.push_back(StringUtils::stringify("points ", m_stencilAligner->getPairCount()));

	std::string errorLine= "point_errors";
	for (double error : result.pairErrors)
	{
		errorLine+= StringUtils::stringify(" ", error);
	}
	outResults.push_back(errorLine);
	outResults.push_back(StringUtils::stringify("mean_point_error ", result.meanPairError));
	outResults.push_back(StringUtils::stringify("mean_outline_error ", result.meanOutlineError));
	outResults.push_back(StringUtils::stringify("mm_per_pixel_error ", result.metersPerPixelError * 1000.0));

	const glm::mat4 transform= m_stencilAligner->getStencilTransform();
	const glm::mat3 rotation(glm::normalize(glm::vec3(transform[0])), glm::normalize(glm::vec3(transform[1])),
							 glm::normalize(glm::vec3(transform[2])));
	const glm::quat orientation= glm::quat_cast(rotation);
	outResults.push_back(StringUtils::stringify("position ", transform[3].x, " ", transform[3].y, " ", transform[3].z));
	outResults.push_back(
		StringUtils::stringify("rotation ", orientation.w, " ", orientation.x, " ", orientation.y, " ", orientation.z));
}

bool AppStage_StencilAlignment::handleRemoteControlCommand(const std::string& command,
														   const std::vector<std::string>& parameters,
														   std::vector<std::string>& outResults)
{
	if (command == "get_state")
	{
		outResults.push_back(k_StencilAlignmentMenuStateStrings[(int)m_calibrationPanel->getMenuState()]);
		return true;
	}
	else if (command == "begin")
	{
		if (m_calibrationPanel->getMenuState() == eStencilAlignmentMenuState::verifyInitialCameraSetup)
		{
			onBeginEvent();
		}
		outResults.push_back(isFrameHeld() ? IRemoteControllable::k_success : IRemoteControllable::k_failure);
		return true;
	}
	else if (command == "cancel")
	{
		onCancelEvent();
		return true;
	}

	static const std::vector<std::string> k_heldFrameCommands= {"add_pair",    "remove_pair",   "set_upright",
																"add_outline", "clear_outline", "refine",
																"get_result",  "apply",         "restart"};
	if (std::find(k_heldFrameCommands.begin(), k_heldFrameCommands.end(), command) == k_heldFrameCommands.end())
	{
		return AppStage::handleRemoteControlCommand(command, parameters, outResults);
	}
	if (!isFrameHeld())
	{
		outResults.push_back("no frame is held, call begin first");
		return false;
	}

	std::vector<float> values;
	if (!parse_floats(parameters, values))
	{
		outResults.push_back("parameters must be numbers");
		return false;
	}

	if (command == "add_pair")
	{
		if (values.size() != 5)
		{
			outResults.push_back("usage: add_pair <pixel.x> <pixel.y> <vertex.x> <vertex.y> <vertex.z>");
			return false;
		}
		m_stencilAligner->samplePixel(glm::vec2(values[0], values[1]));
		m_stencilAligner->sampleVertex(glm::vec3(values[2], values[3], values[4]));
		setMenuState(eStencilAlignmentMenuState::review);
	}
	else if (command == "remove_pair")
	{
		if (values.size() != 1 || values[0] < 0.f || (int)values[0] >= m_stencilAligner->getPairCount())
		{
			outResults.push_back("usage: remove_pair <index from 0>");
			return false;
		}
		m_stencilAligner->removePair((int)values[0]);
	}
	else if (command == "set_upright")
	{
		if (values.size() != 1)
		{
			outResults.push_back("usage: set_upright <0|1>");
			return false;
		}
		m_stencilAligner->setUpright(values[0] != 0.f);
	}
	else if (command == "add_outline")
	{
		if (values.size() < 4 || values.size() % 2 != 0)
		{
			outResults.push_back("usage: add_outline <x0> <y0> <x1> <y1> [...]");
			return false;
		}
		m_stencilAligner->finishOutlineLine();
		for (size_t i= 0; i < values.size(); i+= 2)
		{
			m_stencilAligner->addOutlinePoint(glm::vec2(values[i], values[i + 1]));
		}
		m_stencilAligner->finishOutlineLine();
		setMenuState(eStencilAlignmentMenuState::review);
		return true;
	}
	else if (command == "clear_outline")
	{
		m_stencilAligner->clearOutline();
		return true;
	}
	else if (command == "refine")
	{
		m_stencilAligner->refineWithOutline();
	}
	else if (command == "apply")
	{
		if (m_stencilAligner->getPoseSource() == StencilAligner::ePoseSource::original)
		{
			outResults.push_back("nothing has been solved");
			return false;
		}
		onApplyEvent();
		return true;
	}
	else if (command == "restart")
	{
		onRestartEvent();
		return true;
	}

	appendResultLines(outResults);
	return true;
}
