// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

//-- includes -----
#include "unit_test.h"

// The PipeWire transport is the shared texture backend where PipeWire is found, so its
// sources are only in this executable there, where the build defines
// MIKAN_PIPEWIRE_TRANSPORT_AVAILABLE
#if defined(MIKAN_PIPEWIRE_TRANSPORT_AVAILABLE)

#include "PipeWire/PipeWireFormat.h"

#include <drm_fourcc.h>
#include <spa/param/video/raw.h>

//-- private functions -----
static bool pipewire_format_test_color_formats()
{
	UNIT_TEST_BEGIN("an 8-bit color buffer travels in the byte order its type names, and half float as RGBA16F")

	PipeWireVideoFormat rgbaFormat;
	PipeWireVideoFormat bgraFormat;
	PipeWireVideoFormat halfFloatFormat;
	success&= UNIT_TEST_CHECK(PipeWireFormatUtils::getColorFormat(SharedColorBufferType::RGBA32, rgbaFormat));
	success&= UNIT_TEST_CHECK(PipeWireFormatUtils::getColorFormat(SharedColorBufferType::BGRA32, bgraFormat));
	success&= UNIT_TEST_CHECK(PipeWireFormatUtils::getColorFormat(SharedColorBufferType::RGBA16F, halfFloatFormat));

	success&= UNIT_TEST_CHECK(rgbaFormat.spaFormat == SPA_VIDEO_FORMAT_RGBA);
	success&= UNIT_TEST_CHECK(rgbaFormat.drmFourcc == DRM_FORMAT_ABGR8888);
	success&= UNIT_TEST_CHECK(rgbaFormat.bytesPerPixel == 4);
	success&= UNIT_TEST_CHECK(!rgbaFormat.bIsBgra);
	success&= UNIT_TEST_CHECK(bgraFormat.spaFormat == SPA_VIDEO_FORMAT_BGRA);
	success&= UNIT_TEST_CHECK(bgraFormat.drmFourcc == DRM_FORMAT_ARGB8888);
	success&= UNIT_TEST_CHECK(bgraFormat.bytesPerPixel == 4);
	success&= UNIT_TEST_CHECK(bgraFormat.bIsBgra);

	success&= UNIT_TEST_CHECK(halfFloatFormat.spaFormat == SPA_VIDEO_FORMAT_RGBA_F16);
	success&= UNIT_TEST_CHECK(halfFloatFormat.drmFourcc == DRM_FORMAT_ABGR16161616F);
	success&= UNIT_TEST_CHECK(halfFloatFormat.bytesPerPixel == 8);

	UNIT_TEST_COMPLETE()
}

static bool pipewire_format_test_refused_formats()
{
	UNIT_TEST_BEGIN("a buffer type with no stream format is refused")

	PipeWireVideoFormat format;
	success&= UNIT_TEST_CHECK(!PipeWireFormatUtils::getColorFormat(SharedColorBufferType::NOCOLOR, format));
	success&= UNIT_TEST_CHECK(!PipeWireFormatUtils::getColorFormat(SharedColorBufferType::RGB24, format));
	success&= UNIT_TEST_CHECK(!PipeWireFormatUtils::getShadowFormat(SharedShadowBufferType::NOSHADOW, format));
	success&= UNIT_TEST_CHECK(!PipeWireFormatUtils::getShadowFormat(SharedShadowBufferType::RGB24, format));
	success&= UNIT_TEST_CHECK(!PipeWireFormatUtils::getDepthFormat(SharedDepthBufferType::NODEPTH, format));

	UNIT_TEST_COMPLETE()
}

static bool pipewire_format_test_depth_and_shadow_formats()
{
	UNIT_TEST_BEGIN("every depth type travels packed into RGBA8, and shadow mirrors color")

	const SharedDepthBufferType depthTypes[]= {SharedDepthBufferType::FLOAT_DEVICE_DEPTH,
											   SharedDepthBufferType::FLOAT_SCENE_DEPTH,
											   SharedDepthBufferType::PACK_DEPTH_RGBA};
	for (const SharedDepthBufferType depthType : depthTypes)
	{
		PipeWireVideoFormat depthFormat;
		success&= UNIT_TEST_CHECK(PipeWireFormatUtils::getDepthFormat(depthType, depthFormat));
		success&= UNIT_TEST_CHECK(depthFormat.spaFormat == SPA_VIDEO_FORMAT_RGBA);
		success&= UNIT_TEST_CHECK(depthFormat.bytesPerPixel == 4);
	}

	PipeWireVideoFormat shadowFormat;
	success&= UNIT_TEST_CHECK(PipeWireFormatUtils::getShadowFormat(SharedShadowBufferType::BGRA32, shadowFormat));
	success&= UNIT_TEST_CHECK(shadowFormat.spaFormat == SPA_VIDEO_FORMAT_BGRA);
	success&= UNIT_TEST_CHECK(PipeWireFormatUtils::getShadowFormat(SharedShadowBufferType::RGBA16F, shadowFormat));
	success&= UNIT_TEST_CHECK(shadowFormat.spaFormat == SPA_VIDEO_FORMAT_RGBA_F16);

	UNIT_TEST_COMPLETE()
}

//-- public interface -----
bool run_pipewire_format_unit_tests()
{
	UNIT_TEST_MODULE_BEGIN("pipewire_format")
	UNIT_TEST_MODULE_CALL_TEST(pipewire_format_test_color_formats);
	UNIT_TEST_MODULE_CALL_TEST(pipewire_format_test_refused_formats);
	UNIT_TEST_MODULE_CALL_TEST(pipewire_format_test_depth_and_shadow_formats);
	UNIT_TEST_MODULE_END()
}

#else // !defined(MIKAN_PIPEWIRE_TRANSPORT_AVAILABLE)

bool run_pipewire_format_unit_tests()
{
	fprintf(stdout, "[pipewire_format]\n");
	fprintf(stdout, "  skipped - the PipeWire transport is built where PipeWire is found\n");
	return true;
}

#endif // defined(MIKAN_PIPEWIRE_TRANSPORT_AVAILABLE)
