// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "OutputFrameSizeTests.h"
#include "OutputFrameSize.h"
#include "unit_test.h"

bool output_frame_size_test_height_keeps_aspect();
bool output_frame_size_test_source_size_kept();
bool output_frame_size_test_composite_takes_larger();

bool run_output_frame_size_tests()
{
	UNIT_TEST_MODULE_BEGIN("output_frame_size")
	UNIT_TEST_MODULE_CALL_TEST(output_frame_size_test_height_keeps_aspect);
	UNIT_TEST_MODULE_CALL_TEST(output_frame_size_test_source_size_kept);
	UNIT_TEST_MODULE_CALL_TEST(output_frame_size_test_composite_takes_larger);
	UNIT_TEST_MODULE_END()
}

bool output_frame_size_test_height_keeps_aspect()
{
	UNIT_TEST_BEGIN("a height gives the frame of that height at the source's aspect ratio, both dimensions even")

	int width= 0, height= 0;

	// 16:9 up and down
	success&= OutputFrameSize::computeFrameSizeForHeight(1280, 720, 1080, width, height);
	success&= width == 1920 && height == 1080;
	success&= OutputFrameSize::computeFrameSizeForHeight(2560, 1440, 1080, width, height);
	success&= width == 1920 && height == 1080;

	// 4:3 keeps its own shape rather than filling a 16:9 frame
	success&= OutputFrameSize::computeFrameSizeForHeight(640, 480, 1080, width, height);
	success&= width == 1440 && height == 1080;

	// A width that does not come out whole is rounded, then made even
	success&= OutputFrameSize::computeFrameSizeForHeight(1000, 562, 720, width, height);
	success&= width == 1280 && height == 720;

	// An odd height is made even too
	success&= OutputFrameSize::computeFrameSizeForHeight(1280, 720, 1081, width, height);
	success&= width == 1920 && height == 1080;

	// The height is held to the range a frame can be built at
	success&= OutputFrameSize::computeFrameSizeForHeight(1280, 720, 100000, width, height);
	success&= height == OutputFrameSize::k_maxFrameHeight && width == 7680;
	success&= OutputFrameSize::computeFrameSizeForHeight(1280, 720, 1, width, height);
	success&= height == OutputFrameSize::k_minFrameHeight;

	UNIT_TEST_COMPLETE()
}

bool output_frame_size_test_source_size_kept()
{
	UNIT_TEST_BEGIN("no height, or the source's own, keeps the source size untouched")

	int width= 0, height= 0;

	success&= OutputFrameSize::computeFrameSizeForHeight(1280, 720, 0, width, height);
	success&= width == 1280 && height == 720;

	// An odd source size is not made even when nothing asks for another size
	success&= OutputFrameSize::computeFrameSizeForHeight(1279, 719, 0, width, height);
	success&= width == 1279 && height == 719;
	success&= OutputFrameSize::computeFrameSizeForHeight(1279, 719, 719, width, height);
	success&= width == 1279 && height == 719;

	// A source with no size has no frame
	success&= !OutputFrameSize::computeFrameSizeForHeight(0, 720, 1080, width, height);
	success&= width == 0 && height == 0;

	UNIT_TEST_COMPLETE()
}

bool output_frame_size_test_composite_takes_larger()
{
	UNIT_TEST_BEGIN("the composite is the video's size unless an output asks for a taller picture")

	int width= 0, height= 0;

	// Nothing asked
	success&= OutputFrameSize::computeCompositeSize(1280, 720, 0, width, height);
	success&= width == 1280 && height == 720;

	// A taller request raises it
	success&= OutputFrameSize::computeCompositeSize(1280, 720, 1080, width, height);
	success&= width == 1920 && height == 1080;

	// A shorter one does not lower it: the output scales the composite down itself
	success&= OutputFrameSize::computeCompositeSize(2560, 1440, 1080, width, height);
	success&= width == 2560 && height == 1440;

	success&= !OutputFrameSize::computeCompositeSize(0, 0, 1080, width, height);

	UNIT_TEST_COMPLETE()
}
