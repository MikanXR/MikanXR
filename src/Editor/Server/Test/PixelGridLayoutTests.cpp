// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "PixelGridLayoutTests.h"
#include "unit_test.h"

#include "Light/DMXChannelSearch.h"
#include "Light/DMXFixtureAddressing.h"
#include "Light/RGBPixelGridComponent.h"
#include "Light/RGBSpotLightComponent.h"

#include <memory>
#include <math.h>
#include <set>
#include <stdio.h>
#include <vector>

namespace
{
const eDMXPixelGridOrigin k_allOrigins[]= {
	eDMXPixelGridOrigin::upperLeft,
	eDMXPixelGridOrigin::upperRight,
	eDMXPixelGridOrigin::lowerLeft,
	eDMXPixelGridOrigin::lowerRight,
};

// CommonConfig is non-copyable, so the definitions are built on the heap
RGBPixelGridDefinitionPtr makeGrid(int columns, int rows, eDMXPixelGridOrigin origin, bool bZigZag)
{
	auto definition= std::make_shared<RGBPixelGridDefinition>();
	definition->resizeGrid(columns, rows);
	definition->setOriginPixel(origin);
	definition->setZigZag(bZigZag);
	return definition;
}

DMXChannelRange makeRange(int universe, int startChannel, int channelCount, bool bCrossesUniverses)
{
	DMXChannelRange range= {};
	range.universe= universe;
	range.startChannel= startChannel;
	range.channelCount= channelCount;
	range.bCrossesUniverses= bCrossesUniverses;
	return range;
}

// Runs the search and compares the address it finds
bool findsAddress(const std::vector<DMXChannelRange>& occupied, int channelCount, bool bMayCross, int expectedUniverse,
				  int expectedChannel)
{
	DMXChannelAddress address= {};
	if (!findFreeDMXChannelAddress(occupied, channelCount, bMayCross, address))
	{
		fprintf(stdout, "    findsAddress FAILED: no address for %d channels, expected %d/%d\n", channelCount,
				expectedUniverse, expectedChannel);
		return false;
	}

	if (address.universe != expectedUniverse || address.startChannel != expectedChannel)
	{
		fprintf(stdout, "    findsAddress FAILED: %d channels landed at %d/%d, expected %d/%d\n", channelCount,
				(int)address.universe, (int)address.startChannel, expectedUniverse, expectedChannel);
		return false;
	}

	return true;
}

bool findsNoAddress(const std::vector<DMXChannelRange>& occupied, int channelCount, bool bMayCross)
{
	DMXChannelAddress address= {};
	address.universe= 7;
	address.startChannel= 9;
	const bool bFound= findFreeDMXChannelAddress(occupied, channelCount, bMayCross, address);

	// A failed search leaves the address it was given
	return !bFound && address.universe == 7 && address.startChannel == 9;
}

const int k_allChannels= k_dmxLastUniverse * k_dmxChannelsPerUniverse;
} // namespace

bool run_pixel_grid_layout_tests()
{
	UNIT_TEST_MODULE_BEGIN("pixel_grid_layout")
	UNIT_TEST_MODULE_CALL_TEST(pixel_grid_test_mapping_is_a_bijection);
	UNIT_TEST_MODULE_CALL_TEST(pixel_grid_test_origin_and_zigzag_order);
	UNIT_TEST_MODULE_CALL_TEST(pixel_grid_test_local_geometry);
	UNIT_TEST_MODULE_CALL_TEST(dmx_channel_search_test_free_gaps);
	UNIT_TEST_MODULE_CALL_TEST(dmx_channel_search_test_universe_boundaries);
	UNIT_TEST_MODULE_CALL_TEST(dmx_channel_search_test_exhaustion);
	UNIT_TEST_MODULE_CALL_TEST(dmx_fixture_addressing_test_ranges_and_assignment);
	UNIT_TEST_MODULE_END()
}

bool pixel_grid_test_mapping_is_a_bijection()
{
	UNIT_TEST_BEGIN("every origin covers each cell exactly once and round-trips")

	const int columns= 5;
	const int rows= 3;

	for (const eDMXPixelGridOrigin origin : k_allOrigins)
	{
		for (int zigZagPass= 0; zigZagPass < 2; ++zigZagPass)
		{
			RGBPixelGridDefinitionPtr definition= makeGrid(columns, rows, origin, zigZagPass == 1);

			std::set<int> seenWireIndices;
			for (int row= 0; row < rows; ++row)
			{
				for (int col= 0; col < columns; ++col)
				{
					const int wireIndex= definition->getPixelWireIndex(col, row);

					// In range, unclaimed, and it maps back to the cell it came from
					success&= UNIT_TEST_CHECK(wireIndex >= 0 && wireIndex < columns * rows);
					success&= UNIT_TEST_CHECK(seenWireIndices.insert(wireIndex).second);

					int backCol= -1, backRow= -1;
					success&= UNIT_TEST_CHECK(definition->getPixelGridPosition(wireIndex, backCol, backRow));
					success&= UNIT_TEST_CHECK(backCol == col && backRow == row);
				}
			}

			success&= UNIT_TEST_CHECK((int)seenWireIndices.size() == columns * rows);
		}
	}

	// Out of range in either axis is refused both ways
	RGBPixelGridDefinitionPtr definition= makeGrid(columns, rows, eDMXPixelGridOrigin::upperLeft, false);
	success&= UNIT_TEST_CHECK(definition->getPixelWireIndex(-1, 0) == -1);
	success&= UNIT_TEST_CHECK(definition->getPixelWireIndex(columns, 0) == -1);
	success&= UNIT_TEST_CHECK(definition->getPixelWireIndex(0, rows) == -1);
	int outCol= 0, outRow= 0;
	success&= UNIT_TEST_CHECK(!definition->getPixelGridPosition(-1, outCol, outRow));
	success&= UNIT_TEST_CHECK(!definition->getPixelGridPosition(columns * rows, outCol, outRow));

	UNIT_TEST_COMPLETE()
}

bool pixel_grid_test_origin_and_zigzag_order()
{
	UNIT_TEST_BEGIN("origin picks the corner and zig-zag reverses odd rows")

	const int columns= 4;
	const int rows= 3;

	// Upper left with no zig-zag is the mapping projects used before the
	// layout properties existed, so old wiring must not shift
	RGBPixelGridDefinitionPtr upperLeft= makeGrid(columns, rows, eDMXPixelGridOrigin::upperLeft, false);
	for (int row= 0; row < rows; ++row)
	{
		for (int col= 0; col < columns; ++col)
		{
			success&= UNIT_TEST_CHECK(upperLeft->getPixelWireIndex(col, row) == row * columns + col);
		}
	}

	// Each origin puts its own corner first
	success&= UNIT_TEST_CHECK(upperLeft->getPixelWireIndex(0, 0) == 0);
	RGBPixelGridDefinitionPtr upperRight= makeGrid(columns, rows, eDMXPixelGridOrigin::upperRight, false);
	success&= UNIT_TEST_CHECK(upperRight->getPixelWireIndex(columns - 1, 0) == 0);
	RGBPixelGridDefinitionPtr lowerLeft= makeGrid(columns, rows, eDMXPixelGridOrigin::lowerLeft, false);
	success&= UNIT_TEST_CHECK(lowerLeft->getPixelWireIndex(0, rows - 1) == 0);
	RGBPixelGridDefinitionPtr lowerRight= makeGrid(columns, rows, eDMXPixelGridOrigin::lowerRight, false);
	success&= UNIT_TEST_CHECK(lowerRight->getPixelWireIndex(columns - 1, rows - 1) == 0);

	// Zig-zag leaves the even scan rows alone and reverses the odd ones
	RGBPixelGridDefinitionPtr zigZag= makeGrid(columns, rows, eDMXPixelGridOrigin::upperLeft, true);
	success&= UNIT_TEST_CHECK(zigZag->getPixelWireIndex(0, 0) == 0);
	success&= UNIT_TEST_CHECK(zigZag->getPixelWireIndex(columns - 1, 0) == columns - 1);
	// Row 1 runs backwards: its rightmost pixel is the first of that row
	success&= UNIT_TEST_CHECK(zigZag->getPixelWireIndex(columns - 1, 1) == columns);
	success&= UNIT_TEST_CHECK(zigZag->getPixelWireIndex(0, 1) == 2 * columns - 1);
	// Row 2 is even again
	success&= UNIT_TEST_CHECK(zigZag->getPixelWireIndex(0, 2) == 2 * columns);

	UNIT_TEST_COMPLETE()
}

bool pixel_grid_test_local_geometry()
{
	UNIT_TEST_BEGIN("pixel centres are centered on the origin and match the half extents")

	const int columns= 4;
	const int rows= 2;
	RGBPixelGridDefinitionPtr definition= makeGrid(columns, rows, eDMXPixelGridOrigin::upperLeft, false);
	definition->setPixelSizeMM(MikanVector3f(20.f, 20.f, 10.f));
	definition->setPixelSeparationMM(MikanVector2f(50.f, 40.f));

	// Columns run along +X and rows along -Y
	const glm::vec3 first= definition->getPixelLocalCenter(0, 0);
	const glm::vec3 lastCol= definition->getPixelLocalCenter(columns - 1, 0);
	const glm::vec3 lastRow= definition->getPixelLocalCenter(0, rows - 1);
	success&= UNIT_TEST_CHECK(lastCol.x > first.x);
	success&= UNIT_TEST_CHECK(lastRow.y < first.y);

	// The whole span is centered on the component origin
	success&= UNIT_TEST_CHECK(fabsf(first.x + lastCol.x) < 1e-5f);
	success&= UNIT_TEST_CHECK(fabsf(first.y + lastRow.y) < 1e-5f);
	success&= UNIT_TEST_CHECK(fabsf(first.z) < 1e-5f);

	// Separation is centre to centre, in metres
	success&= UNIT_TEST_CHECK(fabsf((lastCol.x - first.x) - (float)(columns - 1) * 0.050f) < 1e-5f);
	success&= UNIT_TEST_CHECK(fabsf((first.y - lastRow.y) - (float)(rows - 1) * 0.040f) < 1e-5f);

	// The half extents reach the outer pixels' far edges
	const glm::vec3 halfExtents= definition->getGridLocalHalfExtents();
	success&= UNIT_TEST_CHECK(fabsf(halfExtents.x - (lastCol.x + 0.010f)) < 1e-5f);
	success&= UNIT_TEST_CHECK(fabsf(halfExtents.y - (first.y + 0.010f)) < 1e-5f);
	success&= UNIT_TEST_CHECK(fabsf(halfExtents.z - 0.005f) < 1e-5f);

	// A single pixel with no separation still has the pixel's own size
	RGBPixelGridDefinitionPtr single= makeGrid(1, 1, eDMXPixelGridOrigin::upperLeft, false);
	single->setPixelSizeMM(MikanVector3f(20.f, 20.f, 10.f));
	single->setPixelSeparationMM(MikanVector2f(0.f, 0.f));
	const glm::vec3 singleExtents= single->getGridLocalHalfExtents();
	success&= UNIT_TEST_CHECK(fabsf(singleExtents.x - 0.010f) < 1e-5f && fabsf(singleExtents.y - 0.010f) < 1e-5f);

	UNIT_TEST_COMPLETE()
}

bool dmx_channel_search_test_free_gaps()
{
	UNIT_TEST_BEGIN("the channel search takes the first gap that fits")

	// Nothing in use starts where a fixture always started
	success&= UNIT_TEST_CHECK(findsAddress({}, 3, false, 1, 1));
	success&= UNIT_TEST_CHECK(findsAddress({}, 192, true, 1, 1));

	// A range of no channels occupies nothing
	success&= UNIT_TEST_CHECK(findsAddress({makeRange(1, 1, 0, false)}, 3, false, 1, 1));

	// A two channel gap at 4 and 5 is too small for three
	success&= UNIT_TEST_CHECK(findsAddress({makeRange(1, 1, 3, false), makeRange(1, 6, 3, false)}, 3, false, 1, 9));

	// A gap of exactly the wanted size is taken
	success&= UNIT_TEST_CHECK(findsAddress({makeRange(1, 1, 10, false), makeRange(1, 14, 5, false)}, 3, false, 1, 11));

	// Overlapping ranges given out of order cover channels 1 to 149 together
	const std::vector<DMXChannelRange> overlapping= {
		makeRange(1, 100, 50, false),
		makeRange(1, 1, 60, false),
		makeRange(1, 50, 60, false),
		makeRange(1, 40, 10, false),
	};
	success&= UNIT_TEST_CHECK(findsAddress(overlapping, 3, false, 1, 150));

	// A gap before the first range is used
	success&= UNIT_TEST_CHECK(findsAddress({makeRange(1, 10, 3, false)}, 3, false, 1, 1));
	success&= UNIT_TEST_CHECK(findsAddress({makeRange(1, 3, 3, false)}, 3, false, 1, 6));

	UNIT_TEST_COMPLETE()
}

bool dmx_channel_search_test_universe_boundaries()
{
	UNIT_TEST_BEGIN("a spot light stays in one universe and a grid may cross")

	// One channel left at the end of universe 1 is too few for a spot light, and
	// three are exactly enough
	success&= UNIT_TEST_CHECK(findsAddress({makeRange(1, 1, 511, false)}, 3, false, 2, 1));
	success&= UNIT_TEST_CHECK(findsAddress({makeRange(1, 1, 509, false)}, 3, false, 1, 510));

	// A grid may start in those channels and continue into universe 2
	success&= UNIT_TEST_CHECK(findsAddress({makeRange(1, 1, 511, false)}, 3, true, 1, 512));

	// A grid at universe 1 channel 400 sends 192 channels, its last 79 in
	// universe 2, so the next free channel is universe 2 channel 80
	const std::vector<DMXChannelRange> crossingGrid= {
		makeRange(1, 1, 399, false),
		makeRange(1, 400, 192, true),
	};
	success&= UNIT_TEST_CHECK(findsAddress(crossingGrid, 3, false, 2, 80));
	success&= UNIT_TEST_CHECK(findsAddress(crossingGrid, 192, true, 2, 80));

	// A spot light near the end of a universe sends only what fits there
	success&= UNIT_TEST_CHECK(findsAddress({makeRange(1, 1, 510, false), makeRange(1, 511, 3, false)}, 3, false, 2, 1));
	success&= UNIT_TEST_CHECK(findsAddress(
		{makeRange(1, 1, 510, false), makeRange(1, 511, 3, false), makeRange(2, 1, 3, false)}, 3, false, 2, 4));

	// A grid that crosses out of universe 2 blocks the start of universe 3
	success&= UNIT_TEST_CHECK(findsAddress({makeRange(1, 1, 1011, true), makeRange(2, 500, 20, true)}, 20, true, 3, 8));

	// A whole universe for a range that may not cross starts a new universe
	success&= UNIT_TEST_CHECK(findsAddress({makeRange(1, 2, 1, false)}, 512, false, 2, 1));

	UNIT_TEST_COMPLETE()
}

bool dmx_channel_search_test_exhaustion()
{
	UNIT_TEST_BEGIN("the search fails when nothing fits below the last universe")

	// Every channel of every universe in use
	success&= UNIT_TEST_CHECK(findsNoAddress({makeRange(1, 1, k_allChannels, true)}, 1, false));
	success&= UNIT_TEST_CHECK(findsNoAddress({makeRange(1, 1, k_allChannels, true)}, 1, true));

	// The last three channels of the last universe are still free
	const std::vector<DMXChannelRange> lastThreeFree= {makeRange(1, 1, k_allChannels - 3, true)};
	success&= UNIT_TEST_CHECK(findsAddress(lastThreeFree, 3, false, k_dmxLastUniverse, 510));
	success&= UNIT_TEST_CHECK(findsNoAddress(lastThreeFree, 4, false));
	success&= UNIT_TEST_CHECK(findsNoAddress(lastThreeFree, 4, true));

	// Only the last universe is free: a grid of its size fits and a larger one
	// would run past it
	const std::vector<DMXChannelRange> lastUniverseFree= {
		makeRange(1, 1, k_allChannels - k_dmxChannelsPerUniverse, true)};
	success&= UNIT_TEST_CHECK(findsAddress(lastUniverseFree, 512, true, k_dmxLastUniverse, 1));
	success&= UNIT_TEST_CHECK(findsNoAddress(lastUniverseFree, 600, true));

	// A range that may not cross never fits in more than one universe
	success&= UNIT_TEST_CHECK(findsNoAddress({}, 513, false));

	UNIT_TEST_COMPLETE()
}

bool dmx_fixture_addressing_test_ranges_and_assignment()
{
	UNIT_TEST_BEGIN("fixture ranges count what is sent and a new fixture avoids them")

	// A disabled spot light on one stage
	auto spotLight= std::make_shared<RGBSpotLightDefinition>();
	spotLight->setOwnerStageId(5);
	spotLight->setIsDisabled(true);
	spotLight->setDMXUniverse(1);
	spotLight->setDMXStartChannel(1);

	// A 10 x 20 grid on another stage, 600 channels from universe 1 channel 4
	auto grid= makeGrid(10, 20, eDMXPixelGridOrigin::upperLeft, false);
	grid->setOwnerStageId(2);
	grid->setDMXUniverse(1);
	grid->setDMXStartChannel(4);

	const DMXChannelRange spotRange= getFixtureChannelRange(*spotLight);
	success&= UNIT_TEST_CHECK(spotRange.universe == 1 && spotRange.startChannel == 1);
	success&= UNIT_TEST_CHECK(spotRange.channelCount == RGBSpotLightDefinition::k_dmxChannelCount);
	success&= UNIT_TEST_CHECK(!spotRange.bCrossesUniverses);

	const DMXChannelRange gridRange= getFixtureChannelRange(*grid);
	success&= UNIT_TEST_CHECK(gridRange.universe == 1 && gridRange.startChannel == 4);
	success&= UNIT_TEST_CHECK(gridRange.channelCount == 600);
	success&= UNIT_TEST_CHECK(gridRange.channelCount == (int)grid->getDMXChannelCount());
	success&= UNIT_TEST_CHECK(gridRange.bCrossesUniverses);

	const std::vector<DMXChannelRange> occupied= {spotRange, gridRange};

	// The grid ends at universe 2 channel 91, so a new spot light lands after it
	auto newSpotLight= std::make_shared<RGBSpotLightDefinition>();
	success&= UNIT_TEST_CHECK(assignFirstFreeDMXAddress(occupied, *newSpotLight));
	success&= UNIT_TEST_CHECK(newSpotLight->getDMXUniverse() == 2 && newSpotLight->getDMXStartChannel() == 92);

	// A new grid of the default size takes its channel count from that size
	auto newGrid= std::make_shared<RGBPixelGridDefinition>();
	success&= UNIT_TEST_CHECK(getFixtureChannelRange(*newGrid).channelCount == newGrid->getTotalChannels());
	success&= UNIT_TEST_CHECK(assignFirstFreeDMXAddress(occupied, *newGrid));
	success&= UNIT_TEST_CHECK(newGrid->getDMXUniverse() == 2 && newGrid->getDMXStartChannel() == 92);

	// With nothing free the fixture keeps the address it had
	auto stuckSpotLight= std::make_shared<RGBSpotLightDefinition>();
	stuckSpotLight->setDMXUniverse(3);
	stuckSpotLight->setDMXStartChannel(17);
	success&= UNIT_TEST_CHECK(!assignFirstFreeDMXAddress({makeRange(1, 1, k_allChannels, true)}, *stuckSpotLight));
	success&= UNIT_TEST_CHECK(stuckSpotLight->getDMXUniverse() == 3 && stuckSpotLight->getDMXStartChannel() == 17);

	UNIT_TEST_COMPLETE()
}
