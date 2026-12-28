// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "NodeGraph.h"
#include "ComponentFwd.h"

#include <set>
#include <string>
#include <vector>

#include "glm/ext/matrix_float4x4.hpp"

// A connected texture pin of a draw node
struct ShapeDrawTextureBinding
{
	// The material uniform the pin feeds, which is the pin's name
	std::string uniformName;
	// The texture source whose node feeds the pin, null when anything else feeds it or the node has none picked
	TextureSourceComponentPtr textureSource;
	// Whether a texture source node feeds the pin, so a null source means none is picked
	bool bFedByTextureSourceNode= false;
};

// What one DrawShapeMeshNode of a shape graph draws with
struct ShapeDrawBinding
{
	// The material asset's file stem, empty with no material wired in
	std::string materialName;
	// The connected texture pins, in pin order
	std::vector<ShapeDrawTextureBinding> textures;
};

class ShapeNodeGraph : public NodeGraph
{
public:
	ShapeNodeGraph();

	static const std::string k_renderShapeEventName;
	// The reason findSingleTextureSourceBinding gives for a texture source node with no source picked
	static const std::string k_noTextureSourcePickedReason;

	inline static const std::string k_graphClassName= "ShapeNodeGraph";
	virtual std::string getClassName() const override { return k_graphClassName; }
	virtual bool loadFromConfig(const NodeGraphConfig& config) override;

	// Evaluation — sets the transient VP matrix, evaluates the OnRenderShape chain
	bool renderShape(const glm::mat4& vpMatrix, NodeEvaluator& evaluator);

	// The texture sources the OnRenderShape chain reads, by component id, found by
	// walking the graph rather than evaluating it
	void gatherReferencedTextureSources(std::set<int>& outTextureSourceIds) const;
	// What each DrawShapeMeshNode the OnRenderShape chain reaches draws with, found by
	// walking the graph rather than evaluating it
	void gatherDrawBindings(std::vector<ShapeDrawBinding>& outBindings) const;
	// The one binding a graph of exactly one draw node with exactly one connected texture
	// pin, fed by a texture source, draws with. False with the reason otherwise, which tells a texture source node
	// with no source picked apart from a pin fed by anything else.
	static bool findSingleTextureSourceBinding(const std::vector<ShapeDrawBinding>& bindings,
											   ShapeDrawBinding& outBinding, std::string& outReason);

	// Binding
	bool bindToShapeComponent(ShapeComponentPtr shapeComponent);
	void unbindFromShapeComponent(ShapeComponentPtr shapeComponent);
	ShapeComponentPtr getBoundShapeComponent() const;

	// Transient VP matrix — set before evaluation, cleared after
	const glm::mat4& getRenderVPMatrix() const { return m_vpMatrix; }

protected:
	bool bindEventNodes();

	ShapeComponentWeakPtr m_boundShapeComponent;
	glm::mat4 m_vpMatrix= glm::mat4(1.f);
	NodePtr m_renderShapeEventNode;

	friend class ShapeNodeGraphFactory;
};

class ShapeNodeGraphFactory : public TypedNodeGraphFactory<ShapeNodeGraph>
{
public:
	ShapeNodeGraphFactory()= default;

	virtual NodeGraphPtr initialCreateNodeGraph(class IEditorWindow* ownerWindow) const override;
};
