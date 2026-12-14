#include "CompositorSurfacePassTests.h"
#include "unit_test.h"

#include "PathUtils.h"
#include "Nodes/DrawShapesNode.h"
#include "Nodes/ShapeSelectNode.h"

#include <configuru.hpp>

#include <cstdio>
#include <map>
#include <string>
#include <vector>

// The bundled graphs are read as files rather than loaded, since loading a graph creates its GL resources,
// which needs a window.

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

	// The node feeding the named input pin, -1 when nothing does
	int sourceNodeOfInput(int nodeId, const std::string& pinName) const
	{
		const int pinId= findPin(nodeId, "input", pinName);
		auto it= m_linkStarts.find(pinId);
		if (it == m_linkStarts.end())
			return -1;
		return m_pins.at(it->second)["owner_node_id"].as_integer<int>();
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

bool report(bool bOk, const std::string& graphName, const std::string& what)
{
	if (!bOk)
	{
		fprintf(stdout, "    FAILED: %s %s\n", graphName.c_str(), what.c_str());
	}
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
		"client color layer")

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
		if (!report(chain.size() >= 6, graphName, "has no flow chain"))
		{
			success= false;
			continue;
		}

		// The chain ends with the client color layer, the client's depth written, the shape shadow over that depth
		// and its multiply layer, then the surfaces drawn
		const int surfaceDrawId= chain[chain.size() - 1];
		const int shadowLayerId= chain[chain.size() - 2];
		const int shapeShadowId= chain[chain.size() - 3];
		const int writeDepthId= chain[chain.size() - 4];
		const int clientLayerId= chain[chain.size() - 5];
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

		int lastLayerId= -1;
		for (int nodeId : chain)
		{
			if (index.nodeClass(nodeId) == "DrawLayerNode")
				lastLayerId= nodeId;
		}
		success&= report(lastLayerId == shadowLayerId, graphName, "draws a layer after the surface pass");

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

		// Every other shapes pass leaves surfaces to the surface pass
		for (int nodeId : chain)
		{
			if (nodeId == surfaceDrawId || index.nodeClass(nodeId) != "DrawShapesNode")
				continue;

			const configuru::Config* select= index.findNode(index.sourceNodeOfInput(nodeId, "shapes"));
			success&= report(select && !select->get_or<bool>("enable_surface_shapes", true), graphName,
							 "draws surfaces in a shapes pass under the client");
		}
	}

	UNIT_TEST_COMPLETE()
}

bool run_compositor_surface_pass_tests()
{
	UNIT_TEST_MODULE_BEGIN("compositor_surface_pass")
	UNIT_TEST_MODULE_CALL_TEST(compositor_surface_pass_test_draw_shapes_depth_write);
	UNIT_TEST_MODULE_CALL_TEST(compositor_surface_pass_test_shape_select_surfaces);
	UNIT_TEST_MODULE_CALL_TEST(compositor_surface_pass_test_bundled_graphs);
	UNIT_TEST_MODULE_END()
}
