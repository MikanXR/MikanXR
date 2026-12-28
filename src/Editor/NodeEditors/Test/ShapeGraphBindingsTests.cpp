// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "ShapeGraphBindingsTests.h"
#include "unit_test.h"

#include "NodeEditorState.h"
#include "ShapeMaterialAssetReference.h"
#include "TextureSourceComponent.h"
#include "Graphs/ShapeNodeGraph.h"
#include "Nodes/DrawShapeMeshNode.h"
#include "Nodes/EventNode.h"
#include "Nodes/TextureNode.h"
#include "Nodes/TextureSourceNode.h"
#include "Pins/NodePin.h"
#include "Pins/PropertyPin.h"
#include "Pins/TexturePin.h"
#include "Properties/GraphMaterialProperty.h"
#include "Properties/GraphTextureSourceProperty.h"

#include <cstdio>
#include <set>
#include <string>
#include <vector>

// The walk reads only nodes, links, pins and the properties nodes hold, so every graph here is built in memory with
// no window. Without a window a material property loads no material, so a draw node gets no pins from a material's
// uniforms, and each test adds the dynamic texture pin a material would have given it.

namespace
{
// Exposes the event binding that loading a graph file performs
class ShapeGraphUnderTest : public ShapeNodeGraph
{
public:
	using ShapeNodeGraph::bindEventNodes;
};
using ShapeGraphUnderTestPtr= std::shared_ptr<ShapeGraphUnderTest>;

template <class t_node_class>
std::shared_ptr<t_node_class> makeShapeGraphNode(NodeGraphPtr graph)
{
	NodeEditorState editorState;
	editorState.nodeGraph= graph;

	return graph->createTypedNode<t_node_class>(editorState);
}

NodePinPtr findShapeGraphPin(NodePtr node, eNodePinDirection direction, const std::string& pinName)
{
	const std::vector<NodePinPtr>& pins=
		direction == eNodePinDirection::INPUT ? node->getInputPins() : node->getOutputPins();
	for (NodePinPtr pin : pins)
	{
		if (pin->getName() == pinName)
			return pin;
	}

	fprintf(stdout, "    FAILED: no pin %s on %s\n", pinName.c_str(), node->getClassName().c_str());
	return NodePinPtr();
}

bool linkShapeGraphPins(NodeGraphPtr graph, NodePtr fromNode, const std::string& outputPin, NodePtr toNode,
						const std::string& inputPin)
{
	NodePinPtr from= findShapeGraphPin(fromNode, eNodePinDirection::OUTPUT, outputPin);
	NodePinPtr to= findShapeGraphPin(toNode, eNodePinDirection::INPUT, inputPin);
	if (!from || !to)
		return false;

	return graph->createLink(from->getId(), to->getId()) != nullptr;
}

// A graph whose OnRenderShape event node the test chains draw nodes onto
ShapeGraphUnderTestPtr makeShapeGraph(EventNodePtr& outEventNode)
{
	auto graph= std::make_shared<ShapeGraphUnderTest>();

	outEventNode= makeShapeGraphNode<EventNode>(graph);
	outEventNode->setName(ShapeNodeGraph::k_renderShapeEventName);
	graph->bindEventNodes();

	return graph;
}

// A draw node wired to the material at materialPath, with a dynamic texture pin for each uniform named
std::shared_ptr<DrawShapeMeshNode> makeDrawNode(NodeGraphPtr graph, const std::string& materialPath,
												const std::vector<std::string>& textureUniforms)
{
	auto drawNode= makeShapeGraphNode<DrawShapeMeshNode>(graph);

	auto assetRef= std::make_shared<ShapeMaterialAssetReference>();
	assetRef->setAssetPath(materialPath);
	auto materialProperty= std::make_shared<GraphMaterialProperty>();
	materialProperty->setMaterialAssetReference(assetRef);
	auto materialPin=
		std::dynamic_pointer_cast<PropertyPin>(findShapeGraphPin(drawNode, eNodePinDirection::INPUT, "material"));
	if (materialPin)
	{
		materialPin->setValue(materialProperty);
	}

	for (const std::string& uniformName : textureUniforms)
	{
		auto texturePin= drawNode->addPin<TexturePin>(uniformName, eNodePinDirection::INPUT);
		texturePin->setIsDynamicPin(true);
	}

	return drawNode;
}

TextureSourceComponentPtr makeTextureSource(MikanTextureSourceID textureSourceId, const std::string& name)
{
	auto textureSource= std::make_shared<TextureSourceComponent>(MikanObjectWeakPtr());
	auto definition= std::make_shared<TextureSourceDefinition>(textureSourceId);
	definition->setComponentName(name);
	textureSource->setDefinition(definition);
	return textureSource;
}

std::shared_ptr<TextureSourceNode> makeTextureSourceNode(NodeGraphPtr graph, TextureSourceComponentPtr textureSource)
{
	auto sourceProperty= std::make_shared<GraphTextureSourceProperty>();
	sourceProperty->setTextureSourceComponent(textureSource);

	auto sourceNode= makeShapeGraphNode<TextureSourceNode>(graph);
	sourceNode->setTextureSourceProperty(sourceProperty);
	return sourceNode;
}
} // namespace

// -- tests -----

bool shape_graph_bindings_test_single_texture_source()
{
	UNIT_TEST_BEGIN("a draw node sampling one texture source names its material, its sampler and the source, and a "
					"texture pin linked to nothing is left out")

	EventNodePtr eventNode;
	ShapeGraphUnderTestPtr graph= makeShapeGraph(eventNode);
	auto drawNode= makeDrawNode(graph, "shape_materials/shapePT.mat", {"rgbaTexture", "maskTexture"});
	success&= UNIT_TEST_CHECK(linkShapeGraphPins(graph, eventNode, "flowOut", drawNode, "flowIn"));

	TextureSourceComponentPtr browser= makeTextureSource(301, "SRC_Browser");
	auto sourceNode= makeTextureSourceNode(graph, browser);
	success&= UNIT_TEST_CHECK(linkShapeGraphPins(graph, sourceNode, "Texture", drawNode, "rgbaTexture"));

	std::vector<ShapeDrawBinding> bindings;
	graph->gatherDrawBindings(bindings);
	success&= UNIT_TEST_CHECK(bindings.size() == 1);
	if (bindings.size() != 1)
	{
		UNIT_TEST_COMPLETE()
	}

	success&= UNIT_TEST_CHECK(bindings[0].materialName == "shapePT");
	success&= UNIT_TEST_CHECK(bindings[0].textures.size() == 1);
	if (bindings[0].textures.size() == 1)
	{
		success&= UNIT_TEST_CHECK(bindings[0].textures[0].uniformName == "rgbaTexture");
		success&= UNIT_TEST_CHECK(bindings[0].textures[0].textureSource == browser);
	}

	ShapeDrawBinding binding;
	std::string reason;
	success&= UNIT_TEST_CHECK(ShapeNodeGraph::findSingleTextureSourceBinding(bindings, binding, reason));
	success&= UNIT_TEST_CHECK(reason.empty() && binding.textures.size() == 1);

	UNIT_TEST_COMPLETE()
}

bool shape_graph_bindings_test_two_draw_nodes()
{
	UNIT_TEST_BEGIN("a chain of two draw nodes names both, and is not the one pattern understood")

	EventNodePtr eventNode;
	ShapeGraphUnderTestPtr graph= makeShapeGraph(eventNode);
	auto firstDrawNode= makeDrawNode(graph, "shape_materials/shapePT.mat", {"rgbaTexture"});
	auto secondDrawNode= makeDrawNode(graph, "shape_materials/outline.mat", {"rgbaTexture"});
	success&= UNIT_TEST_CHECK(linkShapeGraphPins(graph, eventNode, "flowOut", firstDrawNode, "flowIn"));
	success&= UNIT_TEST_CHECK(linkShapeGraphPins(graph, firstDrawNode, "flowOut", secondDrawNode, "flowIn"));

	auto sourceNode= makeTextureSourceNode(graph, makeTextureSource(301, "SRC_Browser"));
	success&= UNIT_TEST_CHECK(linkShapeGraphPins(graph, sourceNode, "Texture", firstDrawNode, "rgbaTexture"));
	success&= UNIT_TEST_CHECK(linkShapeGraphPins(graph, sourceNode, "Texture", secondDrawNode, "rgbaTexture"));

	// A draw node off the chain is never reached
	auto offChainDrawNode= makeDrawNode(graph, "shape_materials/unused.mat", {"rgbaTexture"});
	success&= UNIT_TEST_CHECK(linkShapeGraphPins(graph, sourceNode, "Texture", offChainDrawNode, "rgbaTexture"));

	std::vector<ShapeDrawBinding> bindings;
	graph->gatherDrawBindings(bindings);
	success&= UNIT_TEST_CHECK(bindings.size() == 2);
	std::set<std::string> materialNames;
	for (const ShapeDrawBinding& binding : bindings)
	{
		materialNames.insert(binding.materialName);
		success&= UNIT_TEST_CHECK(binding.textures.size() == 1);
	}
	success&= UNIT_TEST_CHECK(materialNames == std::set<std::string>({"shapePT", "outline"}));

	ShapeDrawBinding binding;
	std::string reason;
	success&= UNIT_TEST_CHECK(!ShapeNodeGraph::findSingleTextureSourceBinding(bindings, binding, reason));
	success&= UNIT_TEST_CHECK(reason == "its graph has 2 draw nodes");

	UNIT_TEST_COMPLETE()
}

bool shape_graph_bindings_test_texture_asset_is_no_source()
{
	UNIT_TEST_BEGIN("a texture asset in place of a texture source names no source, and is not the one pattern "
					"understood")

	EventNodePtr eventNode;
	ShapeGraphUnderTestPtr graph= makeShapeGraph(eventNode);
	auto drawNode= makeDrawNode(graph, "shape_materials/shapePT.mat", {"rgbaTexture"});
	success&= UNIT_TEST_CHECK(linkShapeGraphPins(graph, eventNode, "flowOut", drawNode, "flowIn"));

	auto textureNode= makeShapeGraphNode<TextureNode>(graph);
	success&= UNIT_TEST_CHECK(linkShapeGraphPins(graph, textureNode, "texture", drawNode, "rgbaTexture"));

	std::vector<ShapeDrawBinding> bindings;
	graph->gatherDrawBindings(bindings);
	success&= UNIT_TEST_CHECK(bindings.size() == 1);
	if (bindings.size() == 1)
	{
		success&= UNIT_TEST_CHECK(bindings[0].textures.size() == 1);
		success&= UNIT_TEST_CHECK(bindings[0].textures.size() == 1 && !bindings[0].textures[0].textureSource);
	}

	ShapeDrawBinding binding;
	std::string reason;
	success&= UNIT_TEST_CHECK(!ShapeNodeGraph::findSingleTextureSourceBinding(bindings, binding, reason));
	success&= UNIT_TEST_CHECK(reason == "its texture pin is not fed by a texture source");

	UNIT_TEST_COMPLETE()
}

bool shape_graph_bindings_test_unpicked_texture_source()
{
	UNIT_TEST_BEGIN("a texture source node with no source picked names no source, and says so apart from a texture "
					"asset")

	EventNodePtr eventNode;
	ShapeGraphUnderTestPtr graph= makeShapeGraph(eventNode);
	auto drawNode= makeDrawNode(graph, "shape_materials/surfaceCutout.shapemat", {"rgbaTexture"});
	success&= UNIT_TEST_CHECK(linkShapeGraphPins(graph, eventNode, "flowOut", drawNode, "flowIn"));

	auto sourceNode= makeTextureSourceNode(graph, TextureSourceComponentPtr());
	success&= UNIT_TEST_CHECK(linkShapeGraphPins(graph, sourceNode, "Texture", drawNode, "rgbaTexture"));

	std::vector<ShapeDrawBinding> bindings;
	graph->gatherDrawBindings(bindings);
	success&= UNIT_TEST_CHECK(bindings.size() == 1 && bindings[0].textures.size() == 1);
	if (bindings.size() == 1 && bindings[0].textures.size() == 1)
	{
		success&= UNIT_TEST_CHECK(!bindings[0].textures[0].textureSource);
		success&= UNIT_TEST_CHECK(bindings[0].textures[0].bFedByTextureSourceNode);
	}

	ShapeDrawBinding binding;
	std::string reason;
	success&= UNIT_TEST_CHECK(!ShapeNodeGraph::findSingleTextureSourceBinding(bindings, binding, reason));
	success&= UNIT_TEST_CHECK(reason == ShapeNodeGraph::k_noTextureSourcePickedReason);

	UNIT_TEST_COMPLETE()
}

// -- test module -----

bool run_shape_graph_bindings_tests()
{
	UNIT_TEST_MODULE_BEGIN("shape_graph_bindings")
	UNIT_TEST_MODULE_CALL_TEST(shape_graph_bindings_test_single_texture_source);
	UNIT_TEST_MODULE_CALL_TEST(shape_graph_bindings_test_two_draw_nodes);
	UNIT_TEST_MODULE_CALL_TEST(shape_graph_bindings_test_texture_asset_is_no_source);
	UNIT_TEST_MODULE_CALL_TEST(shape_graph_bindings_test_unpicked_texture_source);
	UNIT_TEST_MODULE_END()
}
