// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "Shared/GuiPanel_MikanComponent.h"
#include "Shared/GuiDataSource_ComboBox.h"
#include "ShapeComponent.h"
#include "ComponentFwd.h"

#include "glm/vec2.hpp"
#include "imgui.h"
#include "ImVectorEditor.h"

#include <string>

// Abstract base for shape component panels - renders parent dropdown + shape graph picker
class GuiPanel_ShapeComponent : public GuiPanel_MikanComponent
{
public:
	GuiPanel_ShapeComponent(AppStage* ownerAppStage);

	virtual void onConstruct() override;

protected:
	ShapeComponentPtr getShapeComponent() const;

private:
	GuiDataSource_ComboBox m_parentTransformDataSource;
};

class GuiPanel_QuadShapeComponent : public GuiPanel_ShapeComponent
{
public:
	GuiPanel_QuadShapeComponent(AppStage* ownerAppStage)
		: GuiPanel_ShapeComponent(ownerAppStage)
	{
	}
	virtual bool init() override;
};

class GuiPanel_BoxShapeComponent : public GuiPanel_ShapeComponent
{
public:
	GuiPanel_BoxShapeComponent(AppStage* ownerAppStage)
		: GuiPanel_ShapeComponent(ownerAppStage)
	{
	}
	virtual bool init() override;
};

class GuiPanel_ModelShapeComponent : public GuiPanel_ShapeComponent
{
public:
	GuiPanel_ModelShapeComponent(AppStage* ownerAppStage)
		: GuiPanel_ShapeComponent(ownerAppStage)
	{
	}
	virtual bool init() override;
};

// Adds to the typed fields the surface's status line, its picture with the crop and the draggable hip and knee
// lines, a side view of the profile edited as a Bezier path, and the anchor list
class GuiPanel_SurfaceShapeComponent : public GuiPanel_ShapeComponent
{
public:
	GuiPanel_SurfaceShapeComponent(AppStage* ownerAppStage);
	virtual bool init() override;
	virtual void onConstruct() override;

private:
	enum class eDrag
	{
		none,
		hipLine,
		kneeLine
	};

	// Notes the profile editor's edit brackets during its draw, so the panel can place the gesture around the
	// profile write that follows the draw
	struct ProfileEditRecorder : public ImVectorEditor::Delegate
	{
		virtual void BeginEdit(ImVectorEditor::EditKind kind, int anchorIndex) override;
		virtual void EndEdit() override;

		bool bBegan= false;
		bool bEnded= false;
		// The anchor a double click gave its first handles, -1 for none
		int handlesAddedAnchor= -1;
	};

	void drawPicture(SurfaceShapeComponentPtr surfaceComponent);
	void drawProfileEditor(SurfaceShapeComponentPtr surfaceComponent);
	void fitProfileView(SurfaceShapeDefinitionPtr surfaceDef, const ImVec2& canvasSize);
	void drawProfilePoints(SurfaceShapeComponentPtr surfaceComponent);
	void beginDragGesture(const std::string& gestureId);
	void endDragGesture();

	// Heights in frame heights
	static constexpr float k_pictureFrames= 8.f;
	static constexpr float k_plotFrames= 12.f;
	// The editor's first view frames the strip with this fraction of its larger span around it, and
	// never less than the minimum in meters
	static constexpr float k_plotMarginFraction= 0.15f;
	static constexpr float k_plotMinMargin= 0.005f;
	// The least distance between the editor's grid lines, in unscaled pixels
	static constexpr float k_plotMinGridPixels= 24.f;
	// How near the cursor must be to grab a line or a handle, in unscaled pixels
	static constexpr float k_grabRadius= 6.f;
	// How near either end of the crop a bend line may go
	static constexpr float k_minBendV= 0.01f;

	static constexpr ImU32 k_cropColor= IM_COL32(255, 255, 255, 220);
	static constexpr ImU32 k_hipColor= IM_COL32(255, 190, 50, 255);
	static constexpr ImU32 k_kneeColor= IM_COL32(100, 230, 255, 255);
	static constexpr ImU32 k_plotBackgroundColor= IM_COL32(20, 20, 24, 255);
	static constexpr ImU32 k_plotAxisColor= IM_COL32(90, 90, 100, 255);
	static constexpr ImU32 k_meshLineColor= IM_COL32(120, 220, 140, 220);

	GuiDataSource_ComboBox m_textureSourceDataSource;
	eDrag m_drag= eDrag::none;
	ImVectorEditor::Editor m_profileEditor;
	ProfileEditRecorder m_profileEditRecorder;
	ImVectorEditor::Tool m_profileTool= ImVectorEditor::Tool::Select;
	// The editor's view: canvas pixels per path unit, and the canvas point of the side plane's origin
	float m_profileZoom= 1.f;
	ImVec2 m_profilePan= ImVec2(0.f, 0.f);
	// The surface the view was last fitted to, compared and never dereferenced
	const SurfaceShapeComponent* m_profileViewComponent= nullptr;
};
