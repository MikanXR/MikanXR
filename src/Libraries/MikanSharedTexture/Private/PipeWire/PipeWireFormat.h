// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "SharedTextureWriter.h"

#include <stdint.h>

/// How one shared buffer type travels as a PipeWire video stream. The same pixel layout
/// is named twice, since a memory buffer is negotiated by its SPA video format and a
/// DMA-BUF is imported by its DRM fourcc.
struct PipeWireVideoFormat
{
	uint32_t spaFormat= 0; // enum spa_video_format
	uint32_t drmFourcc= 0;
	uint32_t bytesPerPixel= 0;
	// Whether the bytes run B, G, R, A in place of R, G, B, A
	bool bIsBgra= false;
};

namespace PipeWireFormatUtils
{
// An 8-bit buffer travels in the byte order its type names, so a writer that can copy a
// client's image as stored sends the bytes the client rendered
bool getColorFormat(SharedColorBufferType bufferType, PipeWireVideoFormat& outFormat);
bool getShadowFormat(SharedShadowBufferType bufferType, PipeWireVideoFormat& outFormat);
// Every depth type travels packed into RGBA8, float depth having been packed by the writer
bool getDepthFormat(SharedDepthBufferType bufferType, PipeWireVideoFormat& outFormat);
} // namespace PipeWireFormatUtils
