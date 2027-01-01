// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "DrawShapesNode.h"
#include "IconsForkAwesome.h"
#include "CameraComponent.h"
#include "CompositorConstants.h"
#include "IMkFrameBuffer.h"
#include "IMkGraphicsContext.h"
#include "IMkSceneRenderable.h"
#include "IMkShaderCache.h"
#include "IMkStaticMeshInstance.h"
#include "IMkTexture.h"
#include "IMkMesh.h"
#include "LocText.h"
#include "Logger.h"
#include "MkMaterial.h"
#include "MkMaterialInstance.h"
#include "MkScopedObjectBinding.h"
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
#include "Pins/TexturePin.h"

#include "Properties/GraphShapeProperty.h"

#include "imgui.h"

#include <glm/glm.hpp>

// Semantic for MVP in material uniforms
#include "IMkShader.h"

namespace DrawShapesNodeLocal
{
const std::string g_drawShapesTargetStrings[(int)eDrawShapesTarget::COUNT]= {"workingBuffer", "layer"};

const std::string k_colorTexturePinName= "texture";
const std::string k_depthTexturePinName= "depthTexture";

// The cutoff the linear depth takes for a shape with none of its own: the smallest step of an 8-bit alpha, so only a
// fully transparent pixel of the shape's picture holds no depth
const float k_defaultLayerAlphaCutoff= 1.f / 255.f;

TexturePinPtr findOutputTexturePin(const std::vector<NodePinPtr>& outputPins, const std::string& pinName)
{
	for (const NodePinPtr& pin : outputPins)
	{
		TexturePinPtr texturePin= std::dynamic_pointer_cast<TexturePin>(pin);
		if (texturePin && texturePin->getName() == pinName)
			return texturePin;
	}
	return TexturePinPtr();
}
} // namespace DrawShapesNodeLocal

using namespace DrawShapesNodeLocal;

const std::string* k_drawShapesTargetStrings= g_drawShapesTargetStrings;

// -- DrawShapesNodeConfig -----
configuru::Config DrawShapesNodeConfig::writeToJSON()
{
	configuru::Config pt= NodeConfig::writeToJSON();

	pt["target"]= k_drawShapesTargetStrings[(int)target];
	pt["blend_mode"]= k_compositorBlendModeStrings[(int)blendMode];
	pt["depth_test"]= bDepthTest;
	pt["depth_write"]= bDepthWrite;

	return pt;
}

void DrawShapesNodeConfig::readFromJSON(const configuru::Config& pt)
{
	NodeConfig::readFromJSON(pt);

	const std::string targetString=
		pt.get_or<std::string>("target", k_drawShapesTargetStrings[(int)eDrawShapesTarget::workingBuffer]);
	target= StringUtils::FindEnumValue<eDrawShapesTarget>(targetString, k_drawShapesTargetStrings);
	if (target == eDrawShapesTarget::INVALID)
	{
		target= eDrawShapesTarget::workingBuffer;
	}

	const std::string blendModeString=
		pt.get_or<std::string>("blend_mode", k_compositorBlendModeStrings[(int)eCompositorBlendMode::blendNormal]);
	blendMode= resolveCompositorBlendMode(blendModeString, eCompositorBlendMode::blendNormal);

	bDepthTest= pt.get_or<bool>("depth_test", false);
	bDepthWrite= pt.get_or<bool>("depth_write", true);
}

// -- DrawShapesNode -----
DrawShapesNode::DrawShapesNode()
	: Node()
{
	// Created without resources: the working buffer's size comes from the camera at evaluation.
	// The color type's depth renderbuffer has the working buffer's depth format, so the working buffer's depth copies
	// into it. Half float keeps the shapes' linear color unquantized until the layer draws it.
	m_layerColorFrameBuffer= createMkFrameBuffer("DrawShapes Layer Color");
	m_layerColorFrameBuffer->setFrameBufferType(IMkFrameBuffer::eFrameBufferType::COLOR);
	m_layerColorFrameBuffer->setColorFormat(IMkFrameBuffer::eColorFormat::RGBA16F);
	m_layerColorFrameBuffer->setClearColor(glm::vec4(0.f, 0.f, 0.f, 0.f));

	// Binding clears the linear depth to the far plane, which reads as nothing drawn
	m_layerDepthFrameBuffer= createMkFrameBuffer("DrawShapes Layer Depth");
	m_layerDepthFrameBuffer->setFrameBufferType(IMkFrameBuffer::eFrameBufferType::COLOR_AND_DEPTH);
	m_layerDepthFrameBuffer->setClearColor(glm::vec4(1.f, 1.f, 1.f, 1.f));
}

DrawShapesNode::~DrawShapesNode()
{
	m_layerColorFrameBuffer= nullptr;
	m_layerDepthFrameBuffer= nullptr;
	m_linearDepthMaterialInstance= nullptr;
	m_linearDepthCutoutMaterialInstance= nullptr;

	m_shapesPin= nullptr;
	m_outColorTexturePin= nullptr;
	m_outDepthTexturePin= nullptr;

	DrawShapesNode::setOwnerGraph(NodeGraphPtr());
}

bool DrawShapesNode::loadFromConfig(NodeConfigConstPtr nodeConfig)
{
	if (Node::loadFromConfig(nodeConfig))
	{
		auto config= std::static_pointer_cast<const DrawShapesNodeConfig>(nodeConfig);

		m_target= config->target;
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

	config->target= m_target;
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

void DrawShapesNode::bindLayerOutputPins()
{
	m_outColorTexturePin= findOutputTexturePin(m_pinsOut, k_colorTexturePinName);
	if (!m_outColorTexturePin)
	{
		m_outColorTexturePin= addPin<TexturePin>(k_colorTexturePinName, eNodePinDirection::OUTPUT);
	}

	m_outDepthTexturePin= findOutputTexturePin(m_pinsOut, k_depthTexturePinName);
	if (!m_outDepthTexturePin)
	{
		m_outDepthTexturePin= addPin<TexturePin>(k_depthTexturePinName, eNodePinDirection::OUTPUT);
	}
}

void DrawShapesNode::setLayerOutputs(IMkTexturePtr colorTexture, IMkTexturePtr depthTexture)
{
	if (m_outColorTexturePin)
		m_outColorTexturePin->setValue(colorTexture);
	if (m_outDepthTexturePin)
		m_outDepthTexturePin->setValue(depthTexture);
}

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

	// A graph saved before the layer target existed has no layer pins, and gains them here
	bindLayerOutputPins();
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

void DrawShapesNode::applyDepthState(IMkState* mkState) const
{
	// Depth test, and whether a shape that passes it writes its depth. GL writes depth only while the
	// test is on, so the write switch has no effect with the test off.
	if (m_bDepthTest)
		mkState->enableFlag(eMkStateFlagType::depthTest);
	else
		mkState->disableFlag(eMkStateFlagType::depthTest);
	mkStateSetDepthMask(mkState, m_bDepthWrite);
}

bool DrawShapesNode::evaluateNode(NodeEvaluator& evaluator)
{
	if (!evaluateInputs(evaluator))
	{
		setLayerOutputs(IMkTexturePtr(), IMkTexturePtr());
		return false;
	}

	auto compositorGraph= std::static_pointer_cast<CompositorNodeGraph>(getOwnerGraph());
	CameraComponentPtr cameraComponent= compositorGraph->getBoundCameraComponent();
	if (!cameraComponent)
	{
		setLayerOutputs(IMkTexturePtr(), IMkTexturePtr());
		return false;
	}

	// Flipped projection, because this draws into the compositor's working framebuffer rather than
	// to the screen. The video layers reach that buffer through a v-flipped quad, so its rows run
	// opposite to GL's default and geometry projected the usual way lands mirrored top to bottom.
	// This is the render-to-texture flip DepthMaskNode already asks for. The layer target draws at the working buffer's
	// size through the same flip, so its pixels sit where the working buffer's would, and a layer drawn through the
	// unflipped layer mesh puts each back in place.
	glm::mat4 vpMatrix;
	if (!cameraComponent->getApertureViewProjectionMatrix(vpMatrix, true))
	{
		setLayerOutputs(IMkTexturePtr(), IMkTexturePtr());
		return false;
	}

	// Gather the shapes from the array pin
	std::vector<ShapeComponentPtr> shapes;
	if (m_shapesPin)
	{
		for (auto& propPtr : m_shapesPin->getArray())
		{
			auto shapeProp= std::dynamic_pointer_cast<GraphShapeProperty>(propPtr);
			ShapeComponentPtr shape= shapeProp ? shapeProp->getShapeComponent() : ShapeComponentPtr();
			if (shape && !shape->getShapeComponentDefinition()->getIsDisabled())
				shapes.push_back(shape);
		}
	}

	if (m_target == eDrawShapesTarget::layer)
	{
		return evaluateLayer(evaluator, cameraComponent, vpMatrix, shapes);
	}

	// The layer pins carry nothing while the shapes draw into the working buffer
	setLayerOutputs(IMkTexturePtr(), IMkTexturePtr());

	if (shapes.empty())
	{
		// No shapes, but the output flow still evaluates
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

	applyDepthState(mkState);
	drawShapes(graphicsContext, shapes, vpMatrix);

	return true;
}

bool DrawShapesNode::evaluateLayer(NodeEvaluator& evaluator, CameraComponentPtr cameraComponent,
								   const glm::mat4& vpMatrix, const std::vector<ShapeComponentPtr>& shapes)
{
	int frameWidth= 0;
	int frameHeight= 0;
	glm::mat4 viewMatrix;
	glm::mat4 projectionMatrix;
	auto compositorGraph= std::static_pointer_cast<CompositorNodeGraph>(getOwnerGraph());
	if (!compositorGraph->getCompositePixelDimensions(frameWidth, frameHeight)
		|| !cameraComponent->getApertureViewMatrix(viewMatrix)
		|| !cameraComponent->getApertureProjectionMatrix(projectionMatrix, true))
	{
		// A consumer of the layer pins skips its draw on a null texture, so the reason is reported here
		evaluator.addError(
			NodeEvaluationError(eNodeEvaluationErrorCode::evaluationError, "Camera has no frame size or pose", this));
		setLayerOutputs(IMkTexturePtr(), IMkTexturePtr());
		return false;
	}

	if (!ensureLayerResources(evaluator, frameWidth, frameHeight))
	{
		setLayerOutputs(IMkTexturePtr(), IMkTexturePtr());
		return false;
	}

	// Copied first, while the working buffer is still the bound one, so a shape is cut by the depth already there
	// exactly as it is when drawn into the working buffer
	if (!m_layerColorFrameBuffer->copyDepthFromBoundFrameBuffer(0, 0, 1.f))
	{
		evaluator.addError(NodeEvaluationError(eNodeEvaluationErrorCode::evaluationError,
											   "Unable to copy the working buffer's depth", this));
		setLayerOutputs(IMkTexturePtr(), IMkTexturePtr());
		return false;
	}

	IMkGraphicsContext* graphicsContext= evaluator.getCurrentGraphicsContext();

	// The picture. Binding clears it to transparent and keeps the copied depth. With blending off a shape's pixel
	// keeps its own straight alpha, so the nearest shape of the layer wins a pixel outright.
	{
		MkScopedObjectBinding frameBufferBinding(graphicsContext->getMkStateStack().getCurrentState(),
												 "Draw Shapes Layer Color Scope", m_layerColorFrameBuffer);
		if (!frameBufferBinding)
		{
			evaluator.addError(NodeEvaluationError(eNodeEvaluationErrorCode::evaluationError,
												   "Unable to bind the shapes layer frame buffer", this));
			setLayerOutputs(IMkTexturePtr(), IMkTexturePtr());
			return false;
		}

		IMkState* mkState= frameBufferBinding.getMkState();
		mkState->disableFlag(eMkStateFlagType::blend);
		// The copy carries depth only, so the frame buffer's stencil holds nothing to test against
		mkState->disableFlag(eMkStateFlagType::stencilTest);
		applyDepthState(mkState);
		drawShapes(graphicsContext, shapes, vpMatrix);
	}

	// The linear depth between the projection's near and far planes, which the depth of field node reads. Binding
	// clears it to the far plane.
	{
		MkScopedObjectBinding frameBufferBinding(graphicsContext->getMkStateStack().getCurrentState(),
												 "Draw Shapes Layer Depth Scope", m_layerDepthFrameBuffer);
		if (!frameBufferBinding)
		{
			evaluator.addError(NodeEvaluationError(eNodeEvaluationErrorCode::evaluationError,
												   "Unable to bind the shapes layer depth frame buffer", this));
			setLayerOutputs(IMkTexturePtr(), IMkTexturePtr());
			return false;
		}

		IMkState* mkState= frameBufferBinding.getMkState();
		mkState->enableFlag(eMkStateFlagType::depthTest);
		mkState->disableFlag(eMkStateFlagType::blend);
		mkState->disableFlag(eMkStateFlagType::stencilTest);
		mkStateSetDepthMask(mkState, true);
		drawLinearDepth(shapes, viewMatrix, projectionMatrix);
	}

	// The shapes' depth in the working buffer, for the passes after the node that test against it or shadow it.
	// GL writes depth only while the test runs, so with the test off there is nothing to write.
	if (m_bDepthTest && m_bDepthWrite && !shapes.empty())
	{
		MkScopedState mkStateScope=
			graphicsContext->getMkStateStack().createScopedState("Draw Shapes Layer Depth Write");
		IMkState* mkState= mkStateScope.getStackState();
		mkState->disableFlag(eMkStateFlagType::blend);
		mkState->enableFlag(eMkStateFlagType::depthTest);
		mkStateSetDepthMask(mkState, true);
		mkStateSetColorMask(mkState, glm::bvec4(false));
		drawShapes(graphicsContext, shapes, vpMatrix);
	}

	// Set every evaluation: a resize recreates the texture objects
	setLayerOutputs(m_layerColorFrameBuffer->getColorTexture(), m_layerDepthFrameBuffer->getDepthTexture());
	return true;
}

bool DrawShapesNode::ensureLayerResources(NodeEvaluator& evaluator, int width, int height)
{
	if (!m_linearDepthMaterialInstance || !m_linearDepthCutoutMaterialInstance)
	{
		IMkShaderCache* shaderCache= evaluator.getCurrentGraphicsContext()->getShaderCache();
		MkMaterialConstPtr linearDepth= shaderCache->getMaterialByName(INTERNAL_MATERIAL_P_LINEAR_DEPTH);
		MkMaterialConstPtr linearDepthCutout= shaderCache->getMaterialByName(INTERNAL_MATERIAL_PT_LINEAR_DEPTH_CUTOUT);
		if (!linearDepth || !linearDepthCutout)
		{
			evaluator.addError(
				NodeEvaluationError(eNodeEvaluationErrorCode::evaluationError, "Missing linear depth materials", this));
			return false;
		}

		m_linearDepthMaterialInstance= createMkMaterialInstance(linearDepth);
		m_linearDepthCutoutMaterialInstance= createMkMaterialInstance(linearDepthCutout);
	}

	// setSize is a no-op at the same size and invalidates otherwise
	IMkFrameBufferPtr frameBuffers[]= {m_layerColorFrameBuffer, m_layerDepthFrameBuffer};
	for (IMkFrameBufferPtr frameBuffer : frameBuffers)
	{
		frameBuffer->setSize(width, height);
		if (!frameBuffer->isValid() && !frameBuffer->createResources())
		{
			evaluator.addError(NodeEvaluationError(eNodeEvaluationErrorCode::evaluationError,
												   "Unable to create shapes layer frame buffer", this));
			return false;
		}
	}

	return true;
}

void DrawShapesNode::drawShapes(IMkGraphicsContext* graphicsContext, const std::vector<ShapeComponentPtr>& shapes,
								const glm::mat4& vpMatrix)
{
	std::vector<IMkSceneRenderableConstPtr> renderables;
	for (const ShapeComponentPtr& shape : shapes)
	{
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
}

void DrawShapesNode::drawLinearDepth(const std::vector<ShapeComponentPtr>& shapes, const glm::mat4& viewMatrix,
									 const glm::mat4& projectionMatrix)
{
	std::vector<IMkSceneRenderableConstPtr> renderables;
	for (const ShapeComponentPtr& shape : shapes)
	{
		ShapeUtils::gatherShapeRenderables(shape, renderables);
		if (renderables.empty())
			continue;

		// A shape that draws one texture source holds no depth where that picture is transparent
		float alphaCutoff= k_defaultLayerAlphaCutoff;
		shape->getShapeAlphaCutoff(alphaCutoff);
		IMkTexturePtr cutoutTexture= ShapeUtils::getShapeTextureSourcePicture(shape);

		for (const IMkSceneRenderableConstPtr& renderable : renderables)
		{
			IMkMeshConstPtr mesh;
			IMkVertexDefinitionConstPtr vertexDefinition= ShapeUtils::getRenderableVertexDefinition(renderable, mesh);
			if (!vertexDefinition || !ShapeUtils::hasPositionAtLocation0(vertexDefinition))
				continue;

			const bool bCutout= cutoutTexture && ShapeUtils::hasTexCoordAtLocation1(vertexDefinition);
			MkMaterialInstancePtr materialInstance=
				bCutout ? m_linearDepthCutoutMaterialInstance : m_linearDepthMaterialInstance;
			MkMaterialConstPtr material= materialInstance->getMaterial();
			if (auto materialBinding= material->bindMaterial())
			{
				materialInstance->setMat4BySemantic(eUniformSemantic::modelMatrix, renderable->getModelMatrix());
				materialInstance->setMat4BySemantic(eUniformSemantic::viewMatrix, viewMatrix);
				materialInstance->setMat4BySemantic(eUniformSemantic::projectionMatrix, projectionMatrix);
				if (bCutout)
				{
					materialInstance->setTextureBySemantic(eUniformSemantic::rgbaTexture, cutoutTexture);
					materialInstance->setFloatBySemantic(eUniformSemantic::alphaCutoff, alphaCutoff);
				}

				if (auto materialInstanceBinding= materialInstance->bindMaterialInstance(materialBinding))
				{
					mesh->drawElements();
				}
			}
		}
	}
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

		// Target
		const std::string targetItems= std::string(locText("nodes.drawShapesTargetWorkingBuffer")) + '\0'
									   + locText("nodes.drawShapesTargetLayer") + '\0';
		int iTarget= (int)m_target;
		if (MkGui::drawSimpleComboBoxProperty(propertyStyle, "drawShapesNodeTarget", locText("nodes.drawShapesTarget"),
											  targetItems.c_str(), iTarget))
		{
			m_target= (eDrawShapesTarget)iTarget;
		}

		// Blend Mode, which a layer does not use: its shapes draw unblended and the graph blends the layer
		const std::string blendModeItems= std::string(locText("nodes.blendOff")) + '\0' + locText("nodes.blendNormal")
										  + '\0' + locText("nodes.blendMultiply") + '\0';
		int iBlendMode= (int)m_blendMode;
		ImGui::BeginDisabled(m_target == eDrawShapesTarget::layer);
		if (MkGui::drawSimpleComboBoxProperty(propertyStyle, "drawShapesNodeBlendMode", locText("nodes.blendMode"),
											  blendModeItems.c_str(), iBlendMode))
		{
			m_blendMode= (eCompositorBlendMode)iBlendMode;
		}
		ImGui::EndDisabled();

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

	// The layer target's picture and linear depth, empty while the shapes draw into the working buffer
	node->bindLayerOutputPins();

	autoConnectInputPin(editorState, flowInPin);
	autoConnectOutputPin(editorState, flowOutPin);
	autoConnectInputPin(editorState, shapesInPin);

	return node;
}

const char* DrawShapesNode::editorGetHeaderIcon() const { return ICON_FK_CUBES; }
