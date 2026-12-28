// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include "ComponentFwd.h"
#include "CompositorConstants.h"
#include "LocText.h"
#include "Node.h"
#include "MikanRendererFwd.h"

#include <array>
#include <map>
#include <string>

/// The ID of a stencil
typedef int32_t MikanStencilID;

class DrawLayerNodeConfig : public NodeConfig
{
public:
	DrawLayerNodeConfig()
		: NodeConfig()
	{
	}
	DrawLayerNodeConfig(const std::string& nodeName)
		: NodeConfig(nodeName)
	{
	}

	virtual configuru::Config writeToJSON();
	virtual void readFromJSON(const configuru::Config& pt);

	eCompositorBlendMode blendMode= eCompositorBlendMode::blendNormal;
	eCompositorStencilMode stencilMode= eCompositorStencilMode::insideStencil;
	bool bVerticalFlip= false;
	bool bInvertWhenCameraInside= false;
	std::map<std::string, float> m_floatDefaults;
	std::map<std::string, std::array<float, 2>> m_float2Defaults;
	std::map<std::string, std::array<float, 3>> m_float3Defaults;
	std::map<std::string, std::array<float, 4>> m_float4Defaults;
};

class DrawLayerNode : public Node
{
public:
	DrawLayerNode()= default;
	virtual ~DrawLayerNode();

	virtual bool loadFromConfig(NodeConfigConstPtr nodeConfig);
	virtual void saveToConfig(NodeConfigPtr nodeConfig) const;

	inline static const std::string k_nodeClassName= "DrawLayerNode";
	virtual std::string getClassName() const override { return k_nodeClassName; }
	virtual void setOwnerGraph(NodeGraphPtr ownerGraph) override;

	virtual bool evaluateNode(NodeEvaluator& evaluator);
	virtual FlowPinPtr getOutputFlowPin() const;
	virtual bool hasAnyFlowPins() const override { return true; }

	virtual void editorRenderPropertySheet(const NodeEditorState& editorState) override;
	// Opens the source graph of the material wired into the material pin
	virtual void editorOnDoubleClicked(const NodeEditorState& editorState) override;
	// The material pin only takes a compositor material
	virtual bool editorCanAcceptProperty(NodePinPtr pin, GraphPropertyPtr property) const override;

protected:
	void evaluateQuadStencils(CameraComponentPtr cameraComponent, IMkState* glParentState);
	void evaluateBoxStencils(CameraComponentPtr cameraComponent, IMkState* glParentState);
	void evaluateModelStencils(CameraComponentPtr cameraComponent, IMkState* glParentState);

	virtual std::string editorGetTitle() const override { return locText("nodes.drawLayerTitle"); }
	virtual const char* editorGetHeaderIcon() const override;

	void onGraphLoaded(bool success);
	// A reload of the connected material recompiled its program
	void onGraphPropertyModified(t_graph_property_id id);
	virtual void onLinkConnected(NodeLinkPtr link, NodePinPtr pin) override;
	virtual void onLinkDisconnected(NodeLinkPtr link, NodePinPtr pin) override;
	// Re-derives the dynamic pins from the material's uniforms, keeping any
	// existing pin whose name and type still match so its links survive
	void rebuildInputPins();
	void captureDynamicPinDefaultValues();
	void applyDynamicPinDefaultValues();

	void setMaterialPin(PropertyPinPtr inPin);
	void setMaterial(MkMaterialConstPtr inMaterial);

	void setStencilsPin(ArrayPinPtr inPin);
	void rebuildStencilLists();

protected:
	ArrayPinPtr m_stencilsPin;
	std::vector<MikanStencilID> m_quadStencilIds;
	std::vector<MikanStencilID> m_boxStencilIds;
	std::vector<MikanStencilID> m_modelStencilIds;

	PropertyPinPtr m_materialPin;
	MkMaterialConstPtr m_material;
	MkMaterialInstancePtr m_materialInstance;
	std::map<std::string, float> m_floatDefaults;
	std::map<std::string, std::array<float, 2>> m_float2Defaults;
	std::map<std::string, std::array<float, 3>> m_float3Defaults;
	std::map<std::string, std::array<float, 4>> m_float4Defaults;

	eCompositorBlendMode m_blendMode= eCompositorBlendMode::blendNormal;
	eCompositorStencilMode m_stencilMode= eCompositorStencilMode::insideStencil;
	bool m_bVerticalFlip= false;
	bool m_bInvertWhenCameraInside= false;

	friend class DrawLayerNodeFactory;
};

class DrawLayerNodeFactory : public TypedNodeFactory<DrawLayerNode, DrawLayerNodeConfig>
{
public:
	DrawLayerNodeFactory()= default;

	virtual NodePtr createNode(const class NodeEditorState& editorState) const override;
};