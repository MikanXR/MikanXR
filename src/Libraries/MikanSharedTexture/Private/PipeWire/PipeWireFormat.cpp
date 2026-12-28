// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "PipeWireFormat.h"

#include <drm_fourcc.h>
#include <spa/param/video/raw.h>

namespace
{
PipeWireVideoFormat makeRgba8Format()
{
	PipeWireVideoFormat format;
	format.spaFormat= SPA_VIDEO_FORMAT_RGBA;
	format.drmFourcc= DRM_FORMAT_ABGR8888;
	format.bytesPerPixel= 4;
	return format;
}

PipeWireVideoFormat makeBgra8Format()
{
	PipeWireVideoFormat format;
	format.spaFormat= SPA_VIDEO_FORMAT_BGRA;
	format.drmFourcc= DRM_FORMAT_ARGB8888;
	format.bytesPerPixel= 4;
	format.bIsBgra= true;
	return format;
}

PipeWireVideoFormat makeRgba16fFormat()
{
	PipeWireVideoFormat format;
	format.spaFormat= SPA_VIDEO_FORMAT_RGBA_F16;
	format.drmFourcc= DRM_FORMAT_ABGR16161616F;
	format.bytesPerPixel= 8;
	return format;
}
} // namespace

namespace PipeWireFormatUtils
{
bool getColorFormat(SharedColorBufferType bufferType, PipeWireVideoFormat& outFormat)
{
	switch (bufferType)
	{
	case SharedColorBufferType::RGBA32:
		outFormat= makeRgba8Format();
		return true;
	case SharedColorBufferType::BGRA32:
		outFormat= makeBgra8Format();
		return true;
	case SharedColorBufferType::RGBA16F:
		outFormat= makeRgba16fFormat();
		return true;
	default:
		return false;
	}
}

bool getShadowFormat(SharedShadowBufferType bufferType, PipeWireVideoFormat& outFormat)
{
	switch (bufferType)
	{
	case SharedShadowBufferType::RGBA32:
		outFormat= makeRgba8Format();
		return true;
	case SharedShadowBufferType::BGRA32:
		outFormat= makeBgra8Format();
		return true;
	case SharedShadowBufferType::RGBA16F:
		outFormat= makeRgba16fFormat();
		return true;
	default:
		return false;
	}
}

bool getDepthFormat(SharedDepthBufferType bufferType, PipeWireVideoFormat& outFormat)
{
	switch (bufferType)
	{
	case SharedDepthBufferType::FLOAT_DEVICE_DEPTH:
	case SharedDepthBufferType::FLOAT_SCENE_DEPTH:
	case SharedDepthBufferType::PACK_DEPTH_RGBA:
		outFormat= makeRgba8Format();
		return true;
	default:
		return false;
	}
}
} // namespace PipeWireFormatUtils
