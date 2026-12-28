// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

//-- includes -----
#include "AppStage.h"
#include "CommonConfigFwd.h"
#include "ComponentFwd.h"
#include "EditorObjectSystem.h"
#include "LightSystemFwd.h"
#include "ObjectSystemConfigFwd.h"
#include "ObjectSystemFwd.h"
#include "MikanRendererFwd.h"
#include "SceneFwd.h"
#include "ScriptError.h"

#include <filesystem>
#include <memory>
#include <vector>
#include "CompositorConstants.h"

//-- definitions -----
// What the 3d viewport draws and which object systems are pickable, derived
// from the outliner's selected node kind
enum class eProjectViewMode : int
{
	INVALID= -1,

	scene= 0,
	tracking= 1,

	COUNT
};

class WorldGridRenderer;

class AppStage_Project : public AppStage
{
public:
	static const char* APP_STAGE_NAME;

	AppStage_Project(class IEditorWindow* ownerWindow);
	virtual ~AppStage_Project();

	virtual void enter() override;
	virtual void exit() override;
	virtual void pause() override;
	virtual void resume() override;
	virtual void update(float deltaSeconds) override;
	virtual void onGui() override;
	virtual void render(IMkViewportPtr targetViewport) override;

	virtual bool getUsesDockspace() const override { return true; }
	virtual bool getViewportWantsInput() const override;
	virtual void onMenuBarGui() override;
	virtual void onBuildDefaultDockLayout(unsigned int dockspaceId) override;

protected:
	SceneComponentConstPtr getCurrentSceneConst() const;
	StageComponentConstPtr getCurrentStageConst() const;
	TrackingVolumeComponentConstPtr getCurrentTrackingVolumeConst() const;

	// Project Rendering
	// Shapes that draw through a shape node graph are collected rather than drawn here, and issued
	// after the MkScene pass in render(). Drawing them inline would put every shape graph on screen
	// before any queued scene geometry, so a shape could never be occluded by a stencil in front of
	// it however the depth buffer came out.
	void renderProjectScene(IMkGraphicsContext* graphicsContext, MikanCameraPtr viewportCamera,
							std::vector<ShapeComponentPtr>& outDeferredShapeGraphs) const;
	void renderProjectStages(IMkGraphicsContext* graphicsContext, MikanCameraPtr viewportCamera) const;
	void renderProjectTracking(IMkGraphicsContext* graphicsContext, MikanCameraPtr viewportCamera,
							   StageComponentConstPtr stageComponent) const;
	void renderEnvironmentLightComponents(IMkGraphicsContext* graphicsContext, MikanCameraPtr viewportCamera,
										  StageComponentConstPtr stageComponent) const;
	void renderCameraComponents(IMkGraphicsContext* graphicsContext, MikanCameraPtr viewportCamera,
								StageComponentConstPtr stageComponent) const;
	void renderVRTrackingVolume(IMkGraphicsContext* graphicsContext, MikanCameraPtr viewportCamera,
								VRTrackingVolumeComponentConstPtr vrTrackingVolume, glm::mat4 originMat) const;
	void renderMarkerTrackingVolume(IMkGraphicsContext* graphicsContext, MikanCameraPtr viewportCamera,
									MarkerTrackingVolumeComponentConstPtr markerTrackingVolume,
									glm::mat4 originMat) const;

	// Viewport view mode
	void setViewMode(eProjectViewMode newViewMode);
	void onViewModeChanged();

	bool captureCameraState(EditorCameraState& outCameraState) const;
	void restoreCameraState();
	// The camera pose is written back to the editor settings once it comes to rest,
	// so a flight lands as one config change rather than one per frame
	void updateCameraStateCapture(float deltaSeconds);
	void flushCameraState();

	// Main Compositor UI Events
	void onReturnEvent();

	// Script errors open one dialog that collects every error reported while
	// it is open; a successful reload closes one holding only load errors
	void onScriptError(const ScriptError& error);
	void onScriptsReloaded(bool bSuccess);
	void onScriptErrorDialogDismissed();
	void showNextLoadNotice();
	void showLastScriptLoadErrors();
	// The notices the load left for the user, shown one message box at a time
	std::vector<std::string> m_pendingLoadNotices;

	// Debug Rendering
	void renderSelectionOutline(IMkGraphicsContext* graphicsContext, MikanCameraPtr viewportCamera,
								EditorObjectSystemPtr editorSystem) const;

	// MR camera-alignment debug overlay (toggled by EditorSettings::bDebugCameraAlignment)
	void renderCameraAlignmentDebug(IMkGraphicsContext* graphicsContext, MikanCameraPtr viewportCamera) const;
	void renderCameraAlignmentGui();
	void applyPendingProjectActions();

	// -- IRemoteControllable Interface -- //
	virtual bool handleRemoteControlCommand(const std::string& command, const std::vector<std::string>& parameters,
											std::vector<std::string>& outResults) override;

protected:
	ProjectConfigPtr m_project;

	EditorObjectSystemWeakPtr m_editorSystem;
	SceneObjectSystemWeakPtr m_sceneObjectSystem;
	StageObjectSystemWeakPtr m_stageObjectSystem;

	// Systems with object that care about depending on active panel
	AnchorObjectSystemWeakPtr m_anchorObjectSystem;
	CameraObjectSystemWeakPtr m_cameraObjectSystem;
	MarkerObjectSystemWeakPtr m_markerObjectSystem;
	QuadStencilSystemWeakPtr m_quadStencilSystem;
	BoxStencilSystemWeakPtr m_boxStencilSystem;
	ModelStencilSystemWeakPtr m_modelStencilSystem;
	QuadShapeSystemWeakPtr m_quadShapeSystem;
	BoxShapeSystemWeakPtr m_boxShapeSystem;
	LightEnvironmentSystemWeakPtr m_lightEnvironmentSystem;
	ModelShapeSystemWeakPtr m_modelShapeSystem;
	SurfaceShapeSystemWeakPtr m_surfaceShapeSystem;
	RGBPixelGridSystemWeakPtr m_pixelGridLightSystem;
	RGBSpotLightSystemWeakPtr m_spotLightSystem;
	ScriptObjectSystemWeakPtr m_scriptObjectSystem;
	class ModalDialog_ScriptErrors* m_scriptErrorDialog= nullptr;

	// Collision Systems Filters
	std::set<const MikanObjectSystem*> m_sceneObjectSystemFilter;
	std::set<const MikanObjectSystem*> m_emptyObjectSystemFilter;

	// Shared context for GuiPanel component/system panels
	class ProjectGuiPanelContext* m_projectGuiPanelContext= nullptr;

	// Project-level ImGui panels
	class GuiPanel_SceneView* m_sceneViewPanel= nullptr;
	class GuiPanel_ProjectOutliner* m_projectOutlinerPanel= nullptr;
	class GuiPanel_ProjectSettings* m_projectSettingsPanel= nullptr;
	class GuiPanel_HttpTriggers* m_httpTriggersPanel= nullptr;
	std::unique_ptr<class RemoteClientAcceptPrompt> m_remoteClientAcceptPrompt;
	class GuiPanel_SceneList* m_sceneListPanel= nullptr;
	class GuiPanel_CompositorOutput* m_compositorOutputPanel= nullptr;
	class GuiPanel_Assets* m_assetsPanel= nullptr;
	class GuiPanel_Pipeline* m_pipelinePanel= nullptr;
	eProjectViewMode m_viewMode= eProjectViewMode::INVALID;
	// Window visibility, driven by the View menu (session-only)
	bool m_bSceneViewVisible= true;
	bool m_bOutlinerVisible= true;
	bool m_bSettingsPanelVisible= true;
	bool m_bHttpTriggersPanelVisible= true;
	bool m_bSceneListVisible= true;
	bool m_bCompositorOutputVisible= true;
	bool m_bAssetsPanelVisible= true;
	bool m_bPipelineVisible= true;
	bool m_bDMXPanelVisible= false;
	bool m_bShowLogPanel= true;
	bool m_bShowIdStackTool= false; // localization diagnostic, off by default
	// Deferred project actions: a menu click must not swap the project out from
	// under the panels drawing this frame
	bool m_bPendingCloseProject= false;
	bool m_bPendingExit= false;
	std::filesystem::path m_pendingLoadProjectPath;
	std::filesystem::path m_pendingNewProjectPath;

	// Camera pose seen on the previous tick, and how long it has been unchanged
	EditorCameraState m_pendingCameraState;
	float m_cameraStateIdleTimer= -1.f;

	MikanViewportPtr m_viewport;
	IMkScenePtr m_mkScene;
	std::unique_ptr<SelectionOutlineRenderer> m_selectionOutlineRenderer;
	std::unique_ptr<WorldGridRenderer> m_worldGridRenderer;

	bool m_bAddingNewConfig= false;
};