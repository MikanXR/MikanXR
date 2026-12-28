// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "ScriptHttpRouteTests.h"
#include "unit_test.h"

#include "ScriptHttpRouteTable.h"

#include <stdio.h>
#include <string>

namespace
{
ScriptHttpRouteTable makeRouteTestTable()
{
	ScriptHttpRouteTable table;
	table.addRoute(ScriptHttpRoute{"gift_sub", 101, "GiftSub"});
	table.addRoute(ScriptHttpRoute{"compositor/desk_camera", 202, "DeskCamera"});
	return table;
}

bool tablesEqual(const ScriptHttpRouteTable& a, const ScriptHttpRouteTable& b)
{
	if (a.getRouteCount() != b.getRouteCount())
		return false;

	for (size_t i= 0; i < a.getRouteCount(); ++i)
	{
		if (!(a.getRoutes()[i] == b.getRoutes()[i]))
			return false;
	}

	return true;
}
} // namespace

bool run_script_http_route_tests()
{
	UNIT_TEST_MODULE_BEGIN("script_http_route")
	UNIT_TEST_MODULE_CALL_TEST(script_http_route_test_valid_route_names);
	UNIT_TEST_MODULE_CALL_TEST(script_http_route_test_add_set_remove);
	UNIT_TEST_MODULE_CALL_TEST(script_http_route_test_json_round_trip);
	UNIT_TEST_MODULE_CALL_TEST(script_http_route_test_json_string_round_trip);
	UNIT_TEST_MODULE_CALL_TEST(script_http_route_test_malformed_entries);
	UNIT_TEST_MODULE_END()
}

bool script_http_route_test_valid_route_names()
{
	UNIT_TEST_BEGIN("isValidRoute accepts a plain segmented path and rejects malformed ones")

	success&= UNIT_TEST_CHECK(ScriptHttpRouteTable::isValidRoute("gift_sub"));
	success&= UNIT_TEST_CHECK(ScriptHttpRouteTable::isValidRoute("compositor/desk_camera"));

	success&= UNIT_TEST_CHECK(!ScriptHttpRouteTable::isValidRoute(""));
	success&= UNIT_TEST_CHECK(!ScriptHttpRouteTable::isValidRoute("/x"));
	success&= UNIT_TEST_CHECK(!ScriptHttpRouteTable::isValidRoute("x/"));
	success&= UNIT_TEST_CHECK(!ScriptHttpRouteTable::isValidRoute("a b"));
	success&= UNIT_TEST_CHECK(!ScriptHttpRouteTable::isValidRoute("a//b"));

	UNIT_TEST_COMPLETE()
}

bool script_http_route_test_add_set_remove()
{
	UNIT_TEST_BEGIN("add/set/remove keep the table free of duplicate and out-of-range routes")

	ScriptHttpRouteTable table;
	success&= UNIT_TEST_CHECK(table.addRoute(ScriptHttpRoute{"a", 1, "A"}));
	success&= UNIT_TEST_CHECK(table.addRoute(ScriptHttpRoute{"b", 2, "B"}));
	success&= UNIT_TEST_CHECK(table.addRoute(ScriptHttpRoute{"c", 3, "C"}));
	success&= UNIT_TEST_CHECK(table.getRouteCount() == 3);

	// A duplicate route name is refused
	success&= UNIT_TEST_CHECK(!table.addRoute(ScriptHttpRoute{"a", 4, "A2"}));
	success&= UNIT_TEST_CHECK(table.getRouteCount() == 3);

	// Renaming index 0 to an existing route collides
	success&= UNIT_TEST_CHECK(!table.setRoute(0, ScriptHttpRoute{"b", 1, "A"}));

	// Renaming index 0 to a fresh route succeeds
	success&= UNIT_TEST_CHECK(table.setRoute(0, ScriptHttpRoute{"a2", 1, "A"}));
	success&= UNIT_TEST_CHECK(table.findRouteIndex("a2") == 0);
	success&= UNIT_TEST_CHECK(table.findRouteIndex("a") == -1);

	// Remove the middle entry
	success&= UNIT_TEST_CHECK(table.removeRoute(1));
	success&= UNIT_TEST_CHECK(table.getRouteCount() == 2);
	success&= UNIT_TEST_CHECK(table.findRouteIndex("b") == -1);
	success&= UNIT_TEST_CHECK(table.findRouteIndex("c") == 1);

	// Out-of-range operations are refused
	success&= UNIT_TEST_CHECK(!table.removeRoute(5));
	success&= UNIT_TEST_CHECK(!table.setRoute(5, ScriptHttpRoute{"d", 5, "D"}));

	UNIT_TEST_COMPLETE()
}

bool script_http_route_test_json_round_trip()
{
	UNIT_TEST_BEGIN("table round-trips through writeToJSON / readFromJSON")

	const ScriptHttpRouteTable source= makeRouteTestTable();
	success&= UNIT_TEST_CHECK(source.getRouteCount() == 2);

	ScriptHttpRouteTable restored;
	restored.readFromJSON(source.writeToJSON());
	success&= UNIT_TEST_CHECK(tablesEqual(source, restored));

	UNIT_TEST_COMPLETE()
}

bool script_http_route_test_json_string_round_trip()
{
	UNIT_TEST_BEGIN("single-line JSON text round-trips")

	const ScriptHttpRouteTable source= makeRouteTestTable();
	const std::string text= source.toJsonString();

	// One line, since the transaction log and the automation protocol carry it as one value
	success&= UNIT_TEST_CHECK(text.find('\n') == std::string::npos);

	ScriptHttpRouteTable restored;
	success&= UNIT_TEST_CHECK(restored.fromJsonString(text));
	success&= UNIT_TEST_CHECK(tablesEqual(source, restored));

	// An empty table is still a valid array
	ScriptHttpRouteTable empty;
	success&= UNIT_TEST_CHECK(empty.toJsonString() == "[]");
	success&= UNIT_TEST_CHECK(restored.fromJsonString("[]") && restored.empty());

	UNIT_TEST_COMPLETE()
}

bool script_http_route_test_malformed_entries()
{
	UNIT_TEST_BEGIN("malformed text is rejected and bad entries are skipped")

	ScriptHttpRouteTable table= makeRouteTestTable();

	// A parse failure is refused and the table stays untouched
	success&= UNIT_TEST_CHECK(!table.fromJsonString("not json"));
	success&= UNIT_TEST_CHECK(tablesEqual(table, makeRouteTestTable()));

	// A non-object element, an entry missing route, an entry with an invalid
	// route, and a duplicate route are skipped, the good entry survives
	const std::string mixed= "[{\"route\": \"good\", \"script_component_id\": 7, \"function\": \"Good\"},"
							 " 12,"
							 " {\"script_component_id\": 8, \"function\": \"Missing\"},"
							 " {\"route\": \"/bad\", \"script_component_id\": 9, \"function\": \"Bad\"},"
							 " {\"route\": \"good\", \"script_component_id\": 10, \"function\": \"Dup\"}]";
	success&= UNIT_TEST_CHECK(table.fromJsonString(mixed));
	success&= UNIT_TEST_CHECK(table.getRouteCount() == 1);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}
	success&= UNIT_TEST_CHECK((table.getRoutes()[0] == ScriptHttpRoute{"good", 7, "Good"}));

	UNIT_TEST_COMPLETE()
}
