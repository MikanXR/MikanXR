// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "VideoTextureNodeTests.h"
#include "unit_test.h"

#include "Nodes/VideoTextureNode.h"

#include <string>

bool run_video_texture_node_tests()
{
	UNIT_TEST_MODULE_BEGIN("video_texture_node")
	UNIT_TEST_MODULE_CALL_TEST(video_texture_node_test_upscale_filter_round_trip);
	UNIT_TEST_MODULE_CALL_TEST(video_texture_node_test_upscale_filter_defaults_to_bicubic);
	UNIT_TEST_MODULE_END()
}

bool video_texture_node_test_upscale_filter_round_trip()
{
	UNIT_TEST_BEGIN("the node config round-trips its upscale filter")

	const eVideoUpscaleFilter filters[]= {eVideoUpscaleFilter::bilinear, eVideoUpscaleFilter::bicubic};
	for (eVideoUpscaleFilter filter : filters)
	{
		VideoTextureNodeConfig config;
		config.upscaleFilter= filter;

		const configuru::Config pt= config.writeToJSON();
		success&= UNIT_TEST_CHECK(pt.has_key("upscale_filter"));

		// Starts at the other value, so a read that does nothing fails
		VideoTextureNodeConfig restored;
		restored.upscaleFilter=
			filter == eVideoUpscaleFilter::bilinear ? eVideoUpscaleFilter::bicubic : eVideoUpscaleFilter::bilinear;
		restored.readFromJSON(pt);
		success&= UNIT_TEST_CHECK(restored.upscaleFilter == filter);
	}

	UNIT_TEST_COMPLETE()
}

bool video_texture_node_test_upscale_filter_defaults_to_bicubic()
{
	UNIT_TEST_BEGIN("a node config with no upscale filter, or an unknown one, reads bicubic")

	VideoTextureNodeConfig config;
	config.upscaleFilter= eVideoUpscaleFilter::bilinear;

	// The base node keys stay, since the base reader requires its pin arrays
	configuru::Config bare= config.writeToJSON();
	bare.erase("upscale_filter");
	VideoTextureNodeConfig defaults;
	defaults.upscaleFilter= eVideoUpscaleFilter::bilinear;
	defaults.readFromJSON(bare);
	success&= UNIT_TEST_CHECK(defaults.upscaleFilter == eVideoUpscaleFilter::bicubic);

	configuru::Config unknown= config.writeToJSON();
	unknown["upscale_filter"]= std::string("lanczos");
	VideoTextureNodeConfig fallback;
	fallback.upscaleFilter= eVideoUpscaleFilter::bilinear;
	fallback.readFromJSON(unknown);
	success&= UNIT_TEST_CHECK(fallback.upscaleFilter == eVideoUpscaleFilter::bicubic);

	UNIT_TEST_COMPLETE()
}
