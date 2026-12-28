// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "ComponentFwd.h"
#include "CompositorConstants.h"
#include "LocText.h"
#include "Node.h"
#include "MikanRendererFwd.h"

#include <vector>

// Where a shapes draw node puts its shapes
enum class eDrawShapesTarget : int
{
	INVALID= -1,

	// Drawn straight into the compositor's working buffer under the node's blend mode
	workingBuffer,
	// Drawn into a picture and a linear depth of the node's own, on its texture and depthTexture pins, for the graph
	// to draw as a layer. Only the shapes' depth reaches the working buffer.
	layer,

	COUNT
};
extern const std::string* k_drawShapesTargetStrings;

class DrawShapesNodeConfig : public NodeConfig
{
public:
	DrawShapesNodeConfig()
		: NodeConfig()
	{
	}
	DrawShapesNodeConfig(const std::string& nodeName)
		: NodeConfig(nodeName)
	{
	}

	virtual configuru::Config writeToJSON();
	virtual void readFromJSON(const configuru::Config& pt);

	// Absent reads as the working buffer, where every shapes draw node drew before the key existed
	eDrawShapesTarget target= eDrawShapesTarget::workingBuffer;
	eCompositorBlendMode blendMode= eCompositorBlendMode::blendNormal;
	bool bDepthTest= false;
	// On is the GL default the node drew with before the switch existed
	bool bDepthWrite= true;
};

class DrawShapesNode : public Node
{
public:
	DrawShapesNode();
	virtual ~DrawShapesNode();

	inline static const std::string k_nodeClassName= "DrawShapesNode";
	virtual std::string getClassName() const override { return k_nodeClassName; }
	virtual void setOwnerGraph(NodeGraphPtr ownerGraph) override;

	virtual bool loadFromConfig(NodeConfigConstPtr nodeConfig) override;
	virtual void saveToConfig(NodeConfigPtr nodeConfig) const override;

	virtual bool evaluateNode(NodeEvaluator& evaluator) override;
	virtual FlowPinPtr getOutputFlowPin() const override;
	virtual bool hasAnyFlowPins() const override { return true; }

	virtual void editorRenderPropertySheet(const NodeEditorState& editorState) override;

protected:
	void evaluateQuadShapes(CameraComponentPtr cameraComponent, const glm::mat4& vpMatrix);
	void evaluateBoxShapes(CameraComponentPtr cameraComponent, const glm::mat4& vpMatrix);
	void evaluateModelShapes(CameraComponentPtr cameraComponent, const glm::mat4& vpMatrix);

	void onGraphLoaded(bool success);
	virtual void onLinkConnected(NodeLinkPtr link, NodePinPtr pin) override;
	virtual void onLinkDisconnected(NodeLinkPtr link, NodePinPtr pin) override;

	void setShapesPin(ArrayPinPtr inPin);
	// Finds the layer output pins by name, adding any a graph saved before they existed lacks
	void bindLayerOutputPins();
	void setLayerOutputs(IMkTexturePtr colorTexture, IMkTexturePtr depthTexture);

	void applyDepthState(IMkState* mkState) const;
	void drawShapes(class IMkGraphicsContext* graphicsContext, const std::vector<ShapeComponentPtr>& shapes,
					const glm::mat4& vpMatrix);
	void drawShapeRenderable(IMkSceneRenderableConstPtr renderable, const glm::mat4& vpMatrix,
							 IMkTexturePtr colorTexture);

	bool evaluateLayer(NodeEvaluator& evaluator, CameraComponentPtr cameraComponent, const glm::mat4& vpMatrix,
					   const std::vector<ShapeComponentPtr>& shapes);
	bool ensureLayerResources(NodeEvaluator& evaluator, int width, int height);
	void drawLinearDepth(const std::vector<ShapeComponentPtr>& shapes, const glm::mat4& viewMatrix,
						 const glm::mat4& projectionMatrix);

	virtual std::string editorGetTitle() const override { return locText("nodes.drawShapesTitle"); }
	virtual const char* editorGetHeaderIcon() const override;

protected:
	ArrayPinPtr m_shapesPin;
	TexturePinPtr m_outColorTexturePin;
	TexturePinPtr m_outDepthTexturePin;

	// The layer target's picture, with depth seeded from the working buffer, and its linear depth
	IMkFrameBufferPtr m_layerColorFrameBuffer;
	IMkFrameBufferPtr m_layerDepthFrameBuffer;
	MkMaterialInstancePtr m_linearDepthMaterialInstance;
	MkMaterialInstancePtr m_linearDepthCutoutMaterialInstance;

	eDrawShapesTarget m_target= eDrawShapesTarget::workingBuffer;
	eCompositorBlendMode m_blendMode= eCompositorBlendMode::blendNormal;
	bool m_bDepthTest= false;
	bool m_bDepthWrite= true;

	friend class DrawShapesNodeFactory;
};

class DrawShapesNodeFactory : public TypedNodeFactory<DrawShapesNode, DrawShapesNodeConfig>
{
public:
	DrawShapesNodeFactory()= default;

	virtual NodePtr createNode(const class NodeEditorState& editorState) const override;
};
