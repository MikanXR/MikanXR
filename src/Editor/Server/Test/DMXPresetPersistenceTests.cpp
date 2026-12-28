// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "DMXPresetPersistenceTests.h"
#include "unit_test.h"

#include "CommonConfig.h"
#include "Light/DMXPresetComponent.h"
#include "MikanVariantTypes.h"
#include "MulticastDelegate.h"

#include <memory>
#include <set>
#include <stdio.h>
#include <string>
#include <vector>

namespace
{
// MulticastDelegate binds member functions rather than lambdas, so the listener
// has to be an object instead of a capture.
struct DMXPresetChangeListener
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

DMXPresetDefinition::FixtureValueMap makeTestValues()
{
	DMXPresetDefinition::FixtureValueMap values;
	values[1223]= {255, 0, 128};
	values[1091]= {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
	return values;
}

DMXPresetComponentPtr makePresetComponent()
{
	auto component= std::make_shared<DMXPresetComponent>(MikanObjectWeakPtr());
	component->setDefinition(std::make_shared<DMXPresetDefinition>());
	return component;
}
} // namespace

bool run_dmx_preset_persistence_tests()
{
	UNIT_TEST_MODULE_BEGIN("dmx_preset_persistence")
	UNIT_TEST_MODULE_CALL_TEST(dmx_preset_test_json_round_trip);
	UNIT_TEST_MODULE_CALL_TEST(dmx_preset_test_property_round_trip);
	UNIT_TEST_MODULE_CALL_TEST(dmx_preset_test_channel_range_writes);
	UNIT_TEST_MODULE_END()
}

bool dmx_preset_test_json_round_trip()
{
	UNIT_TEST_BEGIN("definition round-trips fixtures of different lengths through JSON")

	DMXPresetDefinition source;
	source.setGroupId(1257);
	source.setAllFixtureValues(makeTestValues());

	DMXPresetDefinition restored;
	restored.readFromJSON(source.writeToJSON());

	success&= UNIT_TEST_CHECK(restored.getGroupId() == 1257);
	success&= UNIT_TEST_CHECK(restored.getFixtureValues() == makeTestValues());

	// A definition with no fixtures reads back empty
	DMXPresetDefinition bare;
	DMXPresetDefinition bareRestored;
	bareRestored.setAllFixtureValues(makeTestValues());
	bareRestored.readFromJSON(bare.writeToJSON());
	success&= UNIT_TEST_CHECK(bareRestored.getFixtureValues().empty());

	UNIT_TEST_COMPLETE()
}

bool dmx_preset_test_property_round_trip()
{
	UNIT_TEST_BEGIN("preset_data property re-applies its own text")

	DMXPresetComponentPtr source= makePresetComponent();
	source->getDMXPresetDefinition()->setAllFixtureValues(makeTestValues());

	MikanVariant text;
	success&= UNIT_TEST_CHECK(source->getPropertyValue(DMXPresetDefinition::k_presetDataPropertyId, text));
	success&= UNIT_TEST_CHECK(text.value_type == MikanVariantType::STRING);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}
	success&= UNIT_TEST_CHECK(std::string(text.getUtf8Value()).find('\n') == std::string::npos);

	DMXPresetComponentPtr target= makePresetComponent();
	success&= UNIT_TEST_CHECK(target->setPropertyValue(DMXPresetDefinition::k_presetDataPropertyId, text));
	success&= UNIT_TEST_CHECK(target->getDMXPresetDefinition()->getFixtureValues() == makeTestValues());

	// The flat client views line up: ids in map order, one count per id, bytes concatenated
	MikanVariant fixtureIds, channelCounts, channelData;
	success&= UNIT_TEST_CHECK(target->getPropertyValue(DMXPresetComponent::k_fixtureIdsPropertyId, fixtureIds)
							  && target->getPropertyValue(DMXPresetComponent::k_channelCountsPropertyId, channelCounts)
							  && target->getPropertyValue(DMXPresetComponent::k_channelDataPropertyId, channelData));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}
	success&= UNIT_TEST_CHECK(fixtureIds.getIntArrayValue().size() == 2 && fixtureIds.getIntArrayValue()[0] == 1091);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}
	success&= UNIT_TEST_CHECK(channelCounts.getIntArrayValue().size() == 2 && channelCounts.getIntArrayValue()[0] == 12
							  && channelCounts.getIntArrayValue()[1] == 3);
	success&=
		UNIT_TEST_CHECK(channelData.getUByteArrayValue().size() == 15 && channelData.getUByteArrayValue()[12] == 255);

	// Malformed text and a non-string value are refused without touching the table
	success&= UNIT_TEST_CHECK(!target->setPropertyValue(DMXPresetDefinition::k_presetDataPropertyId,
														MikanVariant(std::string("{\"fixtures\":[]}_guard"))));
	success&= UNIT_TEST_CHECK(!target->setPropertyValue(DMXPresetDefinition::k_presetDataPropertyId, MikanVariant(3)));
	success&= UNIT_TEST_CHECK(target->getDMXPresetDefinition()->getFixtureValues() == makeTestValues());

	UNIT_TEST_COMPLETE()
}

bool dmx_preset_test_channel_range_writes()
{
	UNIT_TEST_BEGIN("channel range writes grow slices and notify exactly preset_data")

	DMXPresetComponentPtr component= makePresetComponent();
	DMXPresetDefinitionPtr definition= component->getDMXPresetDefinition();

	DMXPresetChangeListener listener;
	definition->OnPropertyChanged+= MakeDelegate(&listener, &DMXPresetChangeListener::onPropertyChanged);

	// A write past the end grows the slice with zeros
	definition->setFixtureChannelRange(1223, 3, {7, 8, 9});
	std::vector<uint8_t> values;
	success&= UNIT_TEST_CHECK(definition->getFixtureValues(1223, values)
							  && (values == std::vector<uint8_t>{0, 0, 0, 7, 8, 9}));
	success&= UNIT_TEST_CHECK(listener.notificationCount == 1);
	success&= UNIT_TEST_CHECK(listener.changedProperties
							  == std::set<std::string>{DMXPresetDefinition::k_presetDataPropertyId});

	// The same bytes again are a no-op
	definition->setFixtureChannelRange(1223, 3, {7, 8, 9});
	success&= UNIT_TEST_CHECK(listener.notificationCount == 1);

	// A write inside the slice keeps its length
	definition->setFixtureChannelRange(1223, 0, {255});
	success&= UNIT_TEST_CHECK(definition->getFixtureValues(1223, values)
							  && (values == std::vector<uint8_t>{255, 0, 0, 7, 8, 9}));
	success&= UNIT_TEST_CHECK(listener.notificationCount == 2);

	// Removing an absent fixture does not notify; removing a present one does
	success&= UNIT_TEST_CHECK(!definition->removeFixtureValues(42));
	success&= UNIT_TEST_CHECK(definition->removeFixtureValues(1223) && (listener.notificationCount == 3));

	definition->OnPropertyChanged-= MakeDelegate(&listener, &DMXPresetChangeListener::onPropertyChanged);

	UNIT_TEST_COMPLETE()
}
