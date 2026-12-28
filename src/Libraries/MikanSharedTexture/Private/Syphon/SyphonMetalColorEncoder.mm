// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "SyphonMetalColorEncoder.h"

#include "SharedTextureLogger.h"

#include <string>

namespace
{
// The target's sRGB format applies the transfer as the pass writes, so the shader copies
NSString* const k_encodeColorShaderSource= @R"(
#include <metal_stdlib>
using namespace metal;

struct VertexOut
{
	float4 position [[position]];
};

// One triangle that covers the target
vertex VertexOut encodeColorVertex(uint vertexId [[vertex_id]])
{
	const float2 corner= float2((vertexId << 1) & 2, vertexId & 2);

	VertexOut out;
	out.position= float4(corner * 2.0 - 1.0, 0.0, 1.0);
	return out;
}

fragment float4 encodeColorFragment(VertexOut in [[stage_in]], texture2d<float> linearTexture [[texture(0)]])
{
	return linearTexture.read(uint2(in.position.xy));
}
)";
} // namespace

SyphonMetalColorEncoder::SyphonMetalColorEncoder(SharedTextureLogger& logger) : m_logger(logger) {}

bool SyphonMetalColorEncoder::init(id<MTLDevice> device)
{
	m_device= device;

	NSError* error= nil;
	id<MTLLibrary> library= [device newLibraryWithSource:k_encodeColorShaderSource options:nil error:&error];
	if (library == nil)
	{
		m_logger.log(SharedTextureLogLevel::error,
					 std::string("SyphonMetalColorEncoder: the encode shader did not compile: ")
						 + error.localizedDescription.UTF8String);
		return false;
	}

	MTLRenderPipelineDescriptor* descriptor= [MTLRenderPipelineDescriptor new];
	descriptor.label= @"Mikan color encode";
	descriptor.vertexFunction= [library newFunctionWithName:@"encodeColorVertex"];
	descriptor.fragmentFunction= [library newFunctionWithName:@"encodeColorFragment"];
	descriptor.colorAttachments[0].pixelFormat= MTLPixelFormatBGRA8Unorm_sRGB;

	m_pipelineState= [device newRenderPipelineStateWithDescriptor:descriptor error:&error];
	if (m_pipelineState == nil)
	{
		m_logger.log(SharedTextureLogLevel::error, std::string("SyphonMetalColorEncoder: no pipeline for the encode pass: ")
													   + error.localizedDescription.UTF8String);
		return false;
	}

	return true;
}

id<MTLTexture> SyphonMetalColorEncoder::encodeTexture(id<MTLTexture> linearTexture, id<MTLCommandBuffer> commandBuffer)
{
	if (m_pipelineState == nil || linearTexture == nil || commandBuffer == nil)
		return nil;

	if (m_targetTexture == nil || m_targetTexture.width != linearTexture.width
		|| m_targetTexture.height != linearTexture.height)
	{
		MTLTextureDescriptor* descriptor=
			[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm_sRGB
															   width:linearTexture.width
															  height:linearTexture.height
														   mipmapped:NO];
		// The stored texels are read back through the linear twin of the format
		descriptor.usage= MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead | MTLTextureUsagePixelFormatView;
		descriptor.storageMode= MTLStorageModePrivate;
		m_targetTexture= [m_device newTextureWithDescriptor:descriptor];
		if (m_targetTexture == nil)
			return nil;
	}

	MTLRenderPassDescriptor* renderPass= [MTLRenderPassDescriptor renderPassDescriptor];
	renderPass.colorAttachments[0].texture= m_targetTexture;
	renderPass.colorAttachments[0].loadAction= MTLLoadActionDontCare;
	renderPass.colorAttachments[0].storeAction= MTLStoreActionStore;

	id<MTLRenderCommandEncoder> encoder= [commandBuffer renderCommandEncoderWithDescriptor:renderPass];
	encoder.label= @"Mikan color encode";
	[encoder setRenderPipelineState:m_pipelineState];
	[encoder setFragmentTexture:linearTexture atIndex:0];
	[encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
	[encoder endEncoding];

	return m_targetTexture;
}
