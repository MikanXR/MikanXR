#include "DrawShapesNode.h"
#include "IconsForkAwesome.h"
#include "CameraComponent.h"
#include "CompositorConstants.h"
#include "IMkGraphicsContext.h"
#include "IMkSceneRenderable.h"
#include "IMkStaticMeshInstance.h"
#include "IMkTexture.h"
#include "IMkMesh.h"
#include "LocText.h"
#include "Logger.h"
#include "MkMaterial.h"
#include "MkMaterialInstance.h"
#include "MkStateStack.h"
#include "MkStateModifiers.h"
#include "IMkState.h"
#include "NodeEditorState.h"
#include "MkGuiDrawUtils.h"
#include "MkGuiStyleManager.h"
#include "StringUtils.h"

#include "ShapeComponent.h"
#include "ShapeUtils.h"

#include "Graphs/CompositorNodeGraph.h"
#include "Graphs/NodeEvaluator.h"

#include "Pins/ArrayPin.h"
#include "Pins/FlowPin.h"
#include "Pins/NodePin.h"

#include "Properties/GraphShapeProperty.h"

#include "imgui.h"

#include <glm/glm.hpp>

// Semantic for MVP in material uniforms
#include "IMkShader.h"

// -- DrawShapesNodeConfig -----
configuru::Config DrawShapesNodeConfig::writeToJSON()
{
	configuru::Config pt= NodeConfig::writeToJSON();

	pt["blend_mode"]= k_compositorBlendModeStrings[(int)blendMode];
	pt["depth_test"]= bDepthTest;
	pt["depth_write"]= bDepthWrite;

	return pt;
}

void DrawShapesNodeConfig::readFromJSON(const configuru::Config& pt)
{
	NodeConfig::readFromJSON(pt);

	const std::string blendModeString=
		pt.get_or<std::string>("blend_mode", k_compositorBlendModeStrings[(int)eCompositorBlendMode::blendNormal]);
	blendMode= resolveCompositorBlendMode(blendModeString, eCompositorBlendMode::blendNormal);

	bDepthTest= pt.get_or<bool>("depth_test", false);
	bDepthWrite= pt.get_or<bool>("depth_write", true);
}

// -- DrawShapesNode -----
bool DrawShapesNode::loadFromConfig(NodeConfigConstPtr nodeConfig)
{
	if (Node::loadFromConfig(nodeConfig))
	{
		auto config= std::static_pointer_cast<const DrawShapesNodeConfig>(nodeConfig);

		m_blendMode= config->blendMode;
		m_bDepthTest= config->bDepthTest;
		m_bDepthWrite= config->bDepthWrite;

		return true;
	}

	return false;
}

void DrawShapesNode::saveToConfig(NodeConfigPtr nodeConfig) const
{
	auto config= std::static_pointer_cast<DrawShapesNodeConfig>(nodeConfig);

	config->blendMode= m_blendMode;
	config->bDepthTest= m_bDepthTest;
	config->bDepthWrite= m_bDepthWrite;

	Node::saveToConfig(nodeConfig);
}

void DrawShapesNode::setOwnerGraph(NodeGraphPtr newOwnerGraph)
{
	if (newOwnerGraph != m_ownerGraph)
	{
		if (m_ownerGraph)
		{
			m_ownerGraph->OnGraphLoaded-= MakeDelegate(this, &DrawShapesNode::onGraphLoaded);
			m_ownerGraph= nullptr;
		}

		if (newOwnerGraph)
		{
			newOwnerGraph->OnGraphLoaded+= MakeDelegate(this, &DrawShapesNode::onGraphLoaded);
			m_ownerGraph= newOwnerGraph;
		}
	}
}

void DrawShapesNode::setShapesPin(ArrayPinPtr inPin) { m_shapesPin= inPin; }

void DrawShapesNode::onGraphLoaded(bool success)
{
	// Don't bother with setup if the graph load failed
	if (!success)
		return;

	// Optionally bind a stencil input pin
	ArrayPinPtr shapesInPin= getFirstPinOfType<ArrayPin>(eNodePinDirection::INPUT);
	if (shapesInPin && shapesInPin->getElementClassName() == GraphShapeProperty::k_propertyClassName)
	{
		setShapesPin(shapesInPin);
	}
}

void DrawShapesNode::onLinkConnected(NodeLinkPtr link, NodePinPtr pin)
{
	if (pin == m_shapesPin)
	{
		m_shapesPin->copyValueFromSourcePin();
	}
}

void DrawShapesNode::onLinkDisconnected(NodeLinkPtr link, NodePinPtr pin)
{
	if (pin == m_shapesPin)
	{
		m_shapesPin->clearArray();
	}
}

bool DrawShapesNode::evaluateNode(NodeEvaluator& evaluator)
{
	if (!evaluateInputs(evaluator))
		return false;

	auto compositorGraph= std::static_pointer_cast<CompositorNodeGraph>(getOwnerGraph());
	CameraComponentPtr cameraComponent= compositorGraph->getBoundCameraComponent();
	if (!cameraComponent)
		return false;

	// Flipped projection, because this draws into the compositor's working framebuffer rather than
	// to the screen. The video layers reach that buffer through a v-flipped quad, so its rows run
	// opposite to GL's default and geometry projected the usual way lands mirrored top to bottom.
	// This is the render-to-texture case conventions.md describes, and the same flip DepthMaskNode
	// already asks for.
	glm::mat4 vpMatrix;
	if (!cameraComponent->getApertureViewProjectionMatrix(vpMatrix, true))
		return false;

	// Gather shape properties from the array pin
	std::vector<GraphShapePropertyPtr> shapeProperties;
	if (m_shapesPin)
	{
		for (auto& propPtr : m_shapesPin->getArray())
		{
			auto shapeProp= std::dynamic_pointer_cast<GraphShapeProperty>(propPtr);
			if (shapeProp && shapeProp->getShapeComponent())
				shapeProperties.push_back(shapeProp);
		}
	}

	if (shapeProperties.empty())
	{
		// No shapes — still evaluate output flow
		return true;
	}

	IMkGraphicsContext* graphicsContext= evaluator.getCurrentGraphicsContext();
	MkScopedState mkStateScope= graphicsContext->getMkStateStack().createScopedState("Draw Shapes Node");
	IMkState* mkState= mkStateScope.getStackState();

	// Set blend mode
	switch (m_blendMode)
	{
	case eCompositorBlendMode::blendOff:
		mkState->disableFlag(eMkStateFlagType::blend);
		break;
	case eCompositorBlendMode::blendNormal:
		mkState->enableFlag(eMkStateFlagType::blend);
		mkStateSetBlendFunc(mkState, eMkBlendFunction::SRC_ALPHA, eMkBlendFunction::ONE_MINUS_SRC_ALPHA);
		mkStateSetBlendEquation(mkState, eMkBlendEquation::ADD);
		break;
	case eCompositorBlendMode::blendMultiply:
		mkState->enableFlag(eMkStateFlagType::blend);
		mkStateSetBlendFunc(mkState, eMkBlendFunction::DST_COLOR, eMkBlendFunction::ZERO);
		mkStateSetBlendEquation(mkState, eMkBlendEquation::ADD);
		break;
	}

	// Depth test, and whether a shape that passes it writes its depth. GL writes depth only while the
	// test is on, so the write switch has no effect with the test off.
	if (m_bDepthTest)
		mkState->enableFlag(eMkStateFlagType::depthTest);
	else
		mkState->disableFlag(eMkStateFlagType::depthTest);
	mkStateSetDepthMask(mkState, m_bDepthWrite);

	// Draw each shape
	std::vector<IMkSceneRenderableConstPtr> renderables;
	for (auto& shapeProp : shapeProperties)
	{
		ShapeComponentPtr shape= shapeProp->getShapeComponent();
		if (!shape)
			continue;

		if (shape->hasValidShapeGraph())
		{
			// Delegate rendering to the shape's node graph, under this node's blend and depth state
			shape->renderShapeGraph(vpMatrix, graphicsContext);
			continue;
		}

		IMkTexturePtr colorTexture= shape->getColorTexture();

		ShapeUtils::gatherShapeRenderables(shape, renderables);
		for (const IMkSceneRenderableConstPtr& renderable : renderables)
		{
			drawShapeRenderable(renderable, vpMatrix, colorTexture);
		}
	}

	return true;
}

void DrawShapesNode::drawShapeRenderable(IMkSceneRenderableConstPtr renderable, const glm::mat4& vpMatrix,
										 IMkTexturePtr colorTexture)
{
	MkMaterialInstancePtr matInst= renderable->getMaterialInstance();
	if (!matInst)
		return;

	MkMaterialConstPtr material= matInst->getMaterial();
	if (!material)
		return;

	// Compute MVP without storing it on the material instance.
	// Storing it via setMat4BySemantic would persist in mat4Sources, which runs
	// AFTER the callback in bindMaterialInstance and would overwrite the scene
	// camera MVP that MkScene::materialInstanceBindCallback correctly sets.
	const glm::mat4 mvpMatrix= vpMatrix * renderable->getModelMatrix();

	// Bind the color texture to the diffuse semantic
	if (colorTexture)
	{
		matInst->setTextureBySemantic(eUniformSemantic::diffuseTexture, colorTexture);
	}

	// Bind material and draw, injecting MVP transiently via callback so it is
	// never written into mat4Sources on the shared material instance.
	if (auto materialBinding= material->bindMaterial())
	{
		BindUniformCallback mvpCallback= [&mvpMatrix](IMkShaderPtr program, eUniformDataType dataType,
													  eUniformSemantic semantic,
													  const std::string& uniformName) -> eUniformBindResult
		{
			if (semantic == eUniformSemantic::modelViewProjectionMatrix)
			{
				return program->setMatrix4x4Uniform(uniformName, mvpMatrix) ? eUniformBindResult::bound
																			: eUniformBindResult::error;
			}
			return eUniformBindResult::unbound;
		};

		if (auto matInstBinding= matInst->bindMaterialInstance(materialBinding, mvpCallback))
		{
			auto staticMeshInst= std::dynamic_pointer_cast<const IMkStaticMeshInstance>(renderable);
			if (staticMeshInst)
			{
				IMkMeshConstPtr mesh= staticMeshInst->getMesh();
				if (mesh)
					mesh->drawElements();
			}
		}
	}
}

FlowPinPtr DrawShapesNode::getOutputFlowPin() const { return getFirstPinOfType<FlowPin>(eNodePinDirection::OUTPUT); }

void DrawShapesNode::editorRenderPropertySheet(const NodeEditorState& editorState)
{
	if (MkGui::drawPropertySheetHeader(editorState.styleManager->getStyle("node_editor_panel_header"),
									   locText("nodes.drawShapesHeader")))
	{
		MkGuiStyleConstPtr propertyStyle= editorState.styleManager->getStyle("node_editor_property_value");

		// Blend Mode
		const std::string blendModeItems= std::string(locText("nodes.blendOff")) + '\0' + locText("nodes.blendNormal")
										  + '\0' + locText("nodes.blendMultiply") + '\0';
		int iBlendMode= (int)m_blendMode;
		if (MkGui::drawSimpleComboBoxProperty(propertyStyle, "drawShapesNodeBlendMode", locText("nodes.blendMode"),
											  blendModeItems.c_str(), iBlendMode))
		{
			m_blendMode= (eCompositorBlendMode)iBlendMode;
		}

		// Depth Test
		MkGui::drawCheckBoxProperty(propertyStyle, "drawShapesNodeDepthTest", locText("nodes.depthTest"), m_bDepthTest);

		// Depth Write
		MkGui::drawCheckBoxProperty(propertyStyle, "drawShapesNodeDepthWrite", locText("nodes.depthWrite"),
									m_bDepthWrite);
	}
}

// -- DrawShapesNodeFactory -----
NodePtr DrawShapesNodeFactory::createNode(const NodeEditorState& editorState) const
{
	auto node= std::static_pointer_cast<DrawShapesNode>(NodeFactory::createNode(editorState));

	// Flow in
	FlowPinPtr flowInPin= node->addPin<FlowPin>("flowIn", eNodePinDirection::INPUT);

	// Shapes array in
	ArrayPinPtr shapesInPin= node->addPin<ArrayPin>("shapes", eNodePinDirection::INPUT);
	shapesInPin->setElementClassName(GraphShapeProperty::k_propertyClassName);
	shapesInPin->setHasDefaultValue(true); // unconnected == no shapes
	node->m_shapesPin= shapesInPin;

	// Flow out
	FlowPinPtr flowOutPin= node->addPin<FlowPin>("flowOut", eNodePinDirection::OUTPUT);

	autoConnectInputPin(editorState, flowInPin);
	autoConnectOutputPin(editorState, flowOutPin);
	autoConnectInputPin(editorState, shapesInPin);

	return node;
}

const char* DrawShapesNode::editorGetHeaderIcon() const { return ICON_FK_CUBES; }
