// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "ProjectLegacyNamesTests.h"
#include "unit_test.h"

#include "Properties/GraphTextureSourceProperty.h"
#include "ProjectConfig.h"
#include "RemoteSharedTextureSourceComponent.h"
#include "RemoteSharedTextureSourceSystem.h"

#include <configuru.hpp>

#include <string>

namespace ProjectLegacyNamesTestsInternal
{
const char* const k_currentSystemKey= "RemoteSharedTextureSourceSystem";
const char* const k_currentPoolKey= "RemoteSharedTextureSourceComponentPool";
const char* const k_legacySystemKey= "RemoteSpoutTextureSourceSystem";
const char* const k_legacyPoolKey= "RemoteSpoutTextureSourceComponentPool";

const char* const k_lobbySecret= "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

const char* const k_legacyProject= R"({
	"persistentIDAllocator": { "next_id": 1012 },
	"RemoteSpoutTextureSourceSystem": { "RemoteSpoutTextureSourceComponentPool": { "component_definitions": [
		{ "component_id": 1007, "component_name": "SRC_1007", "max_bitrate_kbps": 4500, "force_relay": true,
		  "keep_invitation_open": true, "held_lobby_code": "26XKZ35J", "lobby_secret": "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef" } ] } }
})";
} // namespace ProjectLegacyNamesTestsInternal

using namespace ProjectLegacyNamesTestsInternal;

bool project_legacy_names_test_remote_spout_project()
{
	UNIT_TEST_BEGIN("a project saved with Remote Spout sources reads them and writes the current names")
	ProjectConfig projectConfig;
	projectConfig.readFromJSON(configuru::parse_string(k_legacyProject, configuru::JSON, "legacy"));

	const auto& definitions= projectConfig.remoteSharedConfig->getAllDefinitions();
	success&= definitions.size() == 1;
	if (success)
	{
		const RemoteSharedTextureSourceDefinitionPtr definition= definitions[0];
		success&= definition->getComponentId() == 1007;
		success&= definition->getComponentName() == "SRC_1007";
		success&= definition->getHeldLobbyCode() == "26XKZ35J";
		success&= definition->getLobbySecret() == k_lobbySecret;
	}

	const configuru::Config savedJson= projectConfig.writeToJSON();
	success&= !savedJson.has_key(k_legacySystemKey);
	success&= savedJson.has_key(k_currentSystemKey);
	if (success)
	{
		const configuru::Config& systemJson= savedJson[k_currentSystemKey];
		success&= !systemJson.has_key(k_legacyPoolKey);
		success&= systemJson.has_key(k_currentPoolKey);
		if (success)
		{
			const configuru::Config& savedDefinitions= systemJson[k_currentPoolKey]["component_definitions"];
			success&= savedDefinitions.array_size() == 1;
			success&= savedDefinitions[0].get_or<int>("component_id", -1) == 1007;
			success&= savedDefinitions[0].get_or<std::string>("held_lobby_code", "") == "26XKZ35J";
			success&= savedDefinitions[0].get_or<int>("max_bitrate_kbps", -1) == 4500;
			success&= savedDefinitions[0].get_or<bool>("force_relay", false);
			success&= savedDefinitions[0].get_or<bool>("keep_invitation_open", false);
		}
	}

	// What was saved reads back the same
	ProjectConfig reloadedConfig;
	reloadedConfig.readFromJSON(savedJson);
	success&= reloadedConfig.remoteSharedConfig->getAllDefinitions().size() == 1;
	UNIT_TEST_COMPLETE()
}

bool project_legacy_names_test_current_names_win()
{
	UNIT_TEST_BEGIN("a project that holds the current names is read from those alone")
	ProjectConfig projectConfig;
	projectConfig.readFromJSON(configuru::parse_string(R"({
		"RemoteSharedTextureSourceSystem": { "RemoteSharedTextureSourceComponentPool": { "component_definitions": [
			{ "component_id": 1001, "component_name": "SRC_1001" } ] } },
		"RemoteSpoutTextureSourceSystem": { "RemoteSpoutTextureSourceComponentPool": { "component_definitions": [
			{ "component_id": 1002, "component_name": "SRC_1002" } ] } }
	})",
													   configuru::JSON, "both"));

	const auto& definitions= projectConfig.remoteSharedConfig->getAllDefinitions();
	success&= definitions.size() == 1;
	success&= success && definitions[0]->getComponentId() == 1001;
	UNIT_TEST_COMPLETE()
}

bool project_legacy_names_test_graph_property_type()
{
	UNIT_TEST_BEGIN("a graph texture source property saved as remote_spout reads as a Remote Shared source")
	GraphTextureSourcePropertyConfig propertyConfig;
	propertyConfig.readFromJSON(configuru::parse_string(
		R"({ "texture_source_type": "remote_spout", "texture_source_name": "SRC_1007" })", configuru::JSON, "legacy"));
	success&= propertyConfig.textureSourceType == eTextureSourceType::remoteShared;
	success&= propertyConfig.textureSourceName == "SRC_1007";

	const configuru::Config savedJson= propertyConfig.writeToJSON();
	success&= savedJson.get_or<std::string>("texture_source_type", "") == "remote_shared";

	GraphTextureSourcePropertyConfig reloadedConfig;
	reloadedConfig.readFromJSON(savedJson);
	success&= reloadedConfig.textureSourceType == eTextureSourceType::remoteShared;
	UNIT_TEST_COMPLETE()
}

bool run_project_legacy_names_tests()
{
	UNIT_TEST_MODULE_BEGIN("project_legacy_names")
	UNIT_TEST_MODULE_CALL_TEST(project_legacy_names_test_remote_spout_project);
	UNIT_TEST_MODULE_CALL_TEST(project_legacy_names_test_current_names_win);
	UNIT_TEST_MODULE_CALL_TEST(project_legacy_names_test_graph_property_type);
	UNIT_TEST_MODULE_END()
}
