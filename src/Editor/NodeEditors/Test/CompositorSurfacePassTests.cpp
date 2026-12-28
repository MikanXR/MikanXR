// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "CompositorSurfacePassTests.h"
#include "unit_test.h"

#include "NodeEditorState.h"
#include "PathUtils.h"
#include "Graphs/CompositorNodeGraph.h"
#include "Graphs/NodeGraph.h"
#include "Nodes/DrawShapesNode.h"
#include "Nodes/ShapeSelectNode.h"
#include "Pins/NodeLink.h"
#include "Pins/NodePin.h"
#include "Pins/TexturePin.h"

#include <configuru.hpp>

#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <vector>

// The bundled graphs are read as files, or as configs through the compositor graph's factories, rather than loaded,
// since loading a compositor graph creates its GL resources, which needs a window. The pin test loads into a plain
// node graph, which creates none.

namespace CompositorSurfacePassTestsLocal
{
// A config holding every key of the given one but the key left out
configuru::Config withoutKey(const configuru::Config& config, const std::string& keyLeftOut)
{
	configuru::Config result= configuru::Config::object();
	for (auto& entry : config.as_object())
	{
		if (entry.key() != keyLeftOut)
		{
			result[entry.key()]= entry.value();
		}
	}
	return result;
}

// The nodes, pins and links of a graph file, indexed for a walk along its links
class GraphFileIndex
{
public:
	explicit GraphFileIndex(const configuru::Config& graph)
	{
		for (const configuru::Config& node : graph["nodes"].as_array())
		{
			m_nodes[node["id"].as_integer<int>()]= node;
		}
		for (const configuru::Config& pin : graph["pins"].as_array())
		{
			m_pins[pin["id"].as_integer<int>()]= pin;
		}
		for (const configuru::Config& link : graph["links"].as_array())
		{
			m_linkEnds[link["start_pin_id"].as_integer<int>()].push_back(link["end_pin_id"].as_integer<int>());
			m_linkStarts[link["end_pin_id"].as_integer<int>()]= link["start_pin_id"].as_integer<int>();
		}
	}

	const configuru::Config* findNode(int nodeId) const
	{
		auto it= m_nodes.find(nodeId);
		return it != m_nodes.end() ? &it->second : nullptr;
	}

	std::string nodeClass(int nodeId) const
	{
		const configuru::Config* node= findNode(nodeId);
		return node ? (*node)["class_name"].as_string() : std::string();
	}

	// The id of the node's pin with that name in that direction, -1 with none
	int findPin(int nodeId, const std::string& direction, const std::string& pinName) const
	{
		for (const auto& entry : m_pins)
		{
			const configuru::Config& pin= entry.second;
			if (pin["owner_node_id"].as_integer<int>() == nodeId && pin["direction"].as_string() == direction
				&& pin["pin_name"].as_string() == pinName)
				return entry.first;
		}
		return -1;
	}

	// The output pin feeding the named input pin, -1 when nothing does
	int sourcePinOfInput(int nodeId, const std::string& pinName) const
	{
		const int pinId= findPin(nodeId, "input", pinName);
		auto it= m_linkStarts.find(pinId);
		return it != m_linkStarts.end() ? it->second : -1;
	}

	// The node feeding the named input pin, -1 when nothing does
	int sourceNodeOfInput(int nodeId, const std::string& pinName) const
	{
		const int sourcePinId= sourcePinOfInput(nodeId, pinName);
		if (sourcePinId == -1)
			return -1;
		return m_pins.at(sourcePinId)["owner_node_id"].as_integer<int>();
	}

	// The nodes the OnCompositeFrame event runs, in flow order
	std::vector<int> flowChain() const
	{
		std::vector<int> chain;
		int nodeId= -1;
		for (const auto& entry : m_nodes)
		{
			const configuru::Config& node= entry.second;
			if (node["class_name"].as_string() == "EventNode"
				&& node.get_or<std::string>("event_name", "") == "OnCompositeFrame")
				nodeId= entry.first;
		}

		while (nodeId != -1 && chain.size() < m_nodes.size())
		{
			chain.push_back(nodeId);
			const int flowOutPin= findPin(nodeId, "output", "flowOut");
			auto it= m_linkEnds.find(flowOutPin);
			nodeId= (it != m_linkEnds.end() && it->second.size() == 1)
						? m_pins.at(it->second.front())["owner_node_id"].as_integer<int>()
						: -1;
		}
		return chain;
	}

private:
	std::map<int, configuru::Config> m_nodes;
	std::map<int, configuru::Config> m_pins;
	std::map<int, std::vector<int>> m_linkEnds;
	std::map<int, int> m_linkStarts;
};

bool selectsOnlySurfaces(const configuru::Config& selectNode)
{
	return !selectNode.get_or<bool>("enable_quad_shapes", true) && !selectNode.get_or<bool>("enable_box_shapes", true)
		   && !selectNode.get_or<bool>("enable_model_shapes", true)
		   && selectNode.get_or<bool>("enable_surface_shapes", true);
}

// A graph snapshot as a build before the node's named output pins existed saved it: those pins and their ids left out
configuru::Config withoutOutputPins(const configuru::Config& graph, int nodeId, const std::set<std::string>& pinNames)
{
	std::set<int64_t> strippedPinIds;
	configuru::Config pins= configuru::Config::array();
	for (const configuru::Config& pin : graph["pins"].as_array())
	{
		if (pin["owner_node_id"].as_integer<int>() == nodeId && pin["direction"].as_string() == "output"
			&& pinNames.count(pin["pin_name"].as_string()) > 0)
		{
			strippedPinIds.insert(pin["id"].as_integer<int64_t>());
			continue;
		}
		pins.push_back(pin);
	}

	configuru::Config nodes= configuru::Config::array();
	for (const configuru::Config& node : graph["nodes"].as_array())
	{
		if (node["id"].as_integer<int>() != nodeId)
		{
			nodes.push_back(node);
			continue;
		}

		configuru::Config pinsOut= configuru::Config::array();
		for (const configuru::Config& pinId : node["pins_out"].as_array())
		{
			if (strippedPinIds.count(pinId.as_integer<int64_t>()) == 0)
				pinsOut.push_back(pinId);
		}

		configuru::Config olderNode= withoutKey(node, "pins_out");
		olderNode["pins_out"]= pinsOut;
		nodes.push_back(olderNode);
	}

	configuru::Config result= withoutKey(withoutKey(graph, "pins"), "nodes");
	result["pins"]= pins;
	result["nodes"]= nodes;
	return result;
}

NodeGraphPtr makeDrawShapesGraph()
{
	auto graph= std::make_shared<NodeGraph>();
	graph->addNodeFactory<DrawShapesNodeFactory>();
	return graph;
}

// How many output pins of the node carry the name
int countOutputPins(NodePtr node, const std::string& pinName)
{
	int count= 0;
	for (NodePinPtr pin : node->getOutputPins())
	{
		if (pin->getName() == pinName && std::dynamic_pointer_cast<TexturePin>(pin))
			++count;
	}
	return count;
}

// The shapes draw node of the snapshot loaded into a fresh graph, null when the load fails
NodePtr loadDrawShapesNode(const configuru::Config& snapshot, int nodeId)
{
	NodeGraphPtr graph= makeDrawShapesGraph();
	NodeGraphConfig config;
	config.readFromJSON(snapshot);
	if (!config.postReadFromJSON(graph) || !graph->loadFromConfig(config))
		return NodePtr();

	return graph->getNodeById(nodeId);
}

bool report(bool bOk, const std::string& graphName, const std::string& what)
{
	if (!bOk)
	{
		fprintf(stdout, "    FAILED: %s %s\n", graphName.c_str(), what.c_str());
	}
	return bOk;
}

// The shapes pass at the chain position draws into its layer, which the next flow node draws over the working
// buffer, blurred by a depth of field or, where the blur is not required, unblurred
bool checkLayerShapesPass(const GraphFileIndex& index, const std::vector<int>& chain, size_t chainIndex,
						  bool bRequireBlur, const std::string& graphName)
{
	bool bOk= true;
	const int shapesId= chain[chainIndex];
	const configuru::Config* shapes= index.findNode(shapesId);
	bOk&= report(shapes && shapes->get_or<std::string>("target", "") == "layer", graphName,
				 "has a shapes pass that does not draw into its layer");

	const int layerId= chainIndex + 1 < chain.size() ? chain[chainIndex + 1] : -1;
	const configuru::Config* layer= index.findNode(layerId);
	if (!report(layer && index.nodeClass(layerId) == "DrawLayerNode", graphName,
				"draws no layer of a shapes pass right after it"))
		return false;
	bOk&= report(layer->get_or<std::string>("blend_mode", "") == "blendNormal", graphName,
				 "does not blend a shapes layer normally");
	bOk&= report(layer->get_or<std::string>("stencil_mode", "") == "noStencil", graphName, "stencils a shapes layer");

	const int colorPinId= index.findPin(shapesId, "output", "texture");
	const int depthPinId= index.findPin(shapesId, "output", "depthTexture");
	if (!bRequireBlur && colorPinId != -1 && index.sourcePinOfInput(layerId, "rgbaTexture") == colorPinId)
		return bOk;

	const int blurId= index.sourceNodeOfInput(layerId, "rgbaTexture");
	const configuru::Config* blur= index.findNode(blurId);
	if (!report(blur && index.nodeClass(blurId) == "DepthOfFieldNode", graphName,
				"draws a shapes layer that no depth of field blurs"))
		return false;
	bOk&= report(blur->get_or<std::string>("alpha_mode", "") == "straight", graphName,
				 "blurs a shapes layer with an alpha that is not straight");
	bOk&= report(colorPinId != -1 && index.sourcePinOfInput(blurId, "colorTexture") == colorPinId, graphName,
				 "blurs a color that is not the shapes layer's");
	bOk&= report(depthPinId != -1 && index.sourcePinOfInput(blurId, "depthTexture") == depthPinId, graphName,
				 "blurs by a depth that is not the shapes layer's");
	return bOk;
}
} // namespace CompositorSurfacePassTestsLocal

using namespace CompositorSurfacePassTestsLocal;

bool compositor_surface_pass_test_draw_shapes_depth_write()
{
	UNIT_TEST_BEGIN("a shapes draw node's depth write survives a save and a load, and is on when the key is absent")

	DrawShapesNodeConfig saved;
	saved.bDepthTest= true;
	saved.bDepthWrite= false;
	const configuru::Config savedJson= saved.writeToJSON();
	success&= UNIT_TEST_CHECK(savedJson.has_key("depth_write"));

	DrawShapesNodeConfig loaded;
	loaded.readFromJSON(savedJson);
	success&= UNIT_TEST_CHECK(loaded.bDepthTest && !loaded.bDepthWrite);

	DrawShapesNodeConfig older;
	older.bDepthWrite= false;
	older.readFromJSON(withoutKey(savedJson, "depth_write"));
	success&= UNIT_TEST_CHECK(older.bDepthWrite);

	UNIT_TEST_COMPLETE()
}

bool compositor_surface_pass_test_draw_shapes_target()
{
	UNIT_TEST_BEGIN("a shapes draw node's target survives a save and a load, and is the working buffer when the key is "
					"absent or unknown")

	DrawShapesNodeConfig saved;
	saved.target= eDrawShapesTarget::layer;
	const configuru::Config savedJson= saved.writeToJSON();
	success&= UNIT_TEST_CHECK(savedJson.has_key("target"));
	success&= UNIT_TEST_CHECK(savedJson.get_or<std::string>("target", "") == "layer");

	DrawShapesNodeConfig loaded;
	loaded.readFromJSON(savedJson);
	success&= UNIT_TEST_CHECK(loaded.target == eDrawShapesTarget::layer);

	DrawShapesNodeConfig older;
	older.target= eDrawShapesTarget::layer;
	older.readFromJSON(withoutKey(savedJson, "target"));
	success&= UNIT_TEST_CHECK(older.target == eDrawShapesTarget::workingBuffer);

	configuru::Config unknownJson= withoutKey(savedJson, "target");
	unknownJson["target"]= "offscreen";
	DrawShapesNodeConfig unknown;
	unknown.target= eDrawShapesTarget::layer;
	unknown.readFromJSON(unknownJson);
	success&= UNIT_TEST_CHECK(unknown.target == eDrawShapesTarget::workingBuffer);

	DrawShapesNodeConfig fresh;
	success&= UNIT_TEST_CHECK(fresh.target == eDrawShapesTarget::workingBuffer);
	success&= UNIT_TEST_CHECK(fresh.writeToJSON().get_or<std::string>("target", "") == "workingBuffer");

	UNIT_TEST_COMPLETE()
}

bool compositor_surface_pass_test_draw_shapes_layer_pins()
{
	UNIT_TEST_BEGIN("a shapes draw node has its texture and depthTexture outputs, and a graph saved without them gains "
					"them once on load")

	NodeGraphPtr graph= makeDrawShapesGraph();
	NodeEditorState editorState;
	editorState.nodeGraph= graph;
	std::shared_ptr<DrawShapesNode> created= graph->createTypedNode<DrawShapesNode>(editorState);
	success&= UNIT_TEST_CHECK(created != nullptr);
	if (created)
	{
		success&= UNIT_TEST_CHECK(countOutputPins(created, "texture") == 1);
		success&= UNIT_TEST_CHECK(countOutputPins(created, "depthTexture") == 1);

		const int nodeId= created->getId();
		const configuru::Config snapshot= graph->saveToSnapshotConfig();

		// A graph saved with the pins keeps them, one of each
		NodePtr current= loadDrawShapesNode(snapshot, nodeId);
		success&= UNIT_TEST_CHECK(current != nullptr);
		if (current)
		{
			success&= UNIT_TEST_CHECK(countOutputPins(current, "texture") == 1);
			success&= UNIT_TEST_CHECK(countOutputPins(current, "depthTexture") == 1);
		}

		// A graph saved before them gains them, on ids no pin of the file holds
		const configuru::Config olderSnapshot= withoutOutputPins(snapshot, nodeId, {"texture", "depthTexture"});
		success&= UNIT_TEST_CHECK(olderSnapshot["pins"].as_array().size() + 2 == snapshot["pins"].as_array().size());
		NodePtr older= loadDrawShapesNode(olderSnapshot, nodeId);
		success&= UNIT_TEST_CHECK(older != nullptr);
		if (older)
		{
			success&= UNIT_TEST_CHECK(countOutputPins(older, "texture") == 1);
			success&= UNIT_TEST_CHECK(countOutputPins(older, "depthTexture") == 1);

			std::set<int> pinIds;
			for (const configuru::Config& pin : olderSnapshot["pins"].as_array())
			{
				pinIds.insert(pin["id"].as_integer<int>());
			}
			for (NodePinPtr pin : older->getOutputPins())
			{
				if (pin->getName() == "texture" || pin->getName() == "depthTexture")
					success&= UNIT_TEST_CHECK(pinIds.insert(pin->getId()).second);
			}
		}
	}

	UNIT_TEST_COMPLETE()
}

bool compositor_surface_pass_test_shape_select_surfaces()
{
	UNIT_TEST_BEGIN("a shape select node's surface switch survives a save and a load, and is on when the key is "
					"absent")

	ShapeSelectNodeConfig saved;
	saved.bEnableQuadShapes= false;
	saved.bEnableSurfaceShapes= false;
	const configuru::Config savedJson= saved.writeToJSON();
	success&= UNIT_TEST_CHECK(savedJson.has_key("enable_surface_shapes"));

	ShapeSelectNodeConfig loaded;
	loaded.readFromJSON(savedJson);
	success&= UNIT_TEST_CHECK(!loaded.bEnableQuadShapes && !loaded.bEnableSurfaceShapes);
	success&= UNIT_TEST_CHECK(loaded.bEnableBoxShapes && loaded.bEnableModelShapes);

	ShapeSelectNodeConfig older;
	older.bEnableSurfaceShapes= false;
	older.readFromJSON(withoutKey(savedJson, "enable_surface_shapes"));
	success&= UNIT_TEST_CHECK(older.bEnableSurfaceShapes);

	UNIT_TEST_COMPLETE()
}

bool compositor_surface_pass_test_bundled_graphs()
{
	UNIT_TEST_BEGIN(
		"each bundled client graph shadows the shapes onto the client's depth, then draws surfaces after the "
		"client color layer, with every shapes pass drawn through its layer and the surface pass's layer blurred")

	const std::vector<std::string> graphNames= {"ue_client_shadow_graph", "unity_client_shadow_graph",
												"ue_client_matte_graph"};
	for (const std::string& graphName : graphNames)
	{
		const std::filesystem::path graphPath=
			PathUtils::getResourceDirectory() / "compositors" / (graphName + ".compgraph");
		configuru::Config graph;
		try
		{
			graph= configuru::parse_file(graphPath.string(), configuru::JSON);
		}
		catch (const std::exception& e)
		{
			success&= report(false, graphName, std::string("does not parse: ") + e.what());
			continue;
		}

		GraphFileIndex index(graph);
		const std::vector<int> chain= index.flowChain();
		if (!report(chain.size() >= 7, graphName, "has no flow chain"))
		{
			success= false;
			continue;
		}

		// The chain ends with the client color layer, the client's depth written, the shape shadow over that depth
		// and its multiply layer, then the surfaces drawn and their layer
		const int surfaceLayerId= chain[chain.size() - 1];
		const int surfaceDrawId= chain[chain.size() - 2];
		const int shadowLayerId= chain[chain.size() - 3];
		const int shapeShadowId= chain[chain.size() - 4];
		const int writeDepthId= chain[chain.size() - 5];
		const int clientLayerId= chain[chain.size() - 6];
		success&= report(index.nodeClass(clientLayerId) == "DrawLayerNode", graphName,
						 "has no client color layer before the surface pass");
		success&= report(index.nodeClass(writeDepthId) == "WriteDepthNode", graphName,
						 "writes no depth after the client color layer");
		success&= report(index.nodeClass(shapeShadowId) == "ShapeShadowNode", graphName,
						 "casts no shape shadow after writing the client's depth");
		success&= report(index.nodeClass(shadowLayerId) == "DrawLayerNode"
							 && index.sourceNodeOfInput(shadowLayerId, "rgbTexture") == shapeShadowId,
						 graphName, "draws no layer of the shape shadow");
		if (const configuru::Config* shadowLayer= index.findNode(shadowLayerId))
		{
			success&= report(shadowLayer->get_or<std::string>("blend_mode", "") == "blendMultiply", graphName,
							 "does not multiply the shape shadow");
			// The shadow falls on performers and shapes outside every stencil's silhouette too
			success&= report(shadowLayer->get_or<std::string>("stencil_mode", "") == "noStencil", graphName,
							 "stencils the shape shadow");
		}
		success&= report(index.nodeClass(surfaceDrawId) == "DrawShapesNode", graphName,
						 "draws no shapes after the shape shadow");

		// Surfaces cast shadows too, so the casters' select keeps them
		const configuru::Config* casterSelect= index.findNode(index.sourceNodeOfInput(shapeShadowId, "shapes"));
		success&= report(casterSelect && casterSelect->get_or<bool>("enable_surface_shapes", true), graphName,
						 "casts no shadow from surfaces");

		int lastMultiplyLayerId= -1;
		for (int nodeId : chain)
		{
			const configuru::Config* node= index.findNode(nodeId);
			if (index.nodeClass(nodeId) == "DrawLayerNode"
				&& node->get_or<std::string>("blend_mode", "") == "blendMultiply")
				lastMultiplyLayerId= nodeId;
		}
		success&=
			report(lastMultiplyLayerId == shadowLayerId, graphName, "multiplies a layer after the shape shadow's");
		success&=
			report(index.nodeClass(surfaceLayerId) == "DrawLayerNode", graphName, "draws no layer of the surface pass");

		success&=
			report(index.nodeClass(index.sourceNodeOfInput(writeDepthId, "depthTexture")) == "DepthTextureSourceNode",
				   graphName, "writes a depth that is not the client's");

		if (const configuru::Config* surfaceDraw= index.findNode(surfaceDrawId))
		{
			success&= report(surfaceDraw->get_or<std::string>("blend_mode", "") == "blendOff", graphName,
							 "blends the surface pass");
			success&= report(surfaceDraw->get_or<bool>("depth_test", false), graphName,
							 "does not depth test the surface pass");
			success&= report(surfaceDraw->get_or<bool>("depth_write", true), graphName,
							 "does not write the surface pass's depth");

			const configuru::Config* surfaceSelect= index.findNode(index.sourceNodeOfInput(surfaceDrawId, "shapes"));
			success&=
				report(surfaceSelect && index.nodeClass((*surfaceSelect)["id"].as_integer<int>()) == "ShapeSelectNode"
						   && selectsOnlySurfaces(*surfaceSelect),
					   graphName, "surface pass draws more than surfaces");
		}

		int shapesPassCount= 0;
		for (size_t chainIndex= 0; chainIndex < chain.size(); ++chainIndex)
		{
			const int nodeId= chain[chainIndex];
			if (index.nodeClass(nodeId) != "DrawShapesNode")
				continue;

			++shapesPassCount;
			// The surface pass's layer is blurred, while a shapes pass under the client may lay its layer sharp
			success&= checkLayerShapesPass(index, chain, chainIndex, nodeId == surfaceDrawId, graphName);

			// Every other shapes pass leaves surfaces to the surface pass
			if (nodeId != surfaceDrawId)
			{
				const configuru::Config* select= index.findNode(index.sourceNodeOfInput(nodeId, "shapes"));
				success&= report(select && !select->get_or<bool>("enable_surface_shapes", true), graphName,
								 "draws surfaces in a shapes pass under the client");
			}
		}
		success&= report(shapesPassCount == 2, graphName, "does not have two shapes passes");
	}

	UNIT_TEST_COMPLETE()
}

bool compositor_surface_pass_test_bundled_graphs_load()
{
	UNIT_TEST_BEGIN("each bundled client graph's config loads through the compositor graph's factories, with its "
					"shapes passes on the layer target, no pin id twice, and every link between pins that exist")

	const std::vector<std::string> graphNames= {"ue_client_shadow_graph", "unity_client_shadow_graph",
												"ue_client_matte_graph"};
	for (const std::string& graphName : graphNames)
	{
		// Config loading resolves relative paths against the project and resource roots, so hand it an absolute path
		const std::filesystem::path graphPath=
			std::filesystem::absolute(PathUtils::getResourceDirectory() / "compositors" / (graphName + ".compgraph"));
		NodeGraphConfig config;
		if (!report(config.load(graphPath), graphName, "does not load")
			|| !report(config.className == "CompositorNodeGraph", graphName, "is not a compositor graph"))
		{
			success= false;
			continue;
		}

		// The configs alone, since a compositor graph's load creates GL resources through its owner window
		auto graph= std::make_shared<CompositorNodeGraph>();
		if (!report(config.postReadFromJSON(graph), graphName, "has a config the compositor graph cannot read"))
		{
			success= false;
			continue;
		}

		int layerShapesCount= 0;
		for (const NodeConfigPtr& nodeConfig : config.nodeConfigs)
		{
			auto drawShapes= std::dynamic_pointer_cast<DrawShapesNodeConfig>(nodeConfig);
			if (drawShapes && drawShapes->target == eDrawShapesTarget::layer)
				++layerShapesCount;
			success&= report(!drawShapes || drawShapes->target == eDrawShapesTarget::layer, graphName,
							 "has a shapes node " + std::to_string(nodeConfig->id) + " not on the layer target");
		}
		success&= report(layerShapesCount == 2, graphName, "does not have two shapes nodes on the layer target");

		std::set<t_node_pin_id> pinIds;
		for (const NodePinConfigPtr& pinConfig : config.pinConfigs)
		{
			success&= report(pinIds.insert(pinConfig->id).second, graphName,
							 "holds pin id " + std::to_string(pinConfig->id) + " twice");
		}
		for (const NodeLinkConfigPtr& linkConfig : config.linkConfigs)
		{
			success&= report(pinIds.count(linkConfig->start_pin_id) > 0 && pinIds.count(linkConfig->end_pin_id) > 0,
							 graphName, "has link " + std::to_string(linkConfig->id) + " to a pin that does not exist");
		}
	}

	UNIT_TEST_COMPLETE()
}

bool run_compositor_surface_pass_tests()
{
	UNIT_TEST_MODULE_BEGIN("compositor_surface_pass")
	UNIT_TEST_MODULE_CALL_TEST(compositor_surface_pass_test_draw_shapes_depth_write);
	UNIT_TEST_MODULE_CALL_TEST(compositor_surface_pass_test_draw_shapes_target);
	UNIT_TEST_MODULE_CALL_TEST(compositor_surface_pass_test_draw_shapes_layer_pins);
	UNIT_TEST_MODULE_CALL_TEST(compositor_surface_pass_test_shape_select_surfaces);
	UNIT_TEST_MODULE_CALL_TEST(compositor_surface_pass_test_bundled_graphs);
	UNIT_TEST_MODULE_CALL_TEST(compositor_surface_pass_test_bundled_graphs_load);
	UNIT_TEST_MODULE_END()
}
