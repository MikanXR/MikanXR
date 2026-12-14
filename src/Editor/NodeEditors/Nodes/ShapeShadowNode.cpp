#include "ShapeShadowNode.h"
#include "CameraComponent.h"
#include "CompositorComponent.h"
#include "IconsForkAwesome.h"
#include "IMkFrameBuffer.h"
#include "IMkGraphicsContext.h"
#include "IMkMesh.h"
#include "IMkSceneRenderable.h"
#include "IMkShader.h"
#include "IMkShaderCache.h"
#include "IMkState.h"
#include "IMkStaticMeshInstance.h"
#include "IMkTexture.h"
#include "IMkTriangulatedMesh.h"
#include "IMkVertexDefinition.h"
#include "LightEnvironmentComponent.h"
#include "MathTypeConversion.h"
#include "MikanCoreTypes.h"
#include "MkGuiDrawUtils.h"
#include "MkGuiStyleManager.h"
#include "MkMaterial.h"
#include "MkMaterialInstance.h"
#include "MkScopedObjectBinding.h"
#include "MkStateModifiers.h"
#include "MkStateStack.h"
#include "NodeEditorState.h"
#include "RGBSpotLightComponent.h"
#include "RGBSpotLightSystem.h"
#include "SceneComponent.h"
#include "ShapeComponent.h"
#include "ShapeUtils.h"
#include "StageComponent.h"
#include "TextureSourceComponent.h"

#include "Graphs/CompositorNodeGraph.h"
#include "Graphs/NodeEvaluator.h"
#include "Graphs/ShapeNodeGraph.h"

#include "Pins/ArrayPin.h"
#include "Pins/FlowPin.h"
#include "Pins/TexturePin.h"

#include "Properties/GraphShapeProperty.h"

#include "imgui.h"
#include "MkCanvasScopedNode.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <cstring>
#include <limits>

namespace ShapeShadowNodeLocal
{
// The vertex attribute a mesh's own layout puts at the location, null with none there
const IMkVertexAttribute* findAttributeAtLocation(IMkVertexDefinitionConstPtr vertexDefinition, int location)
{
	for (const IMkVertexAttributeConstPtr& attribute : vertexDefinition->getAttributes())
	{
		if (attribute->getLocation() == location)
			return attribute.get();
	}
	return nullptr;
}

// The vertex layout of the mesh a renderable draws, null when it is not a static mesh with a material
IMkVertexDefinitionConstPtr getRenderableVertexDefinition(const IMkSceneRenderableConstPtr& renderable,
														  IMkMeshConstPtr& outMesh)
{
	auto staticMeshInstance= std::dynamic_pointer_cast<const IMkStaticMeshInstance>(renderable);
	outMesh= staticMeshInstance ? staticMeshInstance->getMesh() : IMkMeshConstPtr();
	MkMaterialInstancePtr materialInstance= outMesh ? outMesh->getMaterialInstance() : MkMaterialInstancePtr();
	MkMaterialConstPtr material= materialInstance ? materialInstance->getMaterial() : MkMaterialConstPtr();
	return material ? material->getProgram()->getVertexDefinition() : IMkVertexDefinitionConstPtr();
}

// Whether the caster shaders can draw the mesh through its own vertex array: a vec3 position at location 0, and for
// the cutout a vec2 texture coordinate at location 1
bool hasCasterPosition(IMkVertexDefinitionConstPtr vertexDefinition)
{
	const IMkVertexAttribute* position= findAttributeAtLocation(vertexDefinition, 0);
	return position && position->getSemantic() == eVertexSemantic::position
		   && position->getDataType() == eVertexDataType::datatype_vec3;
}

bool hasCasterTexCoord(IMkVertexDefinitionConstPtr vertexDefinition)
{
	const IMkVertexAttribute* texCoord= findAttributeAtLocation(vertexDefinition, 1);
	return texCoord && texCoord->getSemantic() == eVertexSemantic::texCoord
		   && texCoord->getDataType() == eVertexDataType::datatype_vec2;
}

// Grows a world box by every vertex of a renderable's mesh
void accumulateWorldBounds(const IMkSceneRenderableConstPtr& renderable, glm::vec3& inOutMin, glm::vec3& inOutMax)
{
	IMkMeshConstPtr mesh;
	IMkVertexDefinitionConstPtr vertexDefinition= getRenderableVertexDefinition(renderable, mesh);
	if (!vertexDefinition || !hasCasterPosition(vertexDefinition) || !mesh->getVertexData())
		return;

	const IMkVertexAttribute* position= findAttributeAtLocation(vertexDefinition, 0);
	const size_t stride= vertexDefinition->getVertexSize();
	const uint8_t* vertexData= mesh->getVertexData();
	const glm::mat4 modelMatrix= renderable->getModelMatrix();
	for (uint32_t vertexIndex= 0; vertexIndex < mesh->getVertexCount(); ++vertexIndex)
	{
		glm::vec3 local;
		std::memcpy(&local, vertexData + vertexIndex * stride + position->getOffset(), sizeof(glm::vec3));
		const glm::vec3 world(modelMatrix * glm::vec4(local, 1.f));
		inOutMin= glm::min(inOutMin, world);
		inOutMax= glm::max(inOutMax, world);
	}
}

// The picture a shape draws, when the shape has a cutoff and draws one texture source
IMkTexturePtr findCutoutTexture(const ShapeComponentPtr& shape, float& outAlphaCutoff)
{
	if (!shape->getShapeAlphaCutoff(outAlphaCutoff))
		return IMkTexturePtr();

	TextureSourceComponentPtr textureSource= shape->getShapeTextureSource();
	return textureSource
			   ? textureSource->getClientColorSourceTexture(INVALID_MIKAN_ID, eTextureSourceColorType::colorRGBA)
			   : IMkTexturePtr();
}
} // namespace ShapeShadowNodeLocal

using namespace ShapeShadowNodeLocal;

// -- ShapeShadowNodeConfig -----
configuru::Config ShapeShadowNodeConfig::writeToJSON()
{
	configuru::Config pt= NodeConfig::writeToJSON();

	pt["shadow_strength"]= shadowStrength;

	return pt;
}

void ShapeShadowNodeConfig::readFromJSON(const configuru::Config& pt)
{
	NodeConfig::readFromJSON(pt);

	shadowStrength= std::clamp(pt.get_or<float>("shadow_strength", 0.65f), 0.f, 1.f);
}

// -- ShapeShadowNode -----
ShapeShadowNode::ShapeShadowNode()
	: Node()
{
	// Created without resources: the working buffer's size comes from the camera at evaluation
	m_sceneDepthFrameBuffer= createMkFrameBuffer("ShapeShadow Scene Depth");
	m_sceneDepthFrameBuffer->setFrameBufferType(IMkFrameBuffer::eFrameBufferType::DEPTH_STENCIL);

	m_shadowFactorFrameBuffer= createMkFrameBuffer("ShapeShadow Factor");
	m_shadowFactorFrameBuffer->setFrameBufferType(IMkFrameBuffer::eFrameBufferType::COLOR);
	m_shadowFactorFrameBuffer->setColorFormat(IMkFrameBuffer::eColorFormat::RGBA16);
	m_shadowFactorFrameBuffer->setClearColor(glm::vec4(1.f, 1.f, 1.f, 1.f));

	// The maps are made as lights first cast, so a graph where nothing casts holds none
}

ShapeShadowNode::~ShapeShadowNode()
{
	m_sceneDepthFrameBuffer= nullptr;
	m_shadowFactorFrameBuffer= nullptr;
	m_shadowMapFrameBuffers.clear();
	m_casterDepthMaterialInstance= nullptr;
	m_casterCutoutMaterialInstance= nullptr;
	m_lookupMaterialInstance= nullptr;

	m_shapesPin= nullptr;
	m_outTexturePin= nullptr;

	ShapeShadowNode::setOwnerGraph(NodeGraphPtr());
}

bool ShapeShadowNode::loadFromConfig(NodeConfigConstPtr nodeConfig)
{
	if (Node::loadFromConfig(nodeConfig))
	{
		auto config= std::static_pointer_cast<const ShapeShadowNodeConfig>(nodeConfig);

		m_shadowStrength= config->shadowStrength;

		return true;
	}

	return false;
}

void ShapeShadowNode::saveToConfig(NodeConfigPtr nodeConfig) const
{
	auto config= std::static_pointer_cast<ShapeShadowNodeConfig>(nodeConfig);

	config->shadowStrength= m_shadowStrength;

	Node::saveToConfig(nodeConfig);
}

void ShapeShadowNode::setOwnerGraph(NodeGraphPtr newOwnerGraph)
{
	if (newOwnerGraph != m_ownerGraph)
	{
		if (m_ownerGraph)
		{
			m_ownerGraph->OnGraphLoaded-= MakeDelegate(this, &ShapeShadowNode::onGraphLoaded);
			m_ownerGraph= nullptr;
		}

		if (newOwnerGraph)
		{
			newOwnerGraph->OnGraphLoaded+= MakeDelegate(this, &ShapeShadowNode::onGraphLoaded);
			m_ownerGraph= newOwnerGraph;
		}
	}
}

void ShapeShadowNode::onGraphLoaded(bool success)
{
	if (!success)
		return;

	ArrayPinPtr shapesInPin= getFirstPinOfType<ArrayPin>(eNodePinDirection::INPUT);
	if (shapesInPin && shapesInPin->getElementClassName() == GraphShapeProperty::k_propertyClassName)
	{
		setShapesPin(shapesInPin);
	}

	setOutputTexturePin(getFirstPinOfType<TexturePin>(eNodePinDirection::OUTPUT));
}

void ShapeShadowNode::onLinkConnected(NodeLinkPtr link, NodePinPtr pin)
{
	if (pin == m_shapesPin)
	{
		m_shapesPin->copyValueFromSourcePin();
	}
}

void ShapeShadowNode::onLinkDisconnected(NodeLinkPtr link, NodePinPtr pin)
{
	if (pin == m_shapesPin)
	{
		m_shapesPin->clearArray();
	}
}

bool ShapeShadowNode::ensureFactorResources(NodeEvaluator& evaluator, int width, int height)
{
	if (!m_casterDepthMaterialInstance || !m_casterCutoutMaterialInstance || !m_lookupMaterialInstance)
	{
		IMkShaderCache* shaderCache= evaluator.getCurrentGraphicsContext()->getShaderCache();
		MkMaterialConstPtr casterDepth= shaderCache->getMaterialByName(INTERNAL_MATERIAL_P_SHADOW_CASTER_DEPTH);
		MkMaterialConstPtr casterCutout= shaderCache->getMaterialByName(INTERNAL_MATERIAL_PT_SHADOW_CASTER_CUTOUT);
		MkMaterialConstPtr lookup= shaderCache->getMaterialByName(INTERNAL_MATERIAL_PT_SHADOW_LOOKUP);
		if (!casterDepth || !casterCutout || !lookup)
		{
			evaluator.addError(
				NodeEvaluationError(eNodeEvaluationErrorCode::evaluationError, "Missing shape shadow materials", this));
			return false;
		}

		m_casterDepthMaterialInstance= createMkMaterialInstance(casterDepth);
		m_casterCutoutMaterialInstance= createMkMaterialInstance(casterCutout);
		m_lookupMaterialInstance= createMkMaterialInstance(lookup);
	}

	// With no frame size, the factor keeps the size it has, or takes one texel the layer stretches
	if (width > 0 && height > 0)
	{
		// setSize is a no-op at the same size and invalidates otherwise
		m_shadowFactorFrameBuffer->setSize(width, height);
	}
	else if (!m_shadowFactorFrameBuffer->isValid())
	{
		m_shadowFactorFrameBuffer->setSize(1, 1);
	}

	if (!m_shadowFactorFrameBuffer->isValid() && !m_shadowFactorFrameBuffer->createResources())
	{
		evaluator.addError(NodeEvaluationError(eNodeEvaluationErrorCode::evaluationError,
											   "Unable to create shape shadow frame buffer", this));
		return false;
	}

	return true;
}

bool ShapeShadowNode::ensureCastingResources(NodeEvaluator& evaluator, int width, int height, size_t lightCount)
{
	while (m_shadowMapFrameBuffers.size() < lightCount)
	{
		IMkFrameBufferPtr shadowMap= createMkFrameBuffer("ShapeShadow Map");
		shadowMap->setFrameBufferType(IMkFrameBuffer::eFrameBufferType::DEPTH);
		shadowMap->setSize(k_shadowMapSize, k_shadowMapSize);
		m_shadowMapFrameBuffers.push_back(shadowMap);
	}

	m_sceneDepthFrameBuffer->setSize(width, height);
	std::vector<IMkFrameBufferPtr> frameBuffers= {m_sceneDepthFrameBuffer};
	frameBuffers.insert(frameBuffers.end(), m_shadowMapFrameBuffers.begin(),
						m_shadowMapFrameBuffers.begin() + (std::ptrdiff_t)lightCount);
	for (IMkFrameBufferPtr frameBuffer : frameBuffers)
	{
		if (!frameBuffer->isValid() && !frameBuffer->createResources())
		{
			evaluator.addError(NodeEvaluationError(eNodeEvaluationErrorCode::evaluationError,
												   "Unable to create shape shadow frame buffer", this));
			return false;
		}
	}

	return true;
}

void ShapeShadowNode::gatherCasters(std::vector<CasterMesh>& outCasters) const
{
	outCasters.clear();
	if (!m_shapesPin)
		return;

	std::vector<IMkSceneRenderableConstPtr> renderables;
	for (const GraphPropertyPtr& property : m_shapesPin->getArray())
	{
		auto shapeProperty= std::dynamic_pointer_cast<GraphShapeProperty>(property);
		ShapeComponentPtr shape= shapeProperty ? shapeProperty->getShapeComponent() : ShapeComponentPtr();
		if (!shape || !shape->getShapeComponentDefinition()->getCastsShadow())
			continue;

		ShapeUtils::gatherShapeRenderables(shape, renderables);
		if (renderables.empty())
			continue;

		float alphaCutoff= 0.f;
		IMkTexturePtr cutoutTexture= findCutoutTexture(shape, alphaCutoff);
		for (const IMkSceneRenderableConstPtr& renderable : renderables)
		{
			CasterMesh caster;
			caster.renderable= renderable;
			caster.cutoutTexture= cutoutTexture;
			caster.alphaCutoff= alphaCutoff;
			outCasters.push_back(caster);
		}
	}
}

void ShapeShadowNode::gatherLights(const glm::vec3& casterBoundsMin, const glm::vec3& casterBoundsMax,
								   std::vector<ShadowLight>& outLights)
{
	outLights.clear();
	m_lastLightSource= eShapeShadowLightSource::none;

	auto compositorGraph= std::static_pointer_cast<CompositorNodeGraph>(getOwnerGraph());
	CompositorComponentPtr compositor= compositorGraph->getBoundCompositorComponent();
	SceneComponentPtr scene= compositor ? compositor->getOwnerSceneComponent() : SceneComponentPtr();
	if (!scene)
		return;

	// The spot lights of the scene's stage that are lit now, brightest first
	std::vector<RGBSpotLightComponentPtr> stageLights;
	if (RGBSpotLightSystemPtr lightSystem= getObjectSystemOfType<RGBSpotLightSystem>())
	{
		lightSystem->getEnabledStageLights(scene->getParentStageId(), stageLights);
	}

	// Each lit light's map first, so a light with no map takes no share and the rest renormalise
	std::vector<float> brightness;
	std::vector<ShadowLight> candidates;
	for (const RGBSpotLightComponentPtr& light : stageLights)
	{
		RGBSpotLightDefinitionPtr definition= light->getRGBSpotLightDefinition();
		const std::array<uint8_t, 3> rgb= light->getColorBytes();
		float lightBrightness=
			ShapeShadowMath::computeSpotLightBrightness(rgb[0], rgb[1], rgb[2], definition->getMaxWattage());

		const glm::mat4 lightTransform= light->getWorldTransform();
		ShadowLight candidate;
		candidate.positionOrDirection= glm::vec4(glm::vec3(lightTransform[3]), 1.f);
		if (lightBrightness > 0.f
			&& !ShapeShadowMath::computeSpotLightFrustum(lightTransform, definition->getConeAngleDegrees(),
														 definition->getConeRangeMeters(), casterBoundsMin,
														 casterBoundsMax, candidate.frustum))
		{
			lightBrightness= 0.f;
		}

		brightness.push_back(lightBrightness);
		candidates.push_back(candidate);
	}

	std::vector<size_t> chosenIndices;
	std::vector<float> shares;
	ShapeShadowMath::selectShadowLights(brightness, chosenIndices, shares);
	for (size_t chosen= 0; chosen < chosenIndices.size(); ++chosen)
	{
		ShadowLight shadowLight= candidates[chosenIndices[chosen]];
		shadowLight.share= shares[chosen];
		outLights.push_back(shadowLight);
	}

	if (!outLights.empty())
	{
		m_lastLightSource= eShapeShadowLightSource::spotLights;
		return;
	}

	// With no spot light casting, the lighting estimate's dominant direction when it has one
	LightEnvironmentComponentPtr probe= scene->getLightEnvironment();
	LightEnvironmentDefinitionPtr probeDefinition= probe ? probe->getLightEnvironmentDefinition() : nullptr;
	if (!probeDefinition || !probeDefinition->hasCapturedLighting()
		|| !ShapeShadowMath::isEstimateDirectionMeaningful(probeDefinition->getDirectionality()))
		return;

	// The estimate is in the stage's space, so the direction turns with the stage
	StageComponentConstPtr ownerStage= probe->getOwnerStageComponent();
	const glm::mat3 stageToWorld(ownerStage ? ownerStage->getWorldTransform() : glm::mat4(1.f));
	const glm::vec3 towardLight= stageToWorld * MikanVector3f_to_glm_vec3(probeDefinition->getKeyLightDirection());
	if (glm::length(towardLight) < 1e-6f)
		return;

	ShadowLight shadowLight;
	if (ShapeShadowMath::computeDirectionalFrustum(-towardLight, casterBoundsMin, casterBoundsMax, shadowLight.frustum))
	{
		shadowLight.positionOrDirection= glm::vec4(glm::normalize(towardLight), 0.f);
		shadowLight.share= 1.f;
		outLights.push_back(shadowLight);
		m_lastLightSource= eShapeShadowLightSource::lightingEstimate;
	}
}

void ShapeShadowNode::renderShadowMap(NodeEvaluator& evaluator, IMkFrameBufferPtr shadowMap, const ShadowLight& light,
									  const std::vector<CasterMesh>& casters)
{
	IMkGraphicsContext* graphicsContext= evaluator.getCurrentGraphicsContext();
	// Binding clears the map to the far plane
	MkScopedObjectBinding frameBufferBinding(graphicsContext->getMkStateStack().getCurrentState(),
											 "Shape Shadow Map Scope", shadowMap);
	if (!frameBufferBinding)
		return;

	// Depth only, and no culling, since a surface is seen from both sides
	IMkState* mkState= frameBufferBinding.getMkState();
	mkState->enableFlag(eMkStateFlagType::depthTest);
	mkState->disableFlag(eMkStateFlagType::blend);
	mkState->disableFlag(eMkStateFlagType::stencilTest);
	mkState->disableFlag(eMkStateFlagType::cullFace);
	mkStateSetDepthMask(mkState, true);
	mkStateSetColorMask(mkState, glm::bvec4(false));

	const glm::mat4 lightViewProjection= light.frustum.projection * light.frustum.view;
	for (const CasterMesh& caster : casters)
	{
		IMkMeshConstPtr mesh;
		IMkVertexDefinitionConstPtr vertexDefinition= getRenderableVertexDefinition(caster.renderable, mesh);
		if (!vertexDefinition || !hasCasterPosition(vertexDefinition))
			continue;

		const bool bCutout= caster.cutoutTexture && hasCasterTexCoord(vertexDefinition);
		MkMaterialInstancePtr materialInstance=
			bCutout ? m_casterCutoutMaterialInstance : m_casterDepthMaterialInstance;
		MkMaterialConstPtr material= materialInstance->getMaterial();
		if (auto materialBinding= material->bindMaterial())
		{
			materialInstance->setMat4BySemantic(eUniformSemantic::modelViewProjectionMatrix,
												lightViewProjection * caster.renderable->getModelMatrix());
			if (bCutout)
			{
				materialInstance->setTextureBySemantic(eUniformSemantic::rgbaTexture, caster.cutoutTexture);
				materialInstance->setFloatBySemantic(eUniformSemantic::alphaCutoff, caster.alphaCutoff);
			}

			if (auto materialInstanceBinding= materialInstance->bindMaterialInstance(materialBinding))
			{
				mesh->drawElements();
			}
		}
	}
}

bool ShapeShadowNode::renderShadowFactor(NodeEvaluator& evaluator, const std::vector<ShadowLight>& lights,
										 const glm::mat4& inverseViewProjection)
{
	IMkGraphicsContext* graphicsContext= evaluator.getCurrentGraphicsContext();
	// Binding clears the factor to 1
	MkScopedObjectBinding frameBufferBinding(graphicsContext->getMkStateStack().getCurrentState(),
											 "Shape Shadow Factor Scope", m_shadowFactorFrameBuffer);
	if (!frameBufferBinding)
		return false;

	// Each light's pass subtracts its part, strength times share times occlusion, so the factor is
	// 1 - strength * sum(share * occluded) and a point every light shadows takes exactly 1 - strength
	IMkState* mkState= frameBufferBinding.getMkState();
	mkState->disableFlag(eMkStateFlagType::depthTest);
	mkState->disableFlag(eMkStateFlagType::stencilTest);
	mkState->enableFlag(eMkStateFlagType::blend);
	mkStateSetBlendFunc(mkState, eMkBlendFunction::ONE, eMkBlendFunction::ONE);
	mkStateSetBlendEquation(mkState, eMkBlendEquation::REVERSE_SUBTRACT);

	auto compositorGraph= std::static_pointer_cast<CompositorNodeGraph>(getOwnerGraph());
	MkMaterialConstPtr material= m_lookupMaterialInstance->getMaterial();
	for (size_t lightIndex= 0; lightIndex < lights.size(); ++lightIndex)
	{
		const ShadowLight& light= lights[lightIndex];
		if (auto materialBinding= material->bindMaterial())
		{
			m_lookupMaterialInstance->setTextureByUniformName("sceneDepthTexture",
															  m_sceneDepthFrameBuffer->getDepthTexture());
			m_lookupMaterialInstance->setTextureByUniformName("shadowMapTexture",
															  m_shadowMapFrameBuffers[lightIndex]->getDepthTexture());
			m_lookupMaterialInstance->setMat4ByUniformName("inverseViewProjection", inverseViewProjection);
			m_lookupMaterialInstance->setMat4ByUniformName("lightView", light.frustum.view);
			m_lookupMaterialInstance->setMat4ByUniformName("lightProjection", light.frustum.projection);
			m_lookupMaterialInstance->setVec2ByUniformName("lightDepthRange",
														   glm::vec2(light.frustum.zNear, light.frustum.zFar));
			m_lookupMaterialInstance->setFloatByUniformName("lightIsOrthographic",
															light.frustum.bOrthographic ? 1.f : 0.f);
			m_lookupMaterialInstance->setVec4ByUniformName("lightPositionOrDirection", light.positionOrDirection);
			m_lookupMaterialInstance->setFloatByUniformName("shadowWeight", m_shadowStrength * light.share);

			if (auto materialInstanceBinding= m_lookupMaterialInstance->bindMaterialInstance(materialBinding))
			{
				compositorGraph->getLayerMesh()->drawElements();
			}
		}
	}

	return true;
}

bool ShapeShadowNode::clearShadowFactor(NodeEvaluator& evaluator)
{
	// Binding clears the factor to 1, which is the whole answer with nothing to cast
	IMkGraphicsContext* graphicsContext= evaluator.getCurrentGraphicsContext();
	MkScopedObjectBinding frameBufferBinding(graphicsContext->getMkStateStack().getCurrentState(),
											 "Shape Shadow Factor Scope", m_shadowFactorFrameBuffer);
	return (bool)frameBufferBinding;
}

bool ShapeShadowNode::outputUnshadowed(NodeEvaluator& evaluator, int width, int height)
{
	m_lastLightCount= 0;
	if (!ensureFactorResources(evaluator, width, height) || !clearShadowFactor(evaluator))
	{
		m_outTexturePin->setValue(IMkTexturePtr());
		return false;
	}

	m_outTexturePin->setValue(m_shadowFactorFrameBuffer->getColorTexture());
	return true;
}

bool ShapeShadowNode::evaluateNode(NodeEvaluator& evaluator)
{
	if (!evaluateInputs(evaluator))
		return false;

	std::vector<CasterMesh> casters;
	gatherCasters(casters);
	m_lastCasterCount= (int)casters.size();

	// Nothing to cast, or no camera to rebuild the receivers with, is an unshadowed frame rather than an error, so
	// the layers and the surface pass after the node still draw
	auto compositorGraph= std::static_pointer_cast<CompositorNodeGraph>(getOwnerGraph());
	CameraComponentPtr cameraComponent= compositorGraph->getBoundCameraComponent();
	int frameWidth= 0;
	int frameHeight= 0;
	const bool bHasFrameSize= cameraComponent && cameraComponent->getAperturePixelDimensions(frameWidth, frameHeight);

	// The view projection the working buffer's depth was written through: the flipped aperture projection the shapes
	// draw with, which the stencil and client depth writes line up with
	glm::mat4 viewProjection;
	const bool bHasPose= bHasFrameSize && cameraComponent->getApertureViewProjectionMatrix(viewProjection, true);
	if (!bHasPose)
	{
		m_lastLightSource= eShapeShadowLightSource::noCamera;
		return outputUnshadowed(evaluator, frameWidth, frameHeight);
	}
	if (casters.empty())
	{
		m_lastLightSource= eShapeShadowLightSource::none;
		return outputUnshadowed(evaluator, frameWidth, frameHeight);
	}

	glm::vec3 casterBoundsMin(std::numeric_limits<float>::max());
	glm::vec3 casterBoundsMax(-std::numeric_limits<float>::max());
	for (const CasterMesh& caster : casters)
	{
		accumulateWorldBounds(caster.renderable, casterBoundsMin, casterBoundsMax);
	}

	std::vector<ShadowLight> lights;
	gatherLights(casterBoundsMin, casterBoundsMax, lights);
	if (lights.empty())
	{
		return outputUnshadowed(evaluator, frameWidth, frameHeight);
	}
	m_lastLightCount= (int)lights.size();

	if (!ensureFactorResources(evaluator, frameWidth, frameHeight)
		|| !ensureCastingResources(evaluator, frameWidth, frameHeight, lights.size()))
	{
		m_outTexturePin->setValue(IMkTexturePtr());
		return false;
	}

	// Copied first, while the working buffer is still the bound one
	if (!m_sceneDepthFrameBuffer->copyDepthFromBoundFrameBuffer(0, 0, 1.f))
	{
		evaluator.addError(NodeEvaluationError(eNodeEvaluationErrorCode::evaluationError,
											   "Unable to copy the working buffer's depth", this));
		m_outTexturePin->setValue(IMkTexturePtr());
		return false;
	}

	for (size_t lightIndex= 0; lightIndex < lights.size(); ++lightIndex)
	{
		renderShadowMap(evaluator, m_shadowMapFrameBuffers[lightIndex], lights[lightIndex], casters);
	}

	if (!renderShadowFactor(evaluator, lights, glm::inverse(viewProjection)))
	{
		evaluator.addError(
			NodeEvaluationError(eNodeEvaluationErrorCode::evaluationError, "Unable to bind the shadow factor", this));
		m_outTexturePin->setValue(IMkTexturePtr());
		return false;
	}

	// Set every evaluation: a resize recreates the texture object
	m_outTexturePin->setValue(m_shadowFactorFrameBuffer->getColorTexture());
	return true;
}

FlowPinPtr ShapeShadowNode::getOutputFlowPin() const { return getFirstPinOfType<FlowPin>(eNodePinDirection::OUTPUT); }

void ShapeShadowNode::editorRenderNode(const NodeEditorState& editorState)
{
	MkCanvasScopedNode scopedNode(m_id, editorGetHeaderColor());

	editorRenderTitle(scopedNode);

	ImGui::Dummy(ImVec2(1.0f, 0.5f));

	editorRenderInputPins(editorState);

	ImGui::Dummy(ImVec2(1.0f, 0.5f));
	MkGui::drawImage(m_shadowFactorFrameBuffer ? m_shadowFactorFrameBuffer->getColorTexture() : IMkTexturePtr(), 100.f,
					 100.f);
	ImGui::SameLine();

	editorRenderOutputPins(editorState);

	ImGui::Dummy(ImVec2(1.0f, 0.5f));
}

void ShapeShadowNode::editorRenderPropertySheet(const NodeEditorState& editorState)
{
	if (MkGui::drawPropertySheetHeader(editorState.styleManager->getStyle("node_editor_panel_header"),
									   locText("nodes.shapeShadowHeader")))
	{
		MkGuiStyleConstPtr propertyStyle= editorState.styleManager->getStyle("node_editor_property_value");

		MkGui::drawFloatSliderProperty(propertyStyle, "ShapeShadowNodeStrength", locText("nodes.shadowStrength"),
									   m_shadowStrength, 0.f, 1.f, 0.f, 1.f);

		switch (m_lastLightSource)
		{
		case eShapeShadowLightSource::spotLights:
			ImGui::TextWrapped(
				"%s", locFormat("nodes.shapeShadowSpotLightsFmt", m_lastCasterCount, m_lastLightCount).c_str());
			break;
		case eShapeShadowLightSource::lightingEstimate:
			ImGui::TextWrapped("%s", locFormat("nodes.shapeShadowEstimateFmt", m_lastCasterCount).c_str());
			break;
		case eShapeShadowLightSource::noCamera:
			ImGui::TextWrapped("%s", locText("nodes.shapeShadowNoCamera"));
			break;
		case eShapeShadowLightSource::none:
			ImGui::TextWrapped(
				"%s", locText(m_lastCasterCount > 0 ? "nodes.shapeShadowNoLight" : "nodes.shapeShadowNoCasters"));
			break;
		}
	}
}

const char* ShapeShadowNode::editorGetHeaderIcon() const { return ICON_FK_ADJUST; }

// -- ShapeShadowNodeFactory -----
NodePtr ShapeShadowNodeFactory::createNode(const NodeEditorState& editorState) const
{
	auto node= std::static_pointer_cast<ShapeShadowNode>(NodeFactory::createNode(editorState));

	FlowPinPtr flowInPin= node->addPin<FlowPin>("flowIn", eNodePinDirection::INPUT);

	ArrayPinPtr shapesInPin= node->addPin<ArrayPin>("shapes", eNodePinDirection::INPUT);
	shapesInPin->setElementClassName(GraphShapeProperty::k_propertyClassName);
	shapesInPin->setHasDefaultValue(true); // unconnected == no casters
	node->setShapesPin(shapesInPin);

	FlowPinPtr flowOutPin= node->addPin<FlowPin>("flowOut", eNodePinDirection::OUTPUT);

	TexturePinPtr outputPin= node->addPin<TexturePin>("texture", eNodePinDirection::OUTPUT);
	outputPin->editorSetShowPinName(false);
	node->setOutputTexturePin(outputPin);

	autoConnectInputPin(editorState, flowInPin);
	autoConnectOutputPin(editorState, flowOutPin);
	autoConnectInputPin(editorState, shapesInPin);

	return node;
}
