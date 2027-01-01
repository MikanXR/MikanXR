// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "OutputDefinitionTests.h"
#include "SpoutOutputComponent.h"
#include "unit_test.h"

bool output_definition_test_spout_height_round_trips();
bool output_definition_test_spout_height_missing_reads_zero();

bool run_output_definition_tests()
{
	UNIT_TEST_MODULE_BEGIN("output_definition")
	UNIT_TEST_MODULE_CALL_TEST(output_definition_test_spout_height_round_trips);
	UNIT_TEST_MODULE_CALL_TEST(output_definition_test_spout_height_missing_reads_zero);
	UNIT_TEST_MODULE_END()
}

bool output_definition_test_spout_height_round_trips()
{
	UNIT_TEST_BEGIN("a Spout output's height round-trips through JSON")

	SpoutOutputDefinition source;
	source.setSpoutOutputHeight(1080);
	const configuru::Config serialized= source.writeToJSON();

	SpoutOutputDefinition restored;
	restored.readFromJSON(serialized);
	success&= UNIT_TEST_CHECK(restored.getSpoutOutputHeight() == 1080);

	UNIT_TEST_COMPLETE()
}

bool output_definition_test_spout_height_missing_reads_zero()
{
	UNIT_TEST_BEGIN("a Spout output saved without a height keeps the video size")

	SpoutOutputDefinition source;
	source.setSpoutOutputHeight(1080);
	configuru::Config serialized= source.writeToJSON();
	success&= UNIT_TEST_CHECK(serialized.has_key(SpoutOutputDefinition::k_spoutOutputHeightPropertyId));
	serialized.erase(SpoutOutputDefinition::k_spoutOutputHeightPropertyId);

	SpoutOutputDefinition restored;
	restored.readFromJSON(serialized);
	success&= UNIT_TEST_CHECK(restored.getSpoutOutputHeight() == 0);

	UNIT_TEST_COMPLETE()
}
