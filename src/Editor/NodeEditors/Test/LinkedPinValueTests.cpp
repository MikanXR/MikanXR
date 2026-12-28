// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "LinkedPinValueTests.h"
#include "RecordingShader.h"
#include "unit_test.h"

#include "MkMaterial.h"
#include "NodeEditorState.h"
#include "Graphs/NodeEvaluator.h"
#include "Graphs/NodeGraph.h"
#include "Nodes/ApplyMaterialNode.h"
#include "Nodes/DrawLayerNode.h"
#include "Nodes/DrawShapeMeshNode.h"
#include "Nodes/MaterialNode.h"
#include "Nodes/TimeNode.h"
#include "Pins/FloatPin.h"
#include "Pins/NodeLink.h"
#include "Pins/PropertyPin.h"
#include "Properties/GraphMaterialProperty.h"

#include <configuru.hpp>

#include <cmath>
#include <cstdio>
#include <string>

// The nodes are built in a plain node graph, which creates no GL resources. The
// clock tests add the dynamic pin a material would have added. The load tests give
// the node a material on a recording shader with one float uniform, held by a
// material property that needs no window to hold it.

namespace LinkedPinValueTestsLocal
{
const char* k_pinName= "u_amount";
const float k_typedValue= 0.25f;

// The material every material property in these graphs holds, a program with the one float uniform.
// A material holds its program weakly, so the program is kept here beside it.
MkMaterialConstPtr getFloatUniformMaterial()
{
	static std::shared_ptr<RecordingShader> s_shader;
	static MkMaterialConstPtr s_material;
	if (!s_material)
	{
		s_shader= std::make_shared<RecordingShader>();
		s_shader->addUniform(k_pinName, eUniformSemantic::floatParam);
		s_material= std::make_shared<MkMaterial>("linked_pin_value", s_shader);
	}
	return s_material;
}

// A material property that holds the test material in place of one loaded from a .mat through a window's shader cache
class FloatUniformMaterialProperty : public GraphMaterialProperty
{
public:
	FloatUniformMaterialProperty() { m_materialResource= getFloatUniformMaterial(); }
};

using FloatUniformMaterialPropertyFactory=
	TypedGraphPropertyFactory<FloatUniformMaterialProperty, GraphMaterialPropertyConfig>;

NodeGraphPtr makeGraph()
{
	auto graph= std::make_shared<NodeGraph>();
	graph->addPropertyFactory<FloatUniformMaterialPropertyFactory>();
	graph->addNodeFactory<MaterialNodeFactory>();
	graph->addNodeFactory<TimeNodeFactory>();
	graph->addNodeFactory<ApplyMaterialNodeFactory>();
	graph->addNodeFactory<DrawLayerNodeFactory>();
	graph->addNodeFactory<DrawShapeMeshNodeFactory>();
	return graph;
}

// Runs the clock on by deltaSeconds and has the linked pin read it, as evaluating the node's inputs does
void tickClock(NodePtr clock, FloatPinPtr linkedPin, float deltaSeconds)
{
	NodeEvaluator evaluator;
	evaluator.setDeltaSeconds(deltaSeconds);
	clock->evaluateNode(evaluator);
	linkedPin->copyValueFromSourcePin();
}

// The value the snapshot saved for the node's float pin, NaN when it saved none
float savedFloatDefault(const configuru::Config& snapshot, int nodeId)
{
	for (const configuru::Config& node : snapshot["nodes"].as_array())
	{
		if (node["id"].as_integer<int>() == nodeId && node.has_key("float_defaults")
			&& node["float_defaults"].has_key(k_pinName))
			return node["float_defaults"][k_pinName].as_float();
	}
	return std::nanf("");
}

// The node's float pin in the snapshot loaded into a fresh graph, null when the load fails
FloatPinPtr loadFloatPin(const configuru::Config& snapshot, int nodeId)
{
	NodeGraphPtr graph= makeGraph();
	NodeGraphConfig config;
	config.readFromJSON(snapshot);
	if (!config.postReadFromJSON(graph) || !graph->loadFromConfig(config))
		return FloatPinPtr();

	NodePtr node= graph->getNodeById(nodeId);
	if (!node)
		return FloatPinPtr();
	for (NodePinPtr pin : node->getInputPins())
	{
		if (pin->getName() == k_pinName)
			return std::dynamic_pointer_cast<FloatPin>(pin);
	}
	return FloatPinPtr();
}

bool report(bool bOk, const char* nodeClass, const char* what)
{
	if (!bOk)
	{
		fprintf(stdout, "    FAILED: %s %s\n", nodeClass, what);
	}
	return bOk;
}

// A clock linked into the node's material pin feeds the live value, while the
// graph saves the typed one
template <class t_node_class>
bool checkClockLinkedPin()
{
	const char* nodeClass= t_node_class::k_nodeClassName.c_str();
	bool bOk= true;

	NodeGraphPtr graph= makeGraph();
	NodeEditorState editorState;
	editorState.nodeGraph= graph;
	std::shared_ptr<TimeNode> clock= graph->createTypedNode<TimeNode>(editorState);
	std::shared_ptr<t_node_class> node= graph->createTypedNode<t_node_class>(editorState);
	if (!report(clock && node, nodeClass, "could not be created"))
		return false;

	FloatPinPtr clockPin= clock->template getFirstPinOfType<FloatPin>(eNodePinDirection::OUTPUT);
	FloatPinPtr amountPin= node->template addPin<FloatPin>(k_pinName, eNodePinDirection::INPUT);
	amountPin->setIsDynamicPin(true);
	amountPin->setValue(k_typedValue);
	NodeLinkPtr link= graph->createLink(clockPin->getId(), amountPin->getId());
	if (!report(link != nullptr, nodeClass, "could not be linked to a clock"))
		return false;

	// A link whose source has not been read yet feeds the typed value
	bOk&= report(amountPin->getValue() == k_typedValue, nodeClass, "feeds a link's value before reading it");

	// The live value feeds the node, the typed value is saved
	tickClock(clock, amountPin, 1.5f);
	bOk&= report(amountPin->getValue() == 1.5f, nodeClass, "does not feed the clock's value");
	bOk&= report(amountPin->getDefaultValue() == k_typedValue, nodeClass, "lost its typed value to the clock");
	const std::string firstSnapshot= graph->saveToSnapshotString();
	const configuru::Config firstConfig= graph->saveToSnapshotConfig();
	bOk&= report(savedFloatDefault(firstConfig, node->getId()) == k_typedValue, nodeClass,
				 "saved a value other than the typed one");

	// Another clock value saves the same graph
	tickClock(clock, amountPin, 2.f);
	bOk&= report(amountPin->getValue() == 3.5f, nodeClass, "does not follow the clock");
	bOk&= report(graph->saveToSnapshotString() == firstSnapshot, nodeClass, "saves differently as the clock runs");

	// A loaded graph keeps the link and starts from the typed value
	FloatPinPtr loadedPin= loadFloatPin(firstConfig, node->getId());
	bOk&= report(loadedPin != nullptr && loadedPin->hasAnyConnectedLinks(), nodeClass, "lost its linked pin on load");
	if (loadedPin)
	{
		bOk&= report(loadedPin->getValue() == k_typedValue && loadedPin->getDefaultValue() == k_typedValue, nodeClass,
					 "loads a value other than the typed one");
	}

	// Deleting the link brings the typed value back
	graph->deleteLinkById(link->getId());
	bOk&= report(amountPin->getValue() == k_typedValue, nodeClass, "kept the clock's value once unlinked");

	// A link deleted and another made before the new source is read feeds the typed value
	link= graph->createLink(clockPin->getId(), amountPin->getId());
	tickClock(clock, amountPin, 1.f);
	bOk&= report(amountPin->getValue() == 4.5f, nodeClass, "does not feed a relinked clock");
	graph->deleteLinkById(link->getId());
	std::shared_ptr<TimeNode> otherClock= graph->createTypedNode<TimeNode>(editorState);
	FloatPinPtr otherClockPin= otherClock->template getFirstPinOfType<FloatPin>(eNodePinDirection::OUTPUT);
	graph->createLink(otherClockPin->getId(), amountPin->getId());
	bOk&= report(amountPin->getValue() == k_typedValue, nodeClass,
				 "feeds the deleted link's value before reading the new one");

	// A link replaced in place does the same
	tickClock(otherClock, amountPin, 0.5f);
	bOk&= report(amountPin->getValue() == 0.5f, nodeClass, "does not feed the other clock");
	graph->createLink(clockPin->getId(), amountPin->getId());
	bOk&= report(amountPin->getValue() == k_typedValue, nodeClass,
				 "feeds the replaced link's value before reading the new one");

	return bOk;
}
// A node whose material reaches it through a link saves the value typed into the
// material's float uniform pin, and loads that value back
template <class t_node_class>
bool checkMaterialPinLoad()
{
	const char* nodeClass= t_node_class::k_nodeClassName.c_str();
	bool bOk= true;

	NodeGraphPtr graph= makeGraph();
	NodeEditorState editorState;
	editorState.nodeGraph= graph;
	auto materialProperty= graph->createTypedProperty<FloatUniformMaterialProperty>();
	std::shared_ptr<MaterialNode> materialNode= graph->createTypedNode<MaterialNode>(editorState);
	std::shared_ptr<t_node_class> node= graph->createTypedNode<t_node_class>(editorState);
	if (!report(materialProperty && materialNode && node, nodeClass, "could not be created"))
		return false;
	materialNode->setMaterialSource(materialProperty);

	PropertyPinPtr materialOutPin= materialNode->getFirstPinOfType<PropertyPin>(eNodePinDirection::OUTPUT);
	PropertyPinPtr materialInPin= node->template getFirstPinOfType<PropertyPin>(eNodePinDirection::INPUT);
	if (!report(materialOutPin && materialInPin, nodeClass, "has no material pin"))
		return false;
	NodeLinkPtr link= graph->createLink(materialOutPin->getId(), materialInPin->getId());
	if (!report(link != nullptr, nodeClass, "could not be linked to the material"))
		return false;

	FloatPinPtr amountPin;
	for (NodePinPtr pin : node->getInputPins())
	{
		if (pin->getName() == k_pinName)
			amountPin= std::dynamic_pointer_cast<FloatPin>(pin);
	}
	if (!report(amountPin != nullptr, nodeClass, "made no pin for the material's float uniform"))
		return false;
	amountPin->setValue(k_typedValue);

	const configuru::Config firstConfig= graph->saveToSnapshotConfig();
	bOk&= report(savedFloatDefault(firstConfig, node->getId()) == k_typedValue, nodeClass,
				 "saved a value other than the typed one");

	// The loaded node has rebuilt its pins from the material and still holds the typed value
	NodeGraphPtr loadedGraph= makeGraph();
	NodeGraphConfig config;
	config.readFromJSON(firstConfig);
	if (!report(config.postReadFromJSON(loadedGraph) && loadedGraph->loadFromConfig(config), nodeClass,
				"failed to load"))
		return false;
	FloatPinPtr loadedPin;
	NodePtr loadedNode= loadedGraph->getNodeById(node->getId());
	if (loadedNode)
	{
		for (NodePinPtr pin : loadedNode->getInputPins())
		{
			if (pin->getName() == k_pinName)
				loadedPin= std::dynamic_pointer_cast<FloatPin>(pin);
		}
	}
	if (!report(loadedPin != nullptr, nodeClass, "lost the material's float uniform pin on load"))
		return false;
	bOk&= report(loadedPin->getValue() == k_typedValue && loadedPin->getDefaultValue() == k_typedValue, nodeClass,
				 "loads a value other than the typed one");

	// A second snapshot of the loaded graph saves the typed value again
	bOk&= report(savedFloatDefault(loadedGraph->saveToSnapshotConfig(), node->getId()) == k_typedValue, nodeClass,
				 "saves a value other than the typed one once loaded");

	return bOk;
}
} // namespace LinkedPinValueTestsLocal

using namespace LinkedPinValueTestsLocal;

bool linked_pin_value_test_apply_material()
{
	UNIT_TEST_BEGIN("an apply material node's linked float pin feeds the clock and saves the typed value")
	success&= UNIT_TEST_CHECK(checkClockLinkedPin<ApplyMaterialNode>());
	UNIT_TEST_COMPLETE()
}

bool linked_pin_value_test_draw_layer()
{
	UNIT_TEST_BEGIN("a draw layer node's linked float pin feeds the clock and saves the typed value")
	success&= UNIT_TEST_CHECK(checkClockLinkedPin<DrawLayerNode>());
	UNIT_TEST_COMPLETE()
}

bool linked_pin_value_test_draw_shape_mesh()
{
	UNIT_TEST_BEGIN("a draw shape mesh node's linked float pin feeds the clock and saves the typed value")
	success&= UNIT_TEST_CHECK(checkClockLinkedPin<DrawShapeMeshNode>());
	UNIT_TEST_COMPLETE()
}

bool linked_pin_value_test_apply_material_load()
{
	UNIT_TEST_BEGIN("an apply material node loads the value typed into its material's float uniform pin")
	success&= UNIT_TEST_CHECK(checkMaterialPinLoad<ApplyMaterialNode>());
	UNIT_TEST_COMPLETE()
}

bool linked_pin_value_test_draw_layer_load()
{
	UNIT_TEST_BEGIN("a draw layer node loads the value typed into its material's float uniform pin")
	success&= UNIT_TEST_CHECK(checkMaterialPinLoad<DrawLayerNode>());
	UNIT_TEST_COMPLETE()
}

bool linked_pin_value_test_draw_shape_mesh_load()
{
	UNIT_TEST_BEGIN("a draw shape mesh node loads the value typed into its material's float uniform pin")
	success&= UNIT_TEST_CHECK(checkMaterialPinLoad<DrawShapeMeshNode>());
	UNIT_TEST_COMPLETE()
}

bool run_linked_pin_value_tests()
{
	UNIT_TEST_MODULE_BEGIN("linked_pin_value")
	UNIT_TEST_MODULE_CALL_TEST(linked_pin_value_test_apply_material);
	UNIT_TEST_MODULE_CALL_TEST(linked_pin_value_test_draw_layer);
	UNIT_TEST_MODULE_CALL_TEST(linked_pin_value_test_draw_shape_mesh);
	UNIT_TEST_MODULE_CALL_TEST(linked_pin_value_test_apply_material_load);
	UNIT_TEST_MODULE_CALL_TEST(linked_pin_value_test_draw_layer_load);
	UNIT_TEST_MODULE_CALL_TEST(linked_pin_value_test_draw_shape_mesh_load);
	UNIT_TEST_MODULE_END()
}
