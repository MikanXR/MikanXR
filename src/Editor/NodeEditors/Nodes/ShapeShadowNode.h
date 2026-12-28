// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "ComponentFwd.h"
#include "LocText.h"
#include "MikanRendererFwd.h"
#include "Node.h"
#include "ShapeShadowMath.h"

#include <vector>

#include "glm/ext/matrix_float4x4.hpp"

class ShapeShadowNodeConfig : public NodeConfig
{
public:
	ShapeShadowNodeConfig()
		: NodeConfig()
	{
	}
	ShapeShadowNodeConfig(const std::string& nodeName)
		: NodeConfig(nodeName)
	{
	}

	virtual configuru::Config writeToJSON();
	virtual void readFromJSON(const configuru::Config& pt);

	// The darkening a point every light shadows takes, 0 none to 1 black. The default is the client shadow layer's
	// darkening as MikanStudio publishes it, so the two read alike in one composite.
	float shadowStrength= 0.65f;
};

// What the node cast its last shadow from, for the property sheet
enum class eShapeShadowLightSource : int
{
	none,
	noCamera,
	spotLights,
	lightingEstimate,
};

/// The shadow the shapes MikanXR draws cast onto everything with depth in the working buffer.
///
/// Each selected shape whose casts_shadow is on and which has a mesh is drawn depth only into a map per light, cut out
/// below its alpha cutoff when its shape graph samples one texture. The lights are the enabled spot lights of the
/// scene's stage that are not black and have a map, brightest first, or with none of those, the scene's lighting
/// estimate's dominant direction when it is directional enough. A full screen pass then rebuilds each working buffer
/// pixel's world position from its depth and looks it up in every map. The output is a linear shadow factor at the
/// working buffer's size, 1 - strength * sum(share * occluded) over the lights, so 1 where nothing is shadowed and
/// 1 - strength where every light is, for a multiply layer. With nothing to cast or no camera pose it is all ones.
class ShapeShadowNode : public Node
{
public:
	inline static const std::string k_nodeClassName= "ShapeShadowNode";
	// Each light's map is this many texels on a side
	inline static const int k_shadowMapSize= 2048;

	ShapeShadowNode();
	virtual ~ShapeShadowNode();

	virtual bool loadFromConfig(NodeConfigConstPtr nodeConfig) override;
	virtual void saveToConfig(NodeConfigPtr nodeConfig) const override;

	virtual std::string getClassName() const override { return k_nodeClassName; }

	virtual void setOwnerGraph(NodeGraphPtr ownerGraph) override;
	virtual bool evaluateNode(NodeEvaluator& evaluator) override;
	virtual FlowPinPtr getOutputFlowPin() const override;
	virtual bool hasAnyFlowPins() const override { return true; }

	virtual void editorRenderNode(const NodeEditorState& editorState) override;
	virtual void editorRenderPropertySheet(const NodeEditorState& editorState) override;

protected:
	// One mesh a caster draws into the maps
	struct CasterMesh
	{
		IMkSceneRenderableConstPtr renderable;
		// The picture whose alpha cuts the caster out, null for an opaque caster
		IMkTexturePtr cutoutTexture;
		float alphaCutoff= 0.f;
	};

	// One light's map and its part of the factor
	struct ShadowLight
	{
		ShapeShadowMath::ShadowLightFrustum frustum;
		// The light's world position with w 1, or the direction toward it with w 0
		glm::vec4 positionOrDirection= glm::vec4(0.f);
		float share= 0.f;
	};

	virtual std::string editorGetTitle() const override { return locText("nodes.shapeShadowTitle"); }
	virtual const char* editorGetHeaderIcon() const override;

	void onGraphLoaded(bool success);
	virtual void onLinkConnected(NodeLinkPtr link, NodePinPtr pin) override;
	virtual void onLinkDisconnected(NodeLinkPtr link, NodePinPtr pin) override;
	void setShapesPin(ArrayPinPtr pin) { m_shapesPin= pin; }
	void setOutputTexturePin(TexturePinPtr pin) { m_outTexturePin= pin; }

	bool ensureFactorResources(NodeEvaluator& evaluator, int width, int height);
	bool ensureCastingResources(NodeEvaluator& evaluator, int width, int height, size_t lightCount);
	bool outputUnshadowed(NodeEvaluator& evaluator, int width, int height);
	void gatherCasters(std::vector<CasterMesh>& outCasters) const;
	void gatherLights(const glm::vec3& casterBoundsMin, const glm::vec3& casterBoundsMax,
					  std::vector<ShadowLight>& outLights);
	void renderShadowMap(NodeEvaluator& evaluator, IMkFrameBufferPtr shadowMap, const ShadowLight& light,
						 const std::vector<CasterMesh>& casters);
	bool renderShadowFactor(NodeEvaluator& evaluator, const std::vector<ShadowLight>& lights,
							const glm::mat4& inverseViewProjection);
	bool clearShadowFactor(NodeEvaluator& evaluator);

protected:
	ArrayPinPtr m_shapesPin;
	TexturePinPtr m_outTexturePin;

	// The working buffer's depth copied where a shader can read it, the shadow factor, and one map per light that has
	// cast, made as lights first cast
	IMkFrameBufferPtr m_sceneDepthFrameBuffer;
	IMkFrameBufferPtr m_shadowFactorFrameBuffer;
	std::vector<IMkFrameBufferPtr> m_shadowMapFrameBuffers;
	MkMaterialInstancePtr m_casterDepthMaterialInstance;
	MkMaterialInstancePtr m_casterCutoutMaterialInstance;
	MkMaterialInstancePtr m_lookupMaterialInstance;

	float m_shadowStrength= 0.65f;

	eShapeShadowLightSource m_lastLightSource= eShapeShadowLightSource::none;
	int m_lastLightCount= 0;
	int m_lastCasterCount= 0;

	friend class ShapeShadowNodeFactory;
};

class ShapeShadowNodeFactory : public TypedNodeFactory<ShapeShadowNode, ShapeShadowNodeConfig>
{
public:
	ShapeShadowNodeFactory()= default;

	virtual NodePtr createNode(const class NodeEditorState& editorState) const override;
};
