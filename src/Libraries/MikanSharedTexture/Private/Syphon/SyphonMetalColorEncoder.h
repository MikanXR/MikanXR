// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#import <Metal/Metal.h>

class SharedTextureLogger;

/// Draws a Metal client's half float color texture into an 8-bit one with the sRGB transfer
/// applied. A surface carries 8 bits a channel, and 8-bit color is sRGB encoded where half
/// float color is linear.
class SyphonMetalColorEncoder
{
public:
	SyphonMetalColorEncoder(SharedTextureLogger& logger);

	bool init(id<MTLDevice> device);

	/// Encodes the pass onto the command buffer. Returns the texture the pass draws into,
	/// an sRGB format whose stored texels are the encoded picture once the buffer has run.
	id<MTLTexture> encodeTexture(id<MTLTexture> linearTexture, id<MTLCommandBuffer> commandBuffer);

private:
	SharedTextureLogger& m_logger;

	id<MTLDevice> m_device= nil;
	id<MTLRenderPipelineState> m_pipelineState= nil;
	id<MTLTexture> m_targetTexture= nil;
};
