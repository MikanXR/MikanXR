// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "ScriptVariablePersistenceTests.h"
#include "unit_test.h"

#include "CommonConfig.h"
#include "MikanVariantTypes.h"
#include "MulticastDelegate.h"
#include "Script/ScriptComponent.h"
#include "ScriptVariableTable.h"

#include <memory>
#include <set>
#include <stdio.h>
#include <string>

namespace
{
// MulticastDelegate binds member functions rather than lambdas, so the listener
// has to be an object instead of a capture.
struct ScriptVariableChangeListener
{
	int notificationCount= 0;
	std::set<std::string> changedProperties;

	void onPropertyChanged(CommonConfigPtr configPtr, const ConfigPropertyChangeSet& changedPropertySet)
	{
		notificationCount++;
		for (const std::string& propertyName : changedPropertySet.getSet())
			changedProperties.insert(propertyName);
	}
};

ScriptVariableTable makeTestTable()
{
	ScriptVariableTable table;
	table.set("enabled", MikanVariant(true));
	table.set("num_rows", MikanVariant(-3));
	table.set("cone_angle", MikanVariant(27.5f));
	table.set("light_prefix", MikanVariant(std::string("gen_light_")));
	table.set("origin_offset", MikanVariant(MikanVector3f{-1.5f, 0.25f, 2.125f}));
	table.setComponentReference("parent_stage", "StageComponent", 1008);
	return table;
}

bool tablesEqual(const ScriptVariableTable& a, const ScriptVariableTable& b)
{
	if (a.getAll().size() != b.getAll().size())
		return false;

	for (const auto& [name, entry] : a.getAll())
	{
		ScriptVariable other;
		if (!b.getEntry(name, other) || !ScriptVariableTable::variantsEqual(entry.value, other.value)
			|| entry.componentClass != other.componentClass)
		{
			return false;
		}
	}

	return true;
}

ScriptComponentPtr makeScriptComponent()
{
	auto component= std::make_shared<ScriptComponent>(MikanObjectWeakPtr());
	component->setDefinition(std::make_shared<ScriptDefinition>());
	return component;
}
} // namespace

bool run_script_variable_persistence_tests()
{
	UNIT_TEST_MODULE_BEGIN("script_variable_persistence")
	UNIT_TEST_MODULE_CALL_TEST(script_variable_test_table_json_round_trip);
	UNIT_TEST_MODULE_CALL_TEST(script_variable_test_json_string_round_trip);
	UNIT_TEST_MODULE_CALL_TEST(script_variable_test_malformed_entries);
	UNIT_TEST_MODULE_CALL_TEST(script_variable_test_definition_round_trip);
	UNIT_TEST_MODULE_CALL_TEST(script_variable_test_component_property_round_trip);
	UNIT_TEST_MODULE_CALL_TEST(script_variable_test_notifications);
	UNIT_TEST_MODULE_CALL_TEST(script_variable_test_component_references);
	UNIT_TEST_MODULE_END()
}

bool script_variable_test_table_json_round_trip()
{
	UNIT_TEST_BEGIN("table round-trips every supported type through JSON")

	const ScriptVariableTable source= makeTestTable();
	success&= UNIT_TEST_CHECK(source.getAll().size() == 6);

	ScriptVariableTable restored;
	restored.readFromJSON(source.writeToJSON());
	success&= UNIT_TEST_CHECK(tablesEqual(source, restored));

	// The typed lookup must reject a type mismatch on a present name
	MikanVariant value;
	success&=
		UNIT_TEST_CHECK(restored.getOfType("num_rows", MikanVariantType::INT, value) && value.getIntValue() == -3);
	success&= UNIT_TEST_CHECK(!restored.getOfType("num_rows", MikanVariantType::FLOAT, value));

	UNIT_TEST_COMPLETE()
}

bool script_variable_test_json_string_round_trip()
{
	UNIT_TEST_BEGIN("single-line JSON text round-trips")

	const ScriptVariableTable source= makeTestTable();
	const std::string text= source.toJsonString();

	// One line, since the transaction log and the automation protocol carry it as one value
	success&= UNIT_TEST_CHECK(text.find('\n') == std::string::npos);

	ScriptVariableTable restored;
	success&= UNIT_TEST_CHECK(restored.fromJsonString(text));
	success&= UNIT_TEST_CHECK(tablesEqual(source, restored));

	// An empty table is still a valid object
	ScriptVariableTable empty;
	success&= UNIT_TEST_CHECK(empty.toJsonString() == "{}");
	success&= UNIT_TEST_CHECK(restored.fromJsonString("{}") && restored.empty());

	UNIT_TEST_COMPLETE()
}

bool script_variable_test_malformed_entries()
{
	UNIT_TEST_BEGIN("malformed text is rejected and bad entries are skipped")

	ScriptVariableTable table= makeTestTable();

	// The guard test perturbs a string by appending _guard; the table must stay intact
	success&= UNIT_TEST_CHECK(!table.fromJsonString("{}_guard"));
	success&= UNIT_TEST_CHECK(!table.fromJsonString("[1, 2, 3]"));
	success&= UNIT_TEST_CHECK(tablesEqual(table, makeTestTable()));

	// An unknown type, a type/value mismatch, and a bare value are skipped, the
	// rest of the entries survive
	const std::string mixed= "{\"good\": {\"type\": \"int\", \"value\": 7},"
							 " \"unknown\": {\"type\": \"quat\", \"value\": 1},"
							 " \"mismatch\": {\"type\": \"vec3\", \"value\": 4},"
							 " \"bare\": 12}";
	success&= UNIT_TEST_CHECK(table.fromJsonString(mixed));
	success&= UNIT_TEST_CHECK(table.getAll().size() == 1);
	MikanVariant value;
	success&= UNIT_TEST_CHECK(table.get("good", value) && value.value_type == MikanVariantType::INT
							  && value.getIntValue() == 7);

	// Unsupported types never enter the table
	success&= UNIT_TEST_CHECK(!table.set("bad", MikanVariant(MikanQuatf{1.f, 0.f, 0.f, 0.f})));

	UNIT_TEST_COMPLETE()
}

bool script_variable_test_definition_round_trip()
{
	UNIT_TEST_BEGIN("definition keeps the script path and the variables together")

	ScriptDefinition source;
	source.setScriptPath(std::filesystem::path("scripts/generate_lights.lua"));
	source.setScriptVariables(makeTestTable());

	ScriptDefinition restored;
	restored.readFromJSON(source.writeToJSON());

	success&= UNIT_TEST_CHECK(restored.getScriptPath() == source.getScriptPath());
	success&= UNIT_TEST_CHECK(tablesEqual(restored.getScriptVariables(), makeTestTable()));

	// A definition with no variables writes no key and reads back empty
	ScriptDefinition bare;
	ScriptDefinition bareRestored;
	bareRestored.setScriptVariables(makeTestTable());
	bareRestored.readFromJSON(bare.writeToJSON());
	success&= UNIT_TEST_CHECK(bareRestored.getScriptVariables().empty());

	UNIT_TEST_COMPLETE()
}

bool script_variable_test_component_property_round_trip()
{
	UNIT_TEST_BEGIN("script_variables property re-applies its own text")

	ScriptComponentPtr source= makeScriptComponent();
	source->getScriptDefinition()->setScriptVariables(makeTestTable());

	MikanVariant text;
	success&= UNIT_TEST_CHECK(source->getPropertyValue(ScriptDefinition::k_scriptVariablesPropertyId, text));
	success&= UNIT_TEST_CHECK(text.value_type == MikanVariantType::STRING);

	ScriptComponentPtr target= makeScriptComponent();
	success&= UNIT_TEST_CHECK(target->setPropertyValue(ScriptDefinition::k_scriptVariablesPropertyId, text));
	success&= UNIT_TEST_CHECK(tablesEqual(target->getScriptDefinition()->getScriptVariables(), makeTestTable()));

	// Malformed text and a non-string value are both refused
	success&= UNIT_TEST_CHECK(!target->setPropertyValue(ScriptDefinition::k_scriptVariablesPropertyId,
														MikanVariant(std::string("{}_guard"))));
	success&=
		UNIT_TEST_CHECK(!target->setPropertyValue(ScriptDefinition::k_scriptVariablesPropertyId, MikanVariant(3)));
	success&= UNIT_TEST_CHECK(tablesEqual(target->getScriptDefinition()->getScriptVariables(), makeTestTable()));

	UNIT_TEST_COMPLETE()
}

bool script_variable_test_notifications()
{
	UNIT_TEST_BEGIN("variable writes notify exactly script_variables")

	ScriptComponentPtr component= makeScriptComponent();
	ScriptDefinitionPtr definition= component->getScriptDefinition();

	ScriptVariableChangeListener listener;
	definition->OnPropertyChanged+= MakeDelegate(&listener, &ScriptVariableChangeListener::onPropertyChanged);

	// A single variable write
	success&= UNIT_TEST_CHECK(component->setScriptVariable("num_rows", MikanVariant(4)));
	success&= UNIT_TEST_CHECK(listener.notificationCount == 1);
	success&= UNIT_TEST_CHECK(listener.changedProperties
							  == std::set<std::string>{ScriptDefinition::k_scriptVariablesPropertyId});

	// The same value again is a no-op
	success&= UNIT_TEST_CHECK(component->setScriptVariable("num_rows", MikanVariant(4)));
	success&= UNIT_TEST_CHECK(listener.notificationCount == 1);

	// An unsupported type is refused before reaching the definition
	success&= UNIT_TEST_CHECK(!component->setScriptVariable("bad", MikanVariant(MikanQuatf{1.f, 0.f, 0.f, 0.f})));
	success&= UNIT_TEST_CHECK(listener.notificationCount == 1);

	// The whole-table property write notifies once
	MikanVariant text(std::string("{\"cone_angle\": {\"type\": \"float\", \"value\": 12.5}}"));
	success&= UNIT_TEST_CHECK(component->setPropertyValue(ScriptDefinition::k_scriptVariablesPropertyId, text));
	success&= UNIT_TEST_CHECK(listener.notificationCount == 2);
	success&= UNIT_TEST_CHECK(listener.changedProperties
							  == std::set<std::string>{ScriptDefinition::k_scriptVariablesPropertyId});

	// The store interface adopts a default only when nothing of that type is stored
	MikanVariant stored;
	success&= UNIT_TEST_CHECK(!definition->getScriptVariableOfType("cone_angle", MikanVariantType::INT, stored));
	success&= UNIT_TEST_CHECK(definition->getScriptVariableOfType("cone_angle", MikanVariantType::FLOAT, stored)
							  && stored.getFloatValue() == 12.5f);

	definition->OnPropertyChanged-= MakeDelegate(&listener, &ScriptVariableChangeListener::onPropertyChanged);

	UNIT_TEST_COMPLETE()
}

bool script_variable_test_component_references()
{
	UNIT_TEST_BEGIN("component references keep their class through writes and JSON")

	ScriptVariableTable table;
	success&= UNIT_TEST_CHECK(table.setComponentReference("parent_stage", "StageComponent", 1008));

	// The class is exact: another class or a plain lookup does not match
	MikanComponentID id= INVALID_MIKAN_ID;
	success&= UNIT_TEST_CHECK(table.getComponentId("parent_stage", "StageComponent", id) && id == 1008);
	success&= UNIT_TEST_CHECK(!table.getComponentId("parent_stage", "SceneComponent", id));
	MikanVariant plain;
	success&= UNIT_TEST_CHECK(!table.getOfType("parent_stage", MikanVariantType::INT, plain));

	// An id write through the plain path keeps the class
	success&= UNIT_TEST_CHECK(table.set("parent_stage", MikanVariant(1049)));
	ScriptVariable entry;
	success&= UNIT_TEST_CHECK(table.getEntry("parent_stage", entry) && entry.componentClass == "StageComponent"
							  && entry.value.getIntValue() == 1049);
	success&= UNIT_TEST_CHECK(!table.set("parent_stage", MikanVariant(1049)));
	success&= UNIT_TEST_CHECK(!table.setComponentReference("parent_stage", "StageComponent", 1049));

	// JSON carries the class; an entry without one is skipped
	const std::string text= table.toJsonString();
	success&= UNIT_TEST_CHECK(text.find("\"class\":\"StageComponent\"") != std::string::npos);
	ScriptVariableTable restored;
	success&= UNIT_TEST_CHECK(restored.fromJsonString(text) && tablesEqual(table, restored));
	success&= UNIT_TEST_CHECK(restored.fromJsonString("{\"bad\": {\"type\": \"component\", \"value\": 3}}")
							  && restored.empty());

	// The definition store adopts none only when nothing of that class is stored
	ScriptComponentPtr component= makeScriptComponent();
	ScriptDefinitionPtr definition= component->getScriptDefinition();
	ScriptVariableChangeListener listener;
	definition->OnPropertyChanged+= MakeDelegate(&listener, &ScriptVariableChangeListener::onPropertyChanged);

	definition->setScriptComponentVariable("parent_stage", "StageComponent", INVALID_MIKAN_ID);
	success&= UNIT_TEST_CHECK(listener.notificationCount == 1);
	definition->setScriptComponentVariable("parent_stage", "StageComponent", INVALID_MIKAN_ID);
	success&= UNIT_TEST_CHECK(listener.notificationCount == 1);
	success&= UNIT_TEST_CHECK(definition->getScriptComponentVariable("parent_stage", "StageComponent", id)
							  && id == INVALID_MIKAN_ID);
	success&= UNIT_TEST_CHECK(!definition->getScriptComponentVariable("parent_stage", "CameraComponent", id));
	success&= UNIT_TEST_CHECK(listener.changedProperties
							  == std::set<std::string>{ScriptDefinition::k_scriptVariablesPropertyId});

	definition->OnPropertyChanged-= MakeDelegate(&listener, &ScriptVariableChangeListener::onPropertyChanged);

	UNIT_TEST_COMPLETE()
}
