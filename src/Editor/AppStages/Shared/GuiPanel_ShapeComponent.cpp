// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "AppStage.h"
#include "AssetPropertyGui.h"
#include "AssetReferencePropertyMetaData.h"
#include "Shared/GuiPanel_ShapeComponent.h"
#include "MkGuiDrawUtils.h"
#include "AnchorComponent.h"
#include "AnchorObjectSystem.h"
#include "GuiDataSource_ComboBox.h"
#include "IconsForkAwesome.h"
#include "LocText.h"
#include "Shared/PickerPropertyGui.h"
#include "MikanCoreTypes.h"
#include "QuadShapeComponent.h"
#include "QuadShapeSystem.h"
#include "BoxShapeComponent.h"
#include "CEFTextureSourceComponent.h"
#include "CEFTextureSourceSystem.h"
#include "ClientTextureSourceComponent.h"
#include "ClientTextureSourceSystem.h"
#include "RemoteClientTextureSourceComponent.h"
#include "RemoteClientTextureSourceSystem.h"
#include "RemoteSharedTextureSourceComponent.h"
#include "RemoteSharedTextureSourceSystem.h"
#include "SpoutTextureSourceComponent.h"
#include "SpoutTextureSourceSystem.h"
#include "BoxShapeSystem.h"
#include "ModelShapeComponent.h"
#include "ModelShapeSystem.h"
#include "SceneComponent.h"
#include "SceneObjectSystem.h"
#include "SurfaceShapeComponent.h"
#include "SurfaceShapeSystem.h"
#include "IEditorWindow.h"
#include "IMkTexture.h"
#include "SurfaceProfileMesh.h"
#include "TransactionHistory.h"
#include "TransformComponent.h"

#include "glm/common.hpp"
#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>
#include <vector>

GuiPanel_ShapeComponent::GuiPanel_ShapeComponent(AppStage* ownerAppStage)
	: GuiPanel_MikanComponent(ownerAppStage)
	, m_parentTransformDataSource(
		  ownerAppStage->getProjectManager(),
		  {{AnchorObjectSystem::k_objectSystemClassName, AnchorComponent::k_componentClassName},
		   {SceneObjectSystem::k_objectSystemClassName, SceneComponent::k_componentClassName},
		   {QuadShapeSystem::k_objectSystemClassName, QuadShapeComponent::k_componentClassName},
		   {BoxShapeSystem::k_objectSystemClassName, BoxShapeComponent::k_componentClassName},
		   {ModelShapeSystem::k_objectSystemClassName, ModelShapeComponent::k_componentClassName},
		   {SurfaceShapeSystem::k_objectSystemClassName, SurfaceShapeComponent::k_componentClassName}})
{
}

void GuiPanel_ShapeComponent::onConstruct()
{
	GuiPanel_MikanComponent::onConstruct();

	// Parent transform picker
	m_entityAccessor->setPropertyRenderer(
		TransformComponentDefinition::k_parentTransformIdPropertyId,
		[this](const PropertyDescriptorConstPtr& /*desc*/) -> bool
		{
			ShapeComponentPtr shapeComponent= getShapeComponent();
			if (!shapeComponent)
				return false;

			m_parentTransformDataSource.refreshEntries();
			if (PickerPropertyGui::drawEmptyPlaceholder(m_defaultGuiStyle, m_parentTransformDataSource,
														"componentPanel.parent", "componentPanel.noParents"))
				return true;

			const MikanTransformID parentTransformId=
				shapeComponent->getShapeComponentDefinition()->getParentTransformId();
			int selectedIndex= m_parentTransformDataSource.getEntryIndexByComponentId(parentTransformId);

			if (MkGui::drawComboBoxProperty(m_defaultGuiStyle,
											shapeComponent->makePropertyUIIdentifier(
												TransformComponentDefinition::k_parentTransformIdPropertyId),
											locText("componentPanel.parent"), &m_parentTransformDataSource,
											selectedIndex))
			{
				auto newParent= std::dynamic_pointer_cast<TransformComponent>(
					m_parentTransformDataSource.getEntryAtIndex(selectedIndex));
				if (newParent)
				{
					TransactionHistory* transactionHistory=
						getOwnerAppStage()->getOwnerWindow()->getTransactionHistory();

					addDeferredGuiEvent(
						[shapeComponent, newParent, transactionHistory]()
						{
							// Reparenting goes through the component, not the definition: the
							// definition setter alone leaves the runtime hierarchy stale until
							// the next project load. The gesture keeps the attach and the
							// relative-transform rewrite as one undo step.
							if (transactionHistory)
								transactionHistory->beginGesture("panel_reparent");

							shapeComponent->reparentPreservingWorldTransform(newParent);

							if (transactionHistory)
								transactionHistory->endGesture();
						});
				}
			}
			return true;
		});

	// Shape node graph path
	m_entityAccessor->setPropertyRenderer(
		ShapeComponentDefinition::k_shapeGraphPathPropertyId,
		[this](const PropertyDescriptorConstPtr& desc) -> bool
		{
			ShapeComponentPtr shapeComponent= getShapeComponent();
			if (!shapeComponent)
				return false;

			const auto* assetMeta= desc->getMetaDataOfType<AssetReferenceFactoryMetaData>();
			if (!assetMeta)
				return false;

			ShapeComponentDefinitionPtr componentDef= shapeComponent->getShapeComponentDefinition();
			const std::string graphPath= componentDef->getShapeGraphPath().generic_string();

			std::string newGraphPath;
			if (AssetPropertyGui::drawAssetReferenceProperty(
					m_defaultGuiStyle,
					shapeComponent->makePropertyUIIdentifier(ShapeComponentDefinition::k_shapeGraphPathPropertyId),
					locText("componentPanel.graph"), *assetMeta->getFactory(), graphPath, newGraphPath))
			{
				addDeferredGuiEvent([shapeComponent, newGraphPath]()
									{ shapeComponent->setShapeGraphAssetPath(std::filesystem::path(newGraphPath)); });
			}

			if (shapeComponent->hasValidShapeGraph())
			{
				if (MkGui::drawGlyphButtonWithLabel(
						shapeComponent->makePropertyUIIdentifier(ShapeComponent::k_editShapeGraphFunctionId),
						ICON_FK_PENCIL, locText("componentPanel.editGraph")))
				{
					addDeferredGuiEvent([shapeComponent]() { shapeComponent->editShapeGraph(); });
				}
				if (MkGui::drawGlyphButtonWithLabel(
						shapeComponent->makePropertyUIIdentifier(ShapeComponent::k_removeShapeGraphFunctionId),
						ICON_FK_TRASH_O, locText("componentPanel.deleteGraph")))
				{
					addDeferredGuiEvent([shapeComponent]() { shapeComponent->removeShapeGraph(); });
				}
			}
			else
			{
				if (MkGui::drawGlyphButtonWithLabel(
						shapeComponent->makePropertyUIIdentifier(ShapeComponent::k_addNewShapeGraphFunctionId),
						ICON_FK_PLUS, locText("componentPanel.addGraph")))
				{
					addDeferredGuiEvent([shapeComponent]() { shapeComponent->addNewShapeGraph(); });
				}
			}

			return true;
		});
}

ShapeComponentPtr GuiPanel_ShapeComponent::getShapeComponent() const
{
	MikanComponentPtr component= m_component.lock();
	if (component)
	{
		return std::static_pointer_cast<ShapeComponent>(component);
	}
	return nullptr;
}

bool GuiPanel_QuadShapeComponent::init() { return initTypedPropertyInterface<QuadShapeComponent>(); }

bool GuiPanel_BoxShapeComponent::init() { return initTypedPropertyInterface<BoxShapeComponent>(); }

bool GuiPanel_ModelShapeComponent::init() { return initTypedPropertyInterface<ModelShapeComponent>(); }

GuiPanel_SurfaceShapeComponent::GuiPanel_SurfaceShapeComponent(AppStage* ownerAppStage)
	: GuiPanel_ShapeComponent(ownerAppStage)
	, m_textureSourceDataSource(
		  ownerAppStage->getProjectManager(),
		  {{ClientTextureSourceSystem::k_objectSystemClassName, ClientTextureSourceComponent::k_componentClassName},
		   {SpoutTextureSourceSystem::k_objectSystemClassName, SpoutTextureSourceComponent::k_componentClassName},
		   {CEFTextureSourceSystem::k_objectSystemClassName, CEFTextureSourceComponent::k_componentClassName},
		   {RemoteSharedTextureSourceSystem::k_objectSystemClassName,
			RemoteSharedTextureSourceComponent::k_componentClassName},
		   {RemoteClientTextureSourceSystem::k_objectSystemClassName,
			RemoteClientTextureSourceComponent::k_componentClassName}})
{
}

bool GuiPanel_SurfaceShapeComponent::init() { return initTypedPropertyInterface<SurfaceShapeComponent>(); }

void GuiPanel_SurfaceShapeComponent::onConstruct()
{
	GuiPanel_ShapeComponent::onConstruct();

	// The surface's own texture source. None leaves the pick to the shape graph's texture source node.
	m_entityAccessor->setPropertyRenderer(
		SurfaceShapeDefinition::k_textureSourceIdPropertyId,
		[this](const PropertyDescriptorConstPtr& /*desc*/) -> bool
		{
			auto surfaceComponent= std::dynamic_pointer_cast<SurfaceShapeComponent>(getShapeComponent());
			if (!surfaceComponent)
				return false;

			m_textureSourceDataSource.refreshEntries();

			std::vector<std::string> entries;
			entries.push_back(locText("componentPanel.none"));
			for (int entryIndex= 0; entryIndex < m_textureSourceDataSource.getEntryCount(); ++entryIndex)
			{
				entries.push_back(m_textureSourceDataSource.getEntryDisplayString(entryIndex));
			}

			SurfaceShapeDefinitionPtr surfaceDef= surfaceComponent->getSurfaceShapeDefinition();
			int selectedIndex=
				m_textureSourceDataSource.getEntryIndexByComponentId(surfaceDef->getTextureSourceId()) + 1;

			if (MkGui::drawEnumComboBoxProperty(
					m_defaultGuiStyle,
					surfaceComponent->makePropertyUIIdentifier(SurfaceShapeDefinition::k_textureSourceIdPropertyId),
					locText("surfaceShape.textureSource"), entries, selectedIndex))
			{
				MikanComponentPtr newSource=
					selectedIndex > 0 ? m_textureSourceDataSource.getEntryAtIndex(selectedIndex - 1) : nullptr;
				const MikanTextureSourceID newSourceId=
					newSource ? (MikanTextureSourceID)newSource->getComponentId() : INVALID_MIKAN_ID;
				addDeferredGuiEvent([surfaceDef, newSourceId]() { surfaceDef->setTextureSourceId(newSourceId); });
			}
			return true;
		});

	// The two bend places and the cutoff are fractions, drawn as sliders over 0 to 1. The setters
	// keep their own rules, so a value they refuse leaves the property where it was.
	struct FractionField
	{
		const std::string& propertyId;
		const char* labelKey;
		float (SurfaceShapeDefinition::*getter)() const;
		bool (SurfaceShapeDefinition::*setter)(float);
	};
	const FractionField fractionFields[]= {
		{SurfaceShapeDefinition::k_hipVPropertyId, "properties.hip_v", &SurfaceShapeDefinition::getHipV,
		 &SurfaceShapeDefinition::setHipV},
		{SurfaceShapeDefinition::k_kneeVPropertyId, "properties.knee_v", &SurfaceShapeDefinition::getKneeV,
		 &SurfaceShapeDefinition::setKneeV},
		{SurfaceShapeDefinition::k_alphaCutoffPropertyId, "properties.alpha_cutoff",
		 &SurfaceShapeDefinition::getAlphaCutoff, &SurfaceShapeDefinition::setAlphaCutoff},
	};
	for (const FractionField& field : fractionFields)
	{
		const std::string propertyId= field.propertyId;
		const char* labelKey= field.labelKey;
		const auto getter= field.getter;
		const auto setter= field.setter;
		m_entityAccessor->setPropertyRenderer(
			propertyId,
			[this, propertyId, labelKey, getter, setter](const PropertyDescriptorConstPtr& /*desc*/) -> bool
			{
				auto surfaceComponent= std::dynamic_pointer_cast<SurfaceShapeComponent>(getShapeComponent());
				if (!surfaceComponent)
					return false;

				SurfaceShapeDefinitionPtr surfaceDef= surfaceComponent->getSurfaceShapeDefinition();
				float value= (surfaceDef.get()->*getter)();
				if (MkGui::drawFloatSliderProperty(m_defaultGuiStyle,
												   surfaceComponent->makePropertyUIIdentifier(propertyId),
												   locText(labelKey), value, 0.f, 1.f, 0.f, 1.f))
				{
					addDeferredGuiEvent([surfaceDef, setter, value]() { (surfaceDef.get()->*setter)(value); });
				}
				return true;
			});
	}

	// The status line, the picture with the crop and the bend lines, the profile's path editor,
	// then one row per profile anchor
	m_entityAccessor->setPropertyRenderer(
		SurfaceShapeDefinition::k_profilePropertyId,
		[this](const PropertyDescriptorConstPtr& /*desc*/) -> bool
		{
			auto surfaceComponent= std::dynamic_pointer_cast<SurfaceShapeComponent>(getShapeComponent());
			if (!surfaceComponent)
				return false;

			const eSurfaceShapeStatus status= surfaceComponent->getSurfaceStatus();
			MkGui::drawStaticWrappedTextProperty(m_defaultGuiStyle, locText("surfaceShape.status"),
												 locText(SurfaceShapeComponent::getSurfaceStatusLocKey(status)));

			drawPicture(surfaceComponent);
			drawProfileEditor(surfaceComponent);
			drawProfilePoints(surfaceComponent);
			return true;
		});
}

void GuiPanel_SurfaceShapeComponent::beginDragGesture(const std::string& gestureId)
{
	if (TransactionHistory* transactionHistory= getOwnerAppStage()->getOwnerWindow()->getTransactionHistory())
		transactionHistory->beginGesture(gestureId);
}

void GuiPanel_SurfaceShapeComponent::endDragGesture()
{
	if (TransactionHistory* transactionHistory= getOwnerAppStage()->getOwnerWindow()->getTransactionHistory())
		transactionHistory->endGesture();
}

void GuiPanel_SurfaceShapeComponent::drawPicture(SurfaceShapeComponentPtr surfaceComponent)
{
	IMkTexturePtr picture= surfaceComponent->getSurfacePictureTexture();
	if (!picture || picture->getGlTextureId() == 0 || picture->getTextureHeight() == 0)
		return;

	SurfaceShapeDefinitionPtr surfaceDef= surfaceComponent->getSurfaceShapeDefinition();
	MikanVector2f cropMin, cropMax;
	surfaceDef->getOrderedCrop(cropMin, cropMax);

	// The whole picture, v= 0 at its top as the mesh samples it
	const float aspect= (float)picture->getTextureWidth() / (float)picture->getTextureHeight();
	const float height= k_pictureFrames * ImGui::GetFrameHeight();
	const float width= std::min(height * aspect, ImGui::GetContentRegionAvail().x);
	const ImVec2 size(width, width / aspect);
	const ImVec2 topLeft= ImGui::GetCursorScreenPos();
	ImGui::Image((ImTextureID)(intptr_t)picture->getGlTextureId(), size);

	ImDrawList* drawList= ImGui::GetWindowDrawList();
	const ImVec2 cropTopLeft(topLeft.x + cropMin.x * size.x, topLeft.y + cropMin.y * size.y);
	const ImVec2 cropBottomRight(topLeft.x + cropMax.x * size.x, topLeft.y + cropMax.y * size.y);
	drawList->AddRect(cropTopLeft, cropBottomRight, k_cropColor, 0.f, 0, 2.f);

	// The bend lines sit at hip_v and knee_v of the way down the crop
	const float cropHeight= cropBottomRight.y - cropTopLeft.y;
	auto lineY= [&](float bendV) { return cropTopLeft.y + bendV * cropHeight; };
	const float hipY= lineY(surfaceDef->getHipV());
	const float kneeY= lineY(surfaceDef->getKneeV());

	const ImVec2 mouse= ImGui::GetIO().MousePos;
	const bool bInsideCrop= mouse.x >= cropTopLeft.x && mouse.x <= cropBottomRight.x;
	const float grabPixels= k_grabRadius * MkGui::getUiScale();
	const bool bNearHip= bInsideCrop && std::abs(mouse.y - hipY) <= grabPixels;
	const bool bNearKnee= bInsideCrop && std::abs(mouse.y - kneeY) <= grabPixels;

	if (m_drag == eDrag::none && ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)
		&& (bNearHip || bNearKnee) && cropHeight > 0.f)
	{
		m_drag= bNearHip ? eDrag::hipLine : eDrag::kneeLine;
		beginDragGesture("surface_bend_line");
	}

	if (m_drag == eDrag::hipLine || m_drag == eDrag::kneeLine)
	{
		if (ImGui::IsMouseDown(ImGuiMouseButton_Left) && cropHeight > 0.f)
		{
			const float bendV= std::clamp((mouse.y - cropTopLeft.y) / cropHeight, k_minBendV, 1.f - k_minBendV);
			const bool bHip= m_drag == eDrag::hipLine;
			addDeferredGuiEvent(
				[surfaceDef, bendV, bHip]()
				{
					if (bHip)
						surfaceDef->setHipV(bendV);
					else
						surfaceDef->setKneeV(bendV);
				});
		}
		else
		{
			m_drag= eDrag::none;
			endDragGesture();
		}
	}

	const bool bHipActive= m_drag == eDrag::hipLine || (m_drag == eDrag::none && bNearHip);
	const bool bKneeActive= m_drag == eDrag::kneeLine || (m_drag == eDrag::none && !bNearHip && bNearKnee);
	drawList->AddLine(ImVec2(cropTopLeft.x, hipY), ImVec2(cropBottomRight.x, hipY), k_hipColor,
					  bHipActive ? 3.f : 1.5f);
	drawList->AddLine(ImVec2(cropTopLeft.x, kneeY), ImVec2(cropBottomRight.x, kneeY), k_kneeColor,
					  bKneeActive ? 3.f : 1.5f);
	if (bHipActive || bKneeActive)
		ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);

	ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
	ImGui::TextWrapped("%s", locText("surfaceShape.pictureHint"));
	ImGui::PopStyleColor();
}

void GuiPanel_SurfaceShapeComponent::ProfileEditRecorder::BeginEdit(ImVectorEditor::EditKind kind, int anchorIndex)
{
	bBegan= true;
	if (kind == ImVectorEditor::EditKind::AddHandle)
		handlesAddedAnchor= anchorIndex;
}

void GuiPanel_SurfaceShapeComponent::ProfileEditRecorder::EndEdit() { bEnded= true; }

namespace
{
// The editor's path units per meter. Its fixed sizes are in path units (the length of the handles a double click
// adds, the drag a new pen anchor needs before it takes handles), so the path is held near millimeters. A power of
// two keeps the round trip through meters exact.
const float k_profileUnitsPerMeter= 1024.f;

static_assert((int)ImVectorEditor::HandleMode::Corner == (int)eSurfaceProfileHandleMode::corner
				  && (int)ImVectorEditor::HandleMode::Mirrored == (int)eSurfaceProfileHandleMode::mirrored
				  && (int)ImVectorEditor::HandleMode::Aligned == (int)eSurfaceProfileHandleMode::aligned
				  && (int)ImVectorEditor::HandleMode::Free == (int)eSurfaceProfileHandleMode::free,
			  "the profile's handle modes are the editor's, in its order");

ImVec2 metersToPathUnits(const glm::vec2& meters)
{
	return ImVec2(meters.x * k_profileUnitsPerMeter, meters.y * k_profileUnitsPerMeter);
}

glm::vec2 pathUnitsToMeters(const ImVec2& pathUnits)
{
	return glm::vec2(pathUnits.x / k_profileUnitsPerMeter, pathUnits.y / k_profileUnitsPerMeter);
}

ImVectorEditor::Path profileToPath(const std::vector<SurfaceProfileAnchor>& profile)
{
	ImVectorEditor::Path path;
	for (const SurfaceProfileAnchor& profileAnchor : profile)
	{
		ImVectorEditor::Anchor anchor;
		anchor.position= metersToPathUnits(profileAnchor.position);
		anchor.handleIn= metersToPathUnits(profileAnchor.handleIn);
		anchor.handleOut= metersToPathUnits(profileAnchor.handleOut);
		anchor.hasHandleIn= profileAnchor.bHasHandleIn;
		anchor.hasHandleOut= profileAnchor.bHasHandleOut;
		anchor.handleMode= (ImVectorEditor::HandleMode)profileAnchor.handleMode;
		path.anchors.push_back(anchor);
	}
	return path;
}

std::vector<SurfaceProfileAnchor> pathToProfile(const ImVectorEditor::Path& path)
{
	std::vector<SurfaceProfileAnchor> profile;
	for (const ImVectorEditor::Anchor& anchor : path.anchors)
	{
		SurfaceProfileAnchor profileAnchor= {};
		profileAnchor.position= pathUnitsToMeters(anchor.position);
		profileAnchor.handleIn= pathUnitsToMeters(anchor.handleIn);
		profileAnchor.handleOut= pathUnitsToMeters(anchor.handleOut);
		profileAnchor.bHasHandleIn= anchor.hasHandleIn;
		profileAnchor.bHasHandleOut= anchor.hasHandleOut;
		profileAnchor.handleMode= (eSurfaceProfileHandleMode)anchor.handleMode;
		profile.push_back(profileAnchor);
	}
	return profile;
}

bool sameAnchors(const ImVectorEditor::Path& a, const ImVectorEditor::Path& b)
{
	if (a.anchors.size() != b.anchors.size())
		return false;

	for (size_t index= 0; index < a.anchors.size(); ++index)
	{
		const ImVectorEditor::Anchor& anchorA= a.anchors[index];
		const ImVectorEditor::Anchor& anchorB= b.anchors[index];
		if (anchorA.position.x != anchorB.position.x || anchorA.position.y != anchorB.position.y
			|| anchorA.handleIn.x != anchorB.handleIn.x || anchorA.handleIn.y != anchorB.handleIn.y
			|| anchorA.handleOut.x != anchorB.handleOut.x || anchorA.handleOut.y != anchorB.handleOut.y
			|| anchorA.hasHandleIn != anchorB.hasHandleIn || anchorA.hasHandleOut != anchorB.hasHandleOut
			|| anchorA.handleMode != anchorB.handleMode)
			return false;
	}
	return true;
}

// The editor gives a corner anchor turned smooth level handles of a fixed length. On a profile they lie along
// the line through its neighbours instead, each a third of the way to its own neighbour.
void layHandlesAlongNeighbours(ImVectorEditor::Path& path, int anchorIndex)
{
	if (anchorIndex < 0 || anchorIndex >= (int)path.anchors.size())
		return;

	ImVectorEditor::Anchor& anchor= path.anchors[anchorIndex];
	const glm::vec2 position(anchor.position.x, anchor.position.y);
	const ImVec2 previousAnchor= anchorIndex > 0 ? path.anchors[anchorIndex - 1].position : anchor.position;
	const ImVec2 nextAnchor=
		anchorIndex + 1 < (int)path.anchors.size() ? path.anchors[anchorIndex + 1].position : anchor.position;
	const glm::vec2 previous(previousAnchor.x, previousAnchor.y);
	const glm::vec2 next(nextAnchor.x, nextAnchor.y);
	const glm::vec2 direction= next - previous;
	if (!anchor.hasHandleIn || !anchor.hasHandleOut || !(glm::length(direction) > 0.f))
		return;

	// An end anchor has one neighbour, whose third sets both lengths
	float inLength= glm::length(position - previous) / 3.f;
	float outLength= glm::length(next - position) / 3.f;
	if (!(inLength > 0.f))
		inLength= outLength;
	if (!(outLength > 0.f))
		outLength= inLength;

	const glm::vec2 unit= glm::normalize(direction);
	anchor.handleIn= ImVec2(-unit.x * inLength, -unit.y * inLength);
	anchor.handleOut= ImVec2(unit.x * outLength, unit.y * outLength);
}

// The profile with an anchor added after `anchorIndex`: halfway along the run to the next anchor, splitting it
// so its shape holds, or a step below the last anchor
std::vector<SurfaceProfileAnchor> insertProfileAnchor(const std::vector<SurfaceProfileAnchor>& profile,
													  size_t anchorIndex)
{
	std::vector<SurfaceProfileAnchor> newProfile= profile;
	if (anchorIndex >= newProfile.size())
		return newProfile;

	SurfaceProfileAnchor inserted= {};
	if (anchorIndex + 1 == newProfile.size())
	{
		inserted.position= newProfile[anchorIndex].position - glm::vec2(0.f, 0.25f);
		newProfile.push_back(inserted);
		return newProfile;
	}

	SurfaceProfileAnchor& from= newProfile[anchorIndex];
	SurfaceProfileAnchor& to= newProfile[anchorIndex + 1];
	if (!from.bHasHandleOut && !to.bHasHandleIn)
	{
		inserted.position= 0.5f * (from.position + to.position);
	}
	else
	{
		// The run's cubic split at its middle, each new control point halfway between two old ones
		const glm::vec2 p0= from.position;
		const glm::vec2 p1= from.position + (from.bHasHandleOut ? from.handleOut : glm::vec2(0.f));
		const glm::vec2 p2= to.position + (to.bHasHandleIn ? to.handleIn : glm::vec2(0.f));
		const glm::vec2 p3= to.position;
		const glm::vec2 p01= 0.5f * (p0 + p1);
		const glm::vec2 p12= 0.5f * (p1 + p2);
		const glm::vec2 p23= 0.5f * (p2 + p3);
		const glm::vec2 p012= 0.5f * (p01 + p12);
		const glm::vec2 p123= 0.5f * (p12 + p23);
		const glm::vec2 middle= 0.5f * (p012 + p123);

		from.handleOut= p01 - p0;
		to.handleIn= p23 - p3;
		inserted.position= middle;
		inserted.handleIn= p012 - middle;
		inserted.handleOut= p123 - middle;
		inserted.bHasHandleIn= true;
		inserted.bHasHandleOut= true;
		inserted.handleMode= eSurfaceProfileHandleMode::aligned;
	}

	newProfile.insert(newProfile.begin() + anchorIndex + 1, inserted);
	return newProfile;
}
} // namespace

void GuiPanel_SurfaceShapeComponent::fitProfileView(SurfaceShapeDefinitionPtr surfaceDef, const ImVec2& canvasSize)
{
	const std::vector<SurfaceProfileAnchor>& profile= surfaceDef->getProfile();
	// The strip's own bounds with the floor's origin, whatever the surface's size
	glm::vec2 viewMin(0.f);
	glm::vec2 viewMax(0.f, surfaceDef->getHeight());
	for (const glm::vec2& point : buildSurfaceProfileLine(profile, surfaceDef->getHeight()))
	{
		viewMin= glm::min(viewMin, point);
		viewMax= glm::max(viewMax, point);
	}
	for (const SurfaceProfileAnchor& anchor : profile)
	{
		viewMin= glm::min(viewMin, anchor.position);
		viewMax= glm::max(viewMax, anchor.position);
	}
	const glm::vec2 bounds= viewMax - viewMin;
	const float margin= std::max(k_plotMarginFraction * std::max(bounds.x, bounds.y), k_plotMinMargin);
	viewMin-= glm::vec2(margin);
	viewMax+= glm::vec2(margin);

	// Equal axes: one scale, the one that fits both spans, the view's middle at the canvas's
	const glm::vec2 span= viewMax - viewMin;
	const float pixelsPerMeter= std::min(canvasSize.x / span.x, canvasSize.y / span.y);
	const glm::vec2 viewCenter= 0.5f * (viewMin + viewMax);
	m_profileZoom= pixelsPerMeter / k_profileUnitsPerMeter;
	m_profilePan= ImVec2(0.5f * canvasSize.x - viewCenter.x * pixelsPerMeter,
						 0.5f * canvasSize.y + viewCenter.y * pixelsPerMeter);
}

void GuiPanel_SurfaceShapeComponent::drawProfileEditor(SurfaceShapeComponentPtr surfaceComponent)
{
	SurfaceShapeDefinitionPtr surfaceDef= surfaceComponent->getSurfaceShapeDefinition();
	const std::vector<SurfaceProfileAnchor>& profile= surfaceDef->getProfile();
	const std::string editorId=
		surfaceComponent->makePropertyUIIdentifier(SurfaceShapeDefinition::k_profilePropertyId + "_editor");

	ImGui::TextUnformatted(locText("surfaceShape.profile"));

	if (ImGui::RadioButton((std::string(locText("surfaceShape.selectTool")) + "##" + editorId + "_select").c_str(),
						   m_profileTool == ImVectorEditor::Tool::Select))
		m_profileTool= ImVectorEditor::Tool::Select;
	ImGui::SameLine();
	if (ImGui::RadioButton((std::string(locText("surfaceShape.penTool")) + "##" + editorId + "_pen").c_str(),
						   m_profileTool == ImVectorEditor::Tool::Pen))
		m_profileTool= ImVectorEditor::Tool::Pen;

	const ImVec2 canvasSize(ImGui::GetContentRegionAvail().x, k_plotFrames * ImGui::GetFrameHeight());
	if (canvasSize.x <= 1.f || canvasSize.y <= 1.f)
		return;

	if (m_profileViewComponent != surfaceComponent.get())
	{
		m_profileViewComponent= surfaceComponent.get();
		m_profileEditor.ClearSelection();
		fitProfileView(surfaceDef, canvasSize);
	}

	const float uiScale= MkGui::getUiScale();
	ImVectorEditor::Config config;
	config.canvasSize= canvasSize;
	config.tool= m_profileTool;
	config.transform.zoom= m_profileZoom;
	config.transform.pan= m_profilePan;
	// The side plane's up is the canvas's down
	config.transform.objectScale= ImVec2(1.f, -1.f);
	config.delegate= &m_profileEditRecorder;
	// The panel fills the canvas itself, under the axes
	config.style.backgroundColor= IM_COL32(0, 0, 0, 0);
	// A grid line each power of ten of meters that stays at least a few frames apart on screen
	const float pixelsPerMeter= m_profileZoom * k_profileUnitsPerMeter;
	const float minGridMeters= k_plotMinGridPixels * uiScale / std::max(pixelsPerMeter, 1.0e-6f);
	config.style.gridStep= std::pow(10.f, std::ceil(std::log10(minGridMeters))) * k_profileUnitsPerMeter;
	config.style.pathThickness*= uiScale;
	config.style.anchorRadius*= uiScale;
	config.style.handleRadius*= uiScale;
	config.style.hitRadius*= uiScale;
	// Its keys act on whatever is focused, so they are only offered while the cursor is over the canvas and no
	// text field is taking keys
	config.allowKeyboardShortcuts= m_profileEditor.IsHovered() && !ImGui::GetIO().WantTextInput;

	auto toScreen= [&](const ImVec2& origin, const glm::vec2& meters)
	{
		const ImVec2 canvas= config.transform.LocalToCanvas(metersToPathUnits(meters));
		return ImVec2(origin.x + canvas.x, origin.y + canvas.y);
	};

	// The background and the floor and flat strip's plane, under the path
	ImDrawList* drawList= ImGui::GetWindowDrawList();
	const ImVec2 topLeft= ImGui::GetCursorScreenPos();
	const ImVec2 bottomRight(topLeft.x + canvasSize.x, topLeft.y + canvasSize.y);
	const ImVec2 originOnScreen= toScreen(topLeft, glm::vec2(0.f));
	drawList->PushClipRect(topLeft, bottomRight, true);
	drawList->AddRectFilled(topLeft, bottomRight, k_plotBackgroundColor);
	drawList->AddLine(ImVec2(topLeft.x, originOnScreen.y), ImVec2(bottomRight.x, originOnScreen.y), k_plotAxisColor);
	drawList->AddLine(ImVec2(originOnScreen.x, topLeft.y), ImVec2(originOnScreen.x, bottomRight.y), k_plotAxisColor);
	drawList->PopClipRect();

	const ImVectorEditor::Path before= profileToPath(profile);
	ImVectorEditor::Path path= before;
	m_profileEditRecorder.bBegan= false;
	m_profileEditRecorder.bEnded= false;
	m_profileEditRecorder.handlesAddedAnchor= -1;
	const ImVectorEditor::Result result= m_profileEditor.Draw(editorId.c_str(), path, config);
	// The wheel over the canvas zooms it rather than scrolling the panel
	ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);

	// A profile is a strip, never a loop: the pen's click on the first anchor closes nothing
	path.closed= false;
	if (m_profileEditRecorder.handlesAddedAnchor >= 0)
		layHandlesAlongNeighbours(path, m_profileEditRecorder.handlesAddedAnchor);

	// Escape while the pen is adding anchors clears the whole path in the editor, which the profile keeps
	const bool bWriteProfile= result.changed && !result.canceled && !sameAnchors(path, before);

	if (m_profileEditRecorder.bBegan)
		addDeferredGuiEvent([this]() { beginDragGesture("surface_profile"); });
	if (bWriteProfile)
	{
		const std::vector<SurfaceProfileAnchor> newProfile= pathToProfile(path);
		addDeferredGuiEvent([surfaceDef, newProfile]() { surfaceDef->setProfile(newProfile); });
	}
	if (m_profileEditRecorder.bEnded)
		addDeferredGuiEvent([this]() { endDragGesture(); });

	// The wheel zooms about the cursor and the middle button pans
	if (result.viewZoomFactor != 1.f)
	{
		const ImVec2 center= result.viewZoomCenterCanvas;
		m_profilePan= ImVec2(center.x - (center.x - m_profilePan.x) * result.viewZoomFactor,
							 center.y - (center.y - m_profilePan.y) * result.viewZoomFactor);
		m_profileZoom*= result.viewZoomFactor;
	}
	m_profilePan= ImVec2(m_profilePan.x + result.viewPanDelta.x, m_profilePan.y + result.viewPanDelta.y);

	// The rows the mesh is built from over the path, and the hip and knee places on them while each is an
	// interior anchor
	const std::vector<glm::vec2> line= buildSurfaceProfileLine(profile, surfaceDef->getHeight());
	const std::vector<size_t> anchorRows= findSurfaceProfileAnchorRows(profile, surfaceDef->getHeight());
	drawList->PushClipRect(topLeft, bottomRight, true);
	for (size_t index= 1; index < line.size(); ++index)
	{
		drawList->AddLine(toScreen(topLeft, line[index - 1]), toScreen(topLeft, line[index]), k_meshLineColor, uiScale);
	}
	const float markRadius= 2.5f * config.style.anchorRadius;
	if (anchorRows.size() >= 3)
		drawList->AddCircle(toScreen(topLeft, line[anchorRows[1]]), markRadius, k_hipColor, 0, 2.f * uiScale);
	if (anchorRows.size() >= 4)
		drawList->AddCircle(toScreen(topLeft, line[anchorRows[2]]), markRadius, k_kneeColor, 0, 2.f * uiScale);
	drawList->PopClipRect();

	ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
	ImGui::TextWrapped("%s", locText(profile.size() < 2 ? "surfaceShape.flatStrip" : "surfaceShape.plotHint"));
	ImGui::PopStyleColor();
}

void GuiPanel_SurfaceShapeComponent::drawProfilePoints(SurfaceShapeComponentPtr surfaceComponent)
{
	SurfaceShapeDefinitionPtr surfaceDef= surfaceComponent->getSurfaceShapeDefinition();
	const std::vector<SurfaceProfileAnchor>& profile= surfaceDef->getProfile();
	TransactionHistory* transactionHistory= getOwnerAppStage()->getOwnerWindow()->getTransactionHistory();
	const int selectedAnchor= m_profileEditor.GetSelectedAnchor();

	if (!profile.empty())
		ImGui::TextDisabled("%s", locText("surfaceShape.profileColumns"));

	for (size_t anchorIndex= 0; anchorIndex < profile.size(); ++anchorIndex)
	{
		const std::string anchorId= surfaceComponent->makePropertyUIIdentifier(
			SurfaceShapeDefinition::k_profilePropertyId + "_" + std::to_string(anchorIndex));

		const bool bSelected= (int)anchorIndex == selectedAnchor;
		if (bSelected)
			ImGui::PushStyleColor(ImGuiCol_FrameBg, ImGui::GetStyleColorVec4(ImGuiCol_FrameBgActive));

		float values[2]= {profile[anchorIndex].position.x, profile[anchorIndex].position.y};
		ImGui::SetNextItemWidth(160.f * MkGui::getUiScale());
		const bool bChanged= ImGui::DragFloat2(("##" + anchorId).c_str(), values, 0.005f, 0.f, 0.f, "%.3f");
		if (bChanged)
		{
			// The handles are offsets, so they move with the anchor
			const glm::vec2 position(values[0], values[1]);
			addDeferredGuiEvent(
				[surfaceDef, anchorIndex, position]()
				{
					std::vector<SurfaceProfileAnchor> newProfile= surfaceDef->getProfile();
					if (anchorIndex < newProfile.size())
					{
						newProfile[anchorIndex].position= position;
						surfaceDef->setProfile(newProfile);
					}
				});
		}
		if (transactionHistory)
		{
			if (ImGui::IsItemActive())
				transactionHistory->beginGesture("surface_profile");
			else if (ImGui::IsItemDeactivated())
				transactionHistory->endGesture();
		}
		if (bSelected)
			ImGui::PopStyleColor();

		ImGui::SameLine();
		// Glyph buttons with the name on hover, so a row fits the panel's width
		const bool bRemove= ImGui::Button((std::string(ICON_FK_TRASH_O) + "##" + anchorId + "_remove").c_str());
		ImGui::SetItemTooltip("%s", locText("surfaceShape.removePoint"));
		if (bRemove)
		{
			m_profileEditor.ClearSelection();
			addDeferredGuiEvent(
				[surfaceDef, anchorIndex]()
				{
					std::vector<SurfaceProfileAnchor> newProfile= surfaceDef->getProfile();
					if (anchorIndex < newProfile.size())
					{
						newProfile.erase(newProfile.begin() + anchorIndex);
						surfaceDef->setProfile(newProfile);
					}
				});
		}

		ImGui::SameLine();
		const bool bInsert= ImGui::Button((std::string(ICON_FK_PLUS) + "##" + anchorId + "_insert").c_str());
		ImGui::SetItemTooltip("%s", locText("surfaceShape.insertPoint"));
		if (bInsert)
		{
			m_profileEditor.ClearSelection();
			addDeferredGuiEvent(
				[surfaceDef, anchorIndex]()
				{ surfaceDef->setProfile(insertProfileAnchor(surfaceDef->getProfile(), anchorIndex)); });
		}
	}

	if (MkGui::drawGlyphButtonWithLabel(
			surfaceComponent->makePropertyUIIdentifier(SurfaceShapeDefinition::k_profilePropertyId + "_add"),
			ICON_FK_PLUS, locText("surfaceShape.addPoint")))
	{
		addDeferredGuiEvent(
			[surfaceDef]()
			{
				// A new profile starts as the flat strip's two ends, a later anchor a step below the last
				std::vector<SurfaceProfileAnchor> newProfile= surfaceDef->getProfile();
				if (newProfile.empty())
				{
					SurfaceProfileAnchor top= {};
					top.position= glm::vec2(0.f, surfaceDef->getHeight());
					SurfaceProfileAnchor bottom= {};
					newProfile.push_back(top);
					newProfile.push_back(bottom);
				}
				else
				{
					newProfile= insertProfileAnchor(newProfile, newProfile.size() - 1);
				}
				surfaceDef->setProfile(newProfile);
			});
	}
}
