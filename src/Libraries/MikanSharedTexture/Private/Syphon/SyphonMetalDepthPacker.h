// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "SharedTextureWriter.h"

#import <Metal/Metal.h>

class SharedTextureLogger;

/// Packs a Metal client's float depth texture into the 8-bit four-channel encoding every
/// depth buffer travels in. Device depth is linearized as Direct3D's is, since Metal's
/// depth range is also 0 to 1.
class SyphonMetalDepthPacker
{
public:
	SyphonMetalDepthPacker(SharedTextureLogger& logger, SharedDepthBufferType depthBufferType);

	bool init(id<MTLDevice> device);

	/// Encodes the pass that packs the depth texture onto the command buffer. Returns the
	/// texture the pass draws into, which holds the packed depth once the buffer has run.
	id<MTLTexture> packDepthTexture(id<MTLTexture> depthTexture, id<MTLCommandBuffer> commandBuffer, float zNear,
									float zFar);

	id<MTLTexture> getPackedDepthTexture() const { return m_packedTexture; }

private:
	id<MTLRenderPipelineState> getPipelineState(MTLPixelFormat depthPixelFormat);

	SharedTextureLogger& m_logger;
	const bool m_bIsSceneDepth;

	id<MTLDevice> m_device= nil;
	id<MTLLibrary> m_library= nil;
	// A depth format is read through a depth texture type and a color format through a
	// color one, so each has a pipeline of its own
	id<MTLRenderPipelineState> m_depthFormatPipelineState= nil;
	id<MTLRenderPipelineState> m_colorFormatPipelineState= nil;
	id<MTLTexture> m_packedTexture= nil;
};
