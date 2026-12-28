// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#include "CameraComponent.h"
#include "IconsForkAwesome.h"
#include "DrawLayerNode.h"
#include "MkMaterial.h"
#include "MikanRenderModelResource.h"
#include "MikanModelResourceManager.h"
#include "IMkShader.h"
#include "MikanShaderCache.h"
#include "MkStateStack.h"
#include "MkStateModifiers.h"
#include "IMkState.h"
#include "IMkTexture.h"
#include "IMkTriangulatedMesh.h"
#include "MkMaterialInstance.h"
#include "IMkGraphicsContext.h"
#include "LocText.h"
#include "Logger.h"
#include "MainWindow.h"
#include "NodeEditorState.h"
#include "MkGuiDrawUtils.h"
#include "MkGuiStyleManager.h"

#include "QuadStencilComponent.h"
#include "BoxStencilComponent.h"
#include "ModelStencilComponent.h"
#include "QuadStencilSystem.h"
#include "BoxStencilSystem.h"
#include "ModelStencilSystem.h"

#include "Graphs/CompositorNodeGraph.h"
#include "Graphs/NodeEvaluator.h"

#include "Pins/ArrayPin.h"
#include "Pins/FloatPin.h"
#include "Pins/FlowPin.h"
#include "Pins/IntPin.h"
#include "Pins/NodePin.h"
#include "Pins/PropertyPin.h"
#include "Pins/TexturePin.h"

#include "Properties/GraphMaterialProperty.h"
#include "Properties/GraphStencilProperty.h"
#include "Properties/GraphTextureProperty.h"

#include "StringUtils.h"

#include "imgui.h"

#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <typeinfo>
#include "MkGL.h"

#include "MikanProfiler.h"
#include "MikanProfilerGpu.h"

// -- DrawLayerNodeConfig -----

configuru::Config DrawLayerNodeConfig::writeToJSON()
{
	configuru::Config pt= NodeConfig::writeToJSON();

	pt["blend_mode"]= k_compositorBlendModeStrings[(int)blendMode];
	pt["stencil_mode"]= k_compositorStencilModeStrings[(int)stencilMode];
	pt["vertical_flip"]= bVerticalFlip;
	pt["invert_when_camera_inside"]= bInvertWhenCameraInside;

	CommonConfig::writeStdMap(pt, "float_defaults", m_floatDefaults);
	CommonConfig::writeStdArrayMap<float, 2>(pt, "float2_defaults", m_float2Defaults);
	CommonConfig::writeStdArrayMap<float, 3>(pt, "float3_defaults", m_float3Defaults);
	CommonConfig::writeStdArrayMap<float, 4>(pt, "float4_defaults", m_float4Defaults);

	return pt;
}

void DrawLayerNodeConfig::readFromJSON(const configuru::Config& pt)
{
	NodeConfig::readFromJSON(pt);

	std::string blendModeString=
		pt.get_or<std::string>("blend_mode", k_compositorBlendModeStrings[(int)eCompositorBlendMode::blendOff]);
	// TODO: Blend mode enum name change. Remove this after we upgrade all graphs
	if (blendModeString == "blendOn")
	{
		blendModeString= k_compositorBlendModeStrings[(int)eCompositorBlendMode::blendNormal];
	}
	blendMode= resolveCompositorBlendMode(blendModeString, eCompositorBlendMode::blendOff);

	const std::string stencilModeString=
		pt.get_or<std::string>("stencil_mode", k_stencilTypeStrings[(int)eCompositorStencilMode::insideStencil]);
	stencilMode= StringUtils::FindEnumValue<eCompositorStencilMode>(stencilModeString, k_compositorStencilModeStrings);

	bVerticalFlip= pt.get_or<bool>("vertical_flip", false);
	bInvertWhenCameraInside= pt.get_or<bool>("invert_when_camera_inside", false);

	CommonConfig::readStdMap(pt, "float_defaults", m_floatDefaults);
	CommonConfig::readStdArrayMap(pt, "float2_defaults", m_float2Defaults);
	CommonConfig::readStdArrayMap(pt, "float3_defaults", m_float3Defaults);
	CommonConfig::readStdArrayMap(pt, "float4_defaults", m_float4Defaults);
}

// -- DrawLayerNode -----
DrawLayerNode::~DrawLayerNode()
{
	// Free pin references
	m_materialPin= nullptr;
	m_stencilsPin= nullptr;

	// Clean up render resources
	m_material= nullptr;

	// Stop listening to events from owner graph
	DrawLayerNode::setOwnerGraph(NodeGraphPtr());
}

bool DrawLayerNode::loadFromConfig(NodeConfigConstPtr nodeConfig)
{
	if (Node::loadFromConfig(nodeConfig))
	{
		auto drawLayerNodeConfig= std::static_pointer_cast<const DrawLayerNodeConfig>(nodeConfig);

		m_blendMode= drawLayerNodeConfig->blendMode;
		m_stencilMode= drawLayerNodeConfig->stencilMode;
		m_bVerticalFlip= drawLayerNodeConfig->bVerticalFlip;
		m_bInvertWhenCameraInside= drawLayerNodeConfig->bInvertWhenCameraInside;
		m_floatDefaults= drawLayerNodeConfig->m_floatDefaults;
		m_float2Defaults= drawLayerNodeConfig->m_float2Defaults;
		m_float3Defaults= drawLayerNodeConfig->m_float3Defaults;
		m_float4Defaults= drawLayerNodeConfig->m_float4Defaults;

		return true;
	}

	return false;
}

void DrawLayerNode::onGraphLoaded(bool success)
{
	if (success)
	{
		// Push the loaded values into the pins before anything reads them back. A dynamic pin
		// serializes no value of its own, so it restores at zero and the node's defaults map is
		// the only record; rebuildInputPins below captures the pins into that map first, which
		// would bank the zeroes over what was just loaded.
		applyDynamicPinDefaultValues();

		// Make sure we have a material input pin
		PropertyPinPtr materialInPin= getFirstPinOfType<PropertyPin>(eNodePinDirection::INPUT);
		if (materialInPin && materialInPin->getPropertyClassName() == GraphMaterialProperty::k_propertyClassName)
		{
			setMaterialPin(materialInPin);
			m_materialPin->copyValueFromSourcePin();

			auto materialProperty= std::dynamic_pointer_cast<GraphMaterialProperty>(m_materialPin->getValue());
			if (materialProperty)
			{
				setMaterial(materialProperty->getMaterialResource());
				// Loaded pins carry the flags of the material as it was saved, so refresh them against
				// the material as loaded now (a default texture makes its pin optional)
				rebuildInputPins();
			}
		}

		// Make sure we have a stencil input pin
		ArrayPinPtr stencilInPin= getFirstPinOfType<ArrayPin>(eNodePinDirection::INPUT);
		if (stencilInPin && stencilInPin->getElementClassName() == GraphStencilProperty::k_propertyClassName)
		{
			setStencilsPin(stencilInPin);
		}
	}

	applyDynamicPinDefaultValues();
}

void DrawLayerNode::saveToConfig(NodeConfigPtr nodeConfig) const
{
	auto drawLayerNodeConfig= std::static_pointer_cast<DrawLayerNodeConfig>(nodeConfig);

	for (auto& pin : m_pinsIn)
	{
		if (pin->getIsDynamicPin())
		{
			if (FloatPinPtr floatPin= std::dynamic_pointer_cast<FloatPin>(pin))
			{
				drawLayerNodeConfig->m_floatDefaults[floatPin->getName()]= floatPin->getDefaultValue();
			}
			else if (Float2PinPtr float2Pin= std::dynamic_pointer_cast<Float2Pin>(pin))
			{
				drawLayerNodeConfig->m_float2Defaults[float2Pin->getName()]= float2Pin->getDefaultValue();
			}
			else if (Float3PinPtr float3Pin= std::dynamic_pointer_cast<Float3Pin>(pin))
			{
				drawLayerNodeConfig->m_float3Defaults[float3Pin->getName()]= float3Pin->getDefaultValue();
			}
			else if (Float4PinPtr float4Pin= std::dynamic_pointer_cast<Float4Pin>(pin))
			{
				drawLayerNodeConfig->m_float4Defaults[float4Pin->getName()]= float4Pin->getDefaultValue();
			}
		}
	}

	drawLayerNodeConfig->blendMode= m_blendMode;
	drawLayerNodeConfig->stencilMode= m_stencilMode;
	drawLayerNodeConfig->bVerticalFlip= m_bVerticalFlip;
	drawLayerNodeConfig->bInvertWhenCameraInside= m_bInvertWhenCameraInside;

	Node::saveToConfig(nodeConfig);
}

void DrawLayerNode::setOwnerGraph(NodeGraphPtr newOwnerGraph)
{
	if (newOwnerGraph != m_ownerGraph)
	{
		if (m_ownerGraph)
		{
			m_ownerGraph->OnGraphLoaded-= MakeDelegate(this, &DrawLayerNode::onGraphLoaded);
			m_ownerGraph->OnPropertyModifed-= MakeDelegate(this, &DrawLayerNode::onGraphPropertyModified);
			m_ownerGraph= nullptr;
		}

		if (newOwnerGraph)
		{
			newOwnerGraph->OnGraphLoaded+= MakeDelegate(this, &DrawLayerNode::onGraphLoaded);
			newOwnerGraph->OnPropertyModifed+= MakeDelegate(this, &DrawLayerNode::onGraphPropertyModified);
			m_ownerGraph= newOwnerGraph;
		}
	}
}

void DrawLayerNode::onGraphPropertyModified(t_graph_property_id id)
{
	if (!m_materialPin || isPendingDeletion())
		return;

	auto materialProperty= std::dynamic_pointer_cast<GraphMaterialProperty>(m_materialPin->getValue());
	if (materialProperty && materialProperty->getId() == id)
	{
		// Recreate the instance against the recompiled program and track its uniforms
		setMaterial(materialProperty->getMaterialResource());
		rebuildInputPins();
	}
}

bool DrawLayerNode::editorCanAcceptProperty(NodePinPtr pin, GraphPropertyPtr property) const
{
	if (pin != m_materialPin)
		return true;

	auto materialProperty= std::dynamic_pointer_cast<GraphMaterialProperty>(property);
	return !materialProperty || materialProperty->isCompatibleWithDomain(eMaterialDomain::compositor);
}

void DrawLayerNode::setMaterialPin(PropertyPinPtr inPin) { m_materialPin= inPin; }

void DrawLayerNode::setStencilsPin(ArrayPinPtr inPin) { m_stencilsPin= inPin; }

void DrawLayerNode::setMaterial(MkMaterialConstPtr inMaterial)
{
	m_material= inMaterial;
	m_materialInstance= m_material ? createMkMaterialInstance(inMaterial) : MkMaterialInstancePtr();
}

bool DrawLayerNode::evaluateNode(NodeEvaluator& evaluator)
{
	bool bSuccess= true;

	if (!m_material)
	{
		evaluator.addError(NodeEvaluationError(eNodeEvaluationErrorCode::missingInput, "Missing material", this));
		bSuccess= false;
	}

	if (bSuccess && !evaluateInputs(evaluator))
	{
		bSuccess= false;
	}

	auto compositorGraph= std::static_pointer_cast<CompositorNodeGraph>(getOwnerGraph());
	CameraComponentPtr cameraComponent= compositorGraph->getBoundCameraComponent();
	if (bSuccess)
	{
		bSuccess= cameraComponent != nullptr;
	}

	if (bSuccess)
	{
		// Map input pins to the layer material
		for (auto& pin : m_pinsIn)
		{
			// Only consider dynamic pins
			if (!pin->getIsDynamicPin())
				continue;

			if (FloatPinPtr floatPin= std::dynamic_pointer_cast<FloatPin>(pin))
			{
				m_materialInstance->setFloatByUniformName(pin->getName(), floatPin->getValue());
			}
			else if (Float2PinPtr float2Pin= std::dynamic_pointer_cast<Float2Pin>(pin))
			{
				m_materialInstance->setVec2ByUniformName(pin->getName(), glm::make_vec2(float2Pin->getValue().data()));
			}
			else if (Float3PinPtr float3Pin= std::dynamic_pointer_cast<Float3Pin>(pin))
			{
				m_materialInstance->setVec3ByUniformName(pin->getName(), glm::make_vec3(float3Pin->getValue().data()));
			}
			else if (Float4PinPtr float4Pin= std::dynamic_pointer_cast<Float4Pin>(pin))
			{
				m_materialInstance->setVec4ByUniformName(pin->getName(), glm::make_vec4(float4Pin->getValue().data()));
			}
			// TODO
			// else if (IntPinPtr floatPin = std::dynamic_pointer_cast<IntPin>(pin))
			//{
			//	m_materialInstance->setIntByUniformName(pin->getName(), floatPin->getValue());
			//}
			// else if (Int2PinPtr float2Pin = std::dynamic_pointer_cast<Int2Pin>(pin))
			//{
			//	m_materialInstance->setInt2ByUniformName(pin->getName(), glm::make_vec2(float2Pin->getValue().data()));
			//}
			// else if (Int3PinPtr float3Pin = std::dynamic_pointer_cast<Int3Pin>(pin))
			//{
			//	m_materialInstance->setInt3ByUniformName(pin->getName(), glm::make_vec3(float3Pin->getValue().data()));
			//}
			// else if (Int4PinPtr float4Pin = std::dynamic_pointer_cast<Int4Pin>(pin))
			//{
			//	m_materialInstance->setInt4ByUniformName(pin->getName(), glm::make_vec4(float3Pin->getValue().data()));
			//}
			// else if (Mat4PinPtr mat4Pin = std::dynamic_pointer_cast<Mat4Pin>(pin))
			//{
			//	m_materialInstance->setMat4ByUniformName(pin->getName(), mat4Pin->getValue()));
			//}
			else if (TexturePinPtr texturePin= std::dynamic_pointer_cast<TexturePin>(pin))
			{
				IMkTexturePtr texturePtr= texturePin->getValue();
				if (texturePtr)
				{
					m_materialInstance->setTextureByUniformName(pin->getName(), texturePtr);
				}
			}
		}

		{
			IMkGraphicsContext* graphicsContext= evaluator.getCurrentGraphicsContext();
			MkScopedState mkStateScope= graphicsContext->getMkStateStack().createScopedState("Draw Layer Node");
			IMkState* mkState= mkStateScope.getStackState();

			// Set the blend mode
			switch (m_blendMode)
			{
			case eCompositorBlendMode::blendOff:
			{
				mkState->disableFlag(eMkStateFlagType::blend);
			}
			break;
			case eCompositorBlendMode::blendNormal:
			{
				// https://www.andersriggelsen.dk/glblendfunc.php
				// (sR*sA) + (dR*(1-sA)) = rR
				// (sG*sA) + (dG*(1-sA)) = rG
				// (sB*sA) + (dB*(1-sA)) = rB
				// (sA*sA) + (dA*(1-sA)) = rA
				mkState->enableFlag(eMkStateFlagType::blend);

				mkStateSetBlendFunc(mkState, eMkBlendFunction::SRC_ALPHA, eMkBlendFunction::ONE_MINUS_SRC_ALPHA);
				mkStateSetBlendEquation(mkState, eMkBlendEquation::ADD);
			}
			break;
			case eCompositorBlendMode::blendMultiply:
			{
				// https://www.andersriggelsen.dk/glblendfunc.php
				// (sR*dR) + (dR*0) = rR
				// (sG*dG) + (dG*0) = rG
				// (sB*dB) + (dB*0) = rB
				// (sA*dA) + (dA*0) = rA
				mkState->enableFlag(eMkStateFlagType::blend);

				mkStateSetBlendFunc(mkState, eMkBlendFunction::DST_COLOR, eMkBlendFunction::ZERO);
				mkStateSetBlendEquation(mkState, eMkBlendEquation::ADD);
			}
			break;
			}

			// Apply any Stencils assigned to the node
			if (m_stencilMode != eCompositorStencilMode::noStencil)
			{
				evaluateQuadStencils(cameraComponent, mkState);
				evaluateBoxStencils(cameraComponent, mkState);
				evaluateModelStencils(cameraComponent, mkState);
			}

			// Bind the layer shader program and uniform parameters.
			// This will fail unless all of the shader uniform parameters are bound.
			MkScopedMaterialBinding materialBinding= m_material->bindMaterial();
			if (materialBinding)
			{
				MkScopedMaterialInstanceBinding materialInstanceBinding=
					m_materialInstance->bindMaterialInstance(materialBinding);

				if (materialInstanceBinding)
				{
					if (m_bVerticalFlip)
						compositorGraph->getLayerVFlippedMesh()->drawElements();
					else
						compositorGraph->getLayerMesh()->drawElements();
				}
				else
				{
					evaluator.addError(
						NodeEvaluationError(eNodeEvaluationErrorCode::materialError,
											StringUtils::stringify("Unable to bind ", m_material->getName()), this));
					for (const auto& iter : materialInstanceBinding.getUnboundUniforms())
					{
						evaluator.addError(NodeEvaluationError(eNodeEvaluationErrorCode::materialError,
															   StringUtils::stringify("Missing uniform: ", iter),
															   this));
					}
					bSuccess= false;
				}
			}
			else
			{
				evaluator.addError(NodeEvaluationError(eNodeEvaluationErrorCode::materialError,
													   StringUtils::stringify("Unable to bind ", m_material->getName()),
													   this));
				for (const auto& iter : materialBinding.getUnboundUniforms())
				{
					evaluator.addError(NodeEvaluationError(eNodeEvaluationErrorCode::materialError,
														   StringUtils::stringify("Missing uniform: ", iter), this));
				}
				bSuccess= false;
			}
		}
	}

	return bSuccess;
}

FlowPinPtr DrawLayerNode::getOutputFlowPin() const { return getFirstPinOfType<FlowPin>(eNodePinDirection::OUTPUT); }

void DrawLayerNode::editorOnDoubleClicked(const NodeEditorState& editorState)
{
	auto materialProperty= m_materialPin ? std::dynamic_pointer_cast<GraphMaterialProperty>(m_materialPin->getValue())
										 : GraphMaterialPropertyPtr();
	if (materialProperty)
	{
		materialProperty->editorOpenSourceGraph();
	}
}

void DrawLayerNode::editorRenderPropertySheet(const NodeEditorState& editorState)
{
	// title bar
	if (MkGui::drawPropertySheetHeader(editorState.styleManager->getStyle("node_editor_panel_header"),
									   locText("nodes.drawLayerHeader")))
	{
		MkGuiStyleConstPtr propertyStyle= editorState.styleManager->getStyle("node_editor_property_value");

		// Material
		const std::string material_name= m_material ? m_material->getName() : "<INVALID>";
		MkGui::drawStaticTextProperty(propertyStyle, locText("nodes.material"), material_name);

		// Blend Mode
		const std::string blendModeItems= std::string(locText("nodes.blendOff")) + '\0' + locText("nodes.blendNormal")
										  + '\0' + locText("nodes.blendMultiply") + '\0';
		int iBlendMode= (int)m_blendMode;
		if (MkGui::drawSimpleComboBoxProperty(propertyStyle, "drawLayerNodeBlendMode", locText("nodes.blendMode"),
											  blendModeItems.c_str(), iBlendMode))
		{
			m_blendMode= (eCompositorBlendMode)iBlendMode;
		}

		// Stencil Mode
		const std::string stencilModeItems= std::string(locText("nodes.stencilNone")) + '\0'
											+ locText("nodes.stencilInside") + '\0' + locText("nodes.stencilOutside")
											+ '\0';
		int iStencilMode= (int)m_stencilMode;
		if (MkGui::drawSimpleComboBoxProperty(propertyStyle, "drawLayerNodeStencilMode", locText("nodes.stencilMode"),
											  stencilModeItems.c_str(), iStencilMode))
		{
			m_stencilMode= (eCompositorStencilMode)iStencilMode;
		}

		// Invert when camera inside stencil options
		MkGui::drawCheckBoxProperty(propertyStyle, "drawLayerNodeNodeStencilInvert", locText("nodes.camInsideInvert"),
									m_bInvertWhenCameraInside);

		// Vertical Flip
		MkGui::drawCheckBoxProperty(propertyStyle, "drawLayerNodeNodeVerticalflip", locText("nodes.verticalFlip"),
									m_bVerticalFlip);
	}
}

void DrawLayerNode::onLinkConnected(NodeLinkPtr link, NodePinPtr pin)
{
	if (pin == m_materialPin)
	{
		m_materialPin->copyValueFromSourcePin();

		auto materialProperty= std::dynamic_pointer_cast<GraphMaterialProperty>(m_materialPin->getValue());
		if (materialProperty)
		{
			setMaterial(materialProperty->getMaterialResource());

			// Rebuild the pins since the material changed
			rebuildInputPins();
		}
	}
	else if (pin == m_stencilsPin)
	{
		m_stencilsPin->copyValueFromSourcePin();

		rebuildStencilLists();
	}
}

void DrawLayerNode::onLinkDisconnected(NodeLinkPtr link, NodePinPtr pin)
{
	if (pin == m_materialPin)
	{
		setMaterial(MkMaterialConstPtr());

		// Rebuild the pins since the material changed
		if (!isPendingDeletion())
		{
			rebuildInputPins();
		}
	}
	else if (pin == m_stencilsPin)
	{
		m_stencilsPin->clearArray();

		if (!isPendingDeletion())
		{
			rebuildStencilLists();
		}
	}
}

void DrawLayerNode::rebuildInputPins()
{
	assert(!isPendingDeletion());

	// Index the dynamic pins by name. A pin whose uniform survives with the same
	// data type is kept, so its links and value carry across a material reload.
	captureDynamicPinDefaultValues();
	std::map<std::string, NodePinPtr> unclaimedPins;
	for (NodePinPtr pin : m_pinsIn)
	{
		if (pin->getIsDynamicPin())
		{
			unclaimedPins.insert({pin->getName(), pin});
		}
	}

	// Claim or create an input pin for each shader uniform, in uniform order
	std::vector<NodePinPtr> dynamicPins;
	IMkShaderPtr program= m_material ? m_material->getProgram() : IMkShaderPtr();
	if (program)
	{
		for (auto it= program->getUniformBegin(); it != program->getUniformEnd(); ++it)
		{
			const std::string& uniformName= it->first;
			const eUniformDataType uniformDataType= getUniformSemanticDataType(it->second.semantic);
			const std::string& pinClassName= GraphMaterialProperty::getUniformPinClassName(uniformDataType);
			if (pinClassName.empty())
			{
				assert(false);
				continue;
			}

			NodePinPtr pin;
			auto unclaimedIt= unclaimedPins.find(uniformName);
			if (unclaimedIt != unclaimedPins.end() && unclaimedIt->second->getClassName() == pinClassName)
			{
				pin= unclaimedIt->second;
				unclaimedPins.erase(unclaimedIt);
			}
			else
			{
				pin= addPinByClassName(pinClassName, uniformName, eNodePinDirection::INPUT);
				pin->setIsDynamicPin(true);
				GraphMaterialProperty::initDynamicPinFromMaterialDefault(pin, m_material);
			}

			// A texture the material carries a default for need not be connected
			if (uniformDataType == eUniformDataType::datatype_texture)
			{
				IMkTextureConstPtr defaultTexture;
				pin->setHasDefaultValue(m_material->getTextureByUniformName(uniformName, defaultTexture)
										&& defaultTexture != nullptr);
			}

			dynamicPins.push_back(pin);
		}
	}

	// Delete the dynamic pins no uniform claimed
	for (const auto& [pinName, unclaimedPin] : unclaimedPins)
	{
		getOwnerGraph()->deletePinById(unclaimedPin->getId());
	}

	// Keep the dynamic pins after the fixed ones, in uniform order
	m_pinsIn.erase(
		std::remove_if(m_pinsIn.begin(), m_pinsIn.end(), [](const NodePinPtr& pin) { return pin->getIsDynamicPin(); }),
		m_pinsIn.end());
	m_pinsIn.insert(m_pinsIn.end(), dynamicPins.begin(), dynamicPins.end());

	// Update dynamic pin default values
	applyDynamicPinDefaultValues();
}

void DrawLayerNode::captureDynamicPinDefaultValues()
{
	for (auto& pin : m_pinsIn)
	{
		if (!pin->getIsDynamicPin())
			continue;

		if (FloatPinPtr floatPin= std::dynamic_pointer_cast<FloatPin>(pin))
		{
			m_floatDefaults[floatPin->getName()]= floatPin->getDefaultValue();
		}
		else if (Float2PinPtr float2Pin= std::dynamic_pointer_cast<Float2Pin>(pin))
		{
			m_float2Defaults[float2Pin->getName()]= float2Pin->getDefaultValue();
		}
		else if (Float3PinPtr float3Pin= std::dynamic_pointer_cast<Float3Pin>(pin))
		{
			m_float3Defaults[float3Pin->getName()]= float3Pin->getDefaultValue();
		}
		else if (Float4PinPtr float4Pin= std::dynamic_pointer_cast<Float4Pin>(pin))
		{
			m_float4Defaults[float4Pin->getName()]= float4Pin->getDefaultValue();
		}
	}
}

void DrawLayerNode::applyDynamicPinDefaultValues()
{
	for (auto& pin : m_pinsIn)
	{
		if (pin->getIsDynamicPin())
		{
			const std::string& pinName= pin->getName();

			if (FloatPinPtr floatPin= std::dynamic_pointer_cast<FloatPin>(pin))
			{
				auto defaultIt= m_floatDefaults.find(pinName);
				if (defaultIt != m_floatDefaults.end())
				{
					floatPin->setValue(defaultIt->second);
				}
			}
			else if (Float2PinPtr float2Pin= std::dynamic_pointer_cast<Float2Pin>(pin))
			{
				auto defaultIt= m_float2Defaults.find(pinName);
				if (defaultIt != m_float2Defaults.end())
				{
					float2Pin->setValue(defaultIt->second);
				}
			}
			else if (Float3PinPtr float3Pin= std::dynamic_pointer_cast<Float3Pin>(pin))
			{
				auto defaultIt= m_float3Defaults.find(pinName);
				if (defaultIt != m_float3Defaults.end())
				{
					float3Pin->setValue(defaultIt->second);
				}
			}
			else if (Float4PinPtr float4Pin= std::dynamic_pointer_cast<Float4Pin>(pin))
			{
				auto defaultIt= m_float4Defaults.find(pinName);
				if (defaultIt != m_float4Defaults.end())
				{
					float4Pin->setValue(defaultIt->second);
				}
			}
		}
	}
}

void DrawLayerNode::rebuildStencilLists()
{
	assert(!isPendingDeletion());

	m_quadStencilIds.clear();
	m_boxStencilIds.clear();
	m_modelStencilIds.clear();

	if (m_stencilsPin)
	{
		for (GraphPropertyPtr property : m_stencilsPin->getArray())
		{
			if (!property)
				continue;

			if (property->getClassName() != GraphStencilProperty::k_propertyClassName)
				continue;

			auto stencilProperty= std::static_pointer_cast<GraphStencilProperty>(property);
			StencilComponentPtr stencilComponent= stencilProperty->getStencilComponent();
			if (!stencilComponent)
				continue;

			if (auto quadStencil= std::dynamic_pointer_cast<QuadStencilComponent>(stencilComponent))
			{
				m_quadStencilIds.push_back(quadStencil->getStencilComponentDefinition()->getComponentId());
			}
			else if (auto boxStencil= std::dynamic_pointer_cast<BoxStencilComponent>(stencilComponent))
			{
				m_boxStencilIds.push_back(boxStencil->getStencilComponentDefinition()->getComponentId());
			}
			else if (auto modelStencil= std::dynamic_pointer_cast<ModelStencilComponent>(stencilComponent))
			{
				m_modelStencilIds.push_back(modelStencil->getStencilComponentDefinition()->getComponentId());
			}
		}
	}
}

void DrawLayerNode::evaluateQuadStencils(CameraComponentPtr cameraComponent, IMkState* glParentState)
{
	MIKAN_PROFILE_FUNCTION();
	MIKAN_PROFILE_GPU_SCOPE("Quad stencils");

	auto compositorGraph= std::static_pointer_cast<CompositorNodeGraph>(getOwnerGraph());
	IMkTriangulatedMeshPtr stencilQuadMesh= compositorGraph->getStencilQuadMesh();

	// Get the camera pose matrix for the current tracked video source.
	// World space: the stencils this pose culls against carry world transforms.
	glm::mat4 cameraXform;
	if (!cameraComponent->getWorldSpaceAperturePose(cameraXform))
		return;

	// Also get the the view-projection matrix for the tracked video source
	// (camera view + projection xform used by stencil shader)
	glm::mat4 vpMatrix;
	if (!cameraComponent->getApertureViewProjectionMatrix(vpMatrix))
		return;

	// Collect stencil in view of the tracked camera
	const glm::vec3 cameraForward(cameraXform[2] * -1.f); // Camera forward is along negative z-axis
	const glm::vec3 cameraPosition(cameraXform[3]);

	std::vector<QuadStencilComponentPtr> quadStencilList;
	getObjectSystemOfType<QuadStencilSystem>()->getRelevantQuadStencilList(&m_quadStencilIds, cameraPosition,
																		   cameraForward, quadStencilList);

	if (quadStencilList.size() == 0)
		return;

	// If the camera is behind all double sided stencil quads
	// reverse the stencil function so that video is drawn inside the stencil.
	// This makes the stencils act like a magic portal into the virtual layers.
	bool bInvertStencils= false;
	if (m_bInvertWhenCameraInside)
	{
		int cameraBehindStencilCount= 0;
		int doubleSidedStencilCount= 0;
		for (QuadStencilComponentPtr stencil : quadStencilList)
		{
			auto stencilConfig= stencil->getQuadStencilDefinition();

			if (!stencilConfig->getIsDisabled() && stencilConfig->getIsDoubleSided())
			{
				const glm::mat4 xform= stencil->getWorldTransform();
				const glm::vec3 quadCenter= glm::vec3(xform[3]);
				const glm::vec3 quadNormal= glm::vec3(xform[2]);
				const glm::vec3 cameraToQuadCenter= quadCenter - cameraPosition;

				if (glm::dot(quadNormal, cameraToQuadCenter) > 0.f)
				{
					cameraBehindStencilCount++;
				}

				doubleSidedStencilCount++;
			}
		}
		bInvertStencils= cameraBehindStencilCount > 0 && cameraBehindStencilCount == doubleSidedStencilCount;
	}

	{
		MkScopedState stateScope= glParentState->getOwnerStateStack().createScopedState("evaluateQuadStencils");
		IMkState* mkState= stateScope.getStackState();

		mkStateSetStencilBufferClearValue(mkState, 0);
		glClear(GL_STENCIL_BUFFER_BIT);

		// Do not draw any pixels on the back buffer
		mkStateSetColorMask(mkState, glm::bvec4(false));
		mkStateSetDepthMask(mkState, false);
		// Enables testing AND writing functionalities
		mkState->enableFlag(eMkStateFlagType::stencilTest);
		// Do not test the current value in the stencil buffer, always accept any value on there for drawing
		mkStateSetStencilFunc(mkState, eMkStencilFunction::ALWAYS, 1, 0xFF);
		mkStateSetStencilMask(mkState, 0xFF);
		// Make every test succeed
		mkStateSetStencilOp(mkState, eMkStencilOp::REPLACE, eMkStencilOp::REPLACE, eMkStencilOp::REPLACE);

		MkMaterialInstancePtr materialInstance= stencilQuadMesh->getMaterialInstance();
		MkMaterialConstPtr material= materialInstance->getMaterial();

		if (auto materialBinding= material->bindMaterial())
		{
			// Draw stencil quads first
			for (QuadStencilComponentPtr stencil : quadStencilList)
			{
				// Set the model matrix of stencil quad
				auto stencilConfig= stencil->getQuadStencilDefinition();
				const glm::mat4 xform= stencil->getWorldTransform();
				const glm::vec3 x_axis= glm::vec3(xform[0]) * stencilConfig->getQuadWidth();
				const glm::vec3 y_axis= glm::vec3(xform[1]) * stencilConfig->getQuadHeight();
				const glm::vec3 z_axis= glm::vec3(xform[2]);
				const glm::vec3 position= glm::vec3(xform[3]);
				const glm::mat4 modelMatrix= glm::mat4(glm::vec4(x_axis, 0.f), glm::vec4(y_axis, 0.f),
													   glm::vec4(z_axis, 0.f), glm::vec4(position, 1.f));

				// Set the model-view-projection matrix on the stencil shader
				materialInstance->setMat4BySemantic(eUniformSemantic::modelViewProjectionMatrix,
													vpMatrix * modelMatrix);

				if (auto materialInstanceBinding= materialInstance->bindMaterialInstance(materialBinding))
				{
					// Draw the quad
					stencilQuadMesh->drawElements();
				}
			}
		}
	}
}

void DrawLayerNode::evaluateBoxStencils(CameraComponentPtr cameraComponent, IMkState* glParentState)
{
	MIKAN_PROFILE_FUNCTION();
	MIKAN_PROFILE_GPU_SCOPE("Box stencils");

	auto compositorGraph= std::static_pointer_cast<CompositorNodeGraph>(getOwnerGraph());
	IMkTriangulatedMeshPtr stencilBoxMesh= compositorGraph->getStencilBoxMesh();

	// Get the camera pose matrix for the current tracked video source.
	// World space: the stencils this pose culls against carry world transforms.
	glm::mat4 cameraXform;
	if (!cameraComponent->getWorldSpaceAperturePose(cameraXform))
		return;

	// Also get the the view-projection matrix for the tracked video source
	// (camera view + projection xform used by stencil shader)
	glm::mat4 vpMatrix;
	if (!cameraComponent->getApertureViewProjectionMatrix(vpMatrix))
		return;

	// Collect stencil in view of the tracked camera
	const glm::vec3 cameraForward(cameraXform[2] * -1.f); // Camera forward is along negative z-axis
	const glm::vec3 cameraPosition(cameraXform[3]);

	std::vector<BoxStencilComponentPtr> boxStencilList;
	getObjectSystemOfType<BoxStencilSystem>()->getRelevantBoxStencilList(&m_boxStencilIds, cameraPosition,
																		 cameraForward, boxStencilList);

	if (boxStencilList.size() == 0)
		return;

	{
		MkScopedState stateScope= glParentState->getOwnerStateStack().createScopedState("evaluateBoxStencils");
		IMkState* mkState= stateScope.getStackState();

		mkStateSetStencilBufferClearValue(mkState, 0);
		glClear(GL_STENCIL_BUFFER_BIT);

		// Do not draw any pixels on the back buffer
		mkStateSetColorMask(mkState, glm::bvec4(false));
		mkStateSetDepthMask(mkState, false);
		// Enables testing AND writing functionalities
		mkState->enableFlag(eMkStateFlagType::stencilTest);
		// Do not test the current value in the stencil buffer, always accept any value on there for drawing
		mkStateSetStencilFunc(mkState, eMkStencilFunction::ALWAYS, 1, 0xFF);
		mkStateSetStencilMask(mkState, 0xFF);
		// Make every test succeed
		mkStateSetStencilOp(mkState, eMkStencilOp::REPLACE, eMkStencilOp::REPLACE, eMkStencilOp::REPLACE);

		MkMaterialInstancePtr materialInstance= stencilBoxMesh->getMaterialInstance();
		MkMaterialConstPtr material= materialInstance->getMaterial();

		// Then draw stencil boxes ...
		if (auto materialBinding= material->bindMaterial())
		{
			for (BoxStencilComponentPtr stencil : boxStencilList)
			{
				// Set the model matrix of stencil quad
				auto stencilConfig= stencil->getBoxStencilDefinition();
				const glm::mat4 xform= stencil->getWorldTransform();
				const glm::vec3 x_axis= glm::vec3(xform[0]) * stencilConfig->getBoxXSize();
				const glm::vec3 y_axis= glm::vec3(xform[1]) * stencilConfig->getBoxYSize();
				const glm::vec3 z_axis= glm::vec3(xform[2]) * stencilConfig->getBoxZSize();
				const glm::vec3 position= glm::vec3(xform[3]);
				const glm::mat4 modelMatrix= glm::mat4(glm::vec4(x_axis, 0.f), glm::vec4(y_axis, 0.f),
													   glm::vec4(z_axis, 0.f), glm::vec4(position, 1.f));

				// Set the model-view-projection matrix on the stencil shader
				materialInstance->setMat4BySemantic(eUniformSemantic::modelViewProjectionMatrix,
													vpMatrix * modelMatrix);

				if (auto materialInstanceBinding= materialInstance->bindMaterialInstance(materialBinding))
				{
					// Draw the box
					stencilBoxMesh->drawElements();
				}
			}
		}
	}
}

void DrawLayerNode::evaluateModelStencils(CameraComponentPtr cameraComponent, IMkState* glParentState)
{
	MIKAN_PROFILE_FUNCTION();
	MIKAN_PROFILE_GPU_SCOPE("Model stencils");

	auto compositorGraph= std::static_pointer_cast<CompositorNodeGraph>(getOwnerGraph());

	// Get the camera pose matrix for the current tracked video source.
	// World space: the stencils this pose culls against carry world transforms.
	glm::mat4 cameraXform;
	if (!cameraComponent->getWorldSpaceAperturePose(cameraXform))
		return;

	// Also get the the view-projection matrix for the tracked video source
	// (camera view + projection xform used by stencil shader)
	glm::mat4 vpMatrix;
	if (!cameraComponent->getApertureViewProjectionMatrix(vpMatrix))
		return;

	// Collect stencil in view of the tracked camera
	const glm::vec3 cameraForward(cameraXform[2] * -1.f); // Camera forward is along negative z-axis
	const glm::vec3 cameraPosition(cameraXform[3]);

	std::vector<ModelStencilComponentPtr> modelStencilList;
	getObjectSystemOfType<ModelStencilSystem>()->getRelevantModelStencilList(&m_modelStencilIds, cameraPosition,
																			 cameraForward, modelStencilList);

	if (modelStencilList.size() == 0)
		return;

	{
		MkScopedState stateScope= glParentState->getOwnerStateStack().createScopedState("evaluateModelStencils");
		IMkState* mkState= stateScope.getStackState();

		mkStateSetStencilBufferClearValue(mkState, 0);
		glClear(GL_STENCIL_BUFFER_BIT);

		// Do not draw any pixels on the back buffer
		mkStateSetColorMask(mkState, glm::bvec4(false));
		mkStateSetDepthMask(mkState, false);
		// Enables testing AND writing functionalities
		mkState->enableFlag(eMkStateFlagType::stencilTest);
		// Do not test the current value in the stencil buffer, always accept any value on there for drawing
		mkStateSetStencilFunc(mkState, eMkStencilFunction::ALWAYS, 1, 0xFF);
		mkStateSetStencilMask(mkState, 0xFF);
		// Make every test succeed
		mkStateSetStencilOp(mkState, eMkStencilOp::REPLACE, eMkStencilOp::REPLACE, eMkStencilOp::REPLACE);

		// Then draw stencil models
		for (ModelStencilComponentPtr stencil : modelStencilList)
		{
			auto stencilConfig= stencil->getModelStencilDefinition();
			const MikanStencilID stencilId= stencilConfig->getComponentId();
			MikanRenderModelResourcePtr renderModelResource=
				compositorGraph->getOrLoadStencilRenderModel(stencilConfig);

			if (renderModelResource)
			{
				// Set the model matrix of stencil model
				const glm::mat4 modelMatrix= stencil->getWorldTransform();
				const glm::mat4 mvpMatrix= vpMatrix * modelMatrix;

				for (int meshIndex= 0; meshIndex < renderModelResource->getTriangulatedMeshCount(); ++meshIndex)
				{
					IMkTriangulatedMeshPtr mesh= renderModelResource->getTriangulatedMesh(meshIndex);
					MkMaterialInstancePtr materialInst= mesh->getMaterialInstance();
					MkMaterialConstPtr material= materialInst->getMaterial();

					// Set the model-view-projection matrix on the stencil material instance
					materialInst->setMat4BySemantic(eUniformSemantic::modelViewProjectionMatrix, mvpMatrix);

					// Bind the material and draw the mesh
					// TODO: We could optimize this by sorting on the shader program
					// to minimize the number of shader program switches
					// Or switch to using a GlScene for rendering stencils,
					// which handles the shader program sorting for us.
					auto materialBinding= material->bindMaterial();
					if (materialBinding)
					{
						auto materialInstanceBinding= materialInst->bindMaterialInstance(materialBinding);
						if (materialInstanceBinding)
						{
							mesh->drawElements();
						}
					}
				}
			}
		}
	}
}

// -- ProgramNode Factory -----
NodePtr DrawLayerNodeFactory::createNode(const NodeEditorState& editorState) const
{
	// Create the node and default pins
	// The rest of the input pins can't be connected until we have a material assigned
	auto node= std::static_pointer_cast<DrawLayerNode>(NodeFactory::createNode(editorState));

	// Create default input pins
	FlowPinPtr flowInPin= node->addPin<FlowPin>("flowIn", eNodePinDirection::INPUT);

	PropertyPinPtr materialInPin= node->addPin<PropertyPin>("material", eNodePinDirection::INPUT);
	materialInPin->setPropertyClassName(GraphMaterialProperty::k_propertyClassName);
	node->setMaterialPin(materialInPin);

	// TODO: Add vertex definition attribute to the pin
	ArrayPinPtr stencilListInPin= node->addPin<ArrayPin>("stencils", eNodePinDirection::INPUT);
	stencilListInPin->setElementClassName(GraphStencilProperty::k_propertyClassName);
	stencilListInPin->setHasDefaultValue(true); // Unconnected array pin == no stencils
	node->setStencilsPin(stencilListInPin);

	// Create default output pins
	FlowPinPtr flowOutPin= node->addPin<FlowPin>("flowOut", eNodePinDirection::OUTPUT);

	// If spawned in an editor context from a dangling pin link
	// auto-connect the default pins to a compatible target pin
	autoConnectInputPin(editorState, flowInPin);
	autoConnectOutputPin(editorState, flowOutPin);
	autoConnectInputPin(editorState, materialInPin);
	autoConnectInputPin(editorState, stencilListInPin);

	return node;
}

const char* DrawLayerNode::editorGetHeaderIcon() const { return ICON_FK_CLONE; }
