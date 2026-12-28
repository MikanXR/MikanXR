// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "SyphonMetalDepthPacker.h"

#include "SharedTextureLogger.h"

#include <string>

namespace
{
struct PackDepthUniforms
{
	float zNear= 0.f;
	float zFar= 0.f;
	int32_t bIsSceneDepth= 0;
	int32_t padding= 0;
};

NSString* const k_packDepthShaderSource= @R"(
#include <metal_stdlib>
using namespace metal;

struct PackDepthUniforms
{
	float zNear;
	float zFar;
	int bIsSceneDepth;
	int padding;
};

struct VertexOut
{
	float4 position [[position]];
};

// One triangle that covers the target
vertex VertexOut packDepthVertex(uint vertexId [[vertex_id]])
{
	const float2 corner= float2((vertexId << 1) & 2, vertexId & 2);

	VertexOut out;
	out.position= float4(corner * 2.0 - 1.0, 0.0, 1.0);
	return out;
}

static float4 packDepth(float depth, constant PackDepthUniforms& uniforms)
{
	const float zNear= uniforms.zNear;
	const float zFar= uniforms.zFar;

	// Device depth runs 0 to 1 between the planes, and scene depth is already eye space
	float eyeDepth= depth;
	if (uniforms.bIsSceneDepth == 0)
	{
		eyeDepth= zNear * zFar / (zFar - depth * (zFar - zNear));
	}

	// Normalized between the near and far planes, as the editor's depth mask is, so a client
	// surface and a stencil at one distance compare equal. 1.0 does not encode.
	const float zNorm= min((eyeDepth - zNear) / (zFar - zNear), 0.999999);

	// https://aras-p.info/blog/2009/07/30/encoding-floats-to-rgba-the-final/
	float4 encodedValue= fract(float4(1.0, 255.0, 65025.0, 16581375.0) * zNorm);
	encodedValue-= encodedValue.yzww * float4(1.0 / 255.0, 1.0 / 255.0, 1.0 / 255.0, 0.0);
	return encodedValue;
}

fragment float4 packDepthFormatFragment(VertexOut in [[stage_in]],
										depth2d<float> depthTexture [[texture(0)]],
										constant PackDepthUniforms& uniforms [[buffer(0)]])
{
	return packDepth(depthTexture.read(uint2(in.position.xy)), uniforms);
}

fragment float4 packColorFormatFragment(VertexOut in [[stage_in]],
										texture2d<float> depthTexture [[texture(0)]],
										constant PackDepthUniforms& uniforms [[buffer(0)]])
{
	return packDepth(depthTexture.read(uint2(in.position.xy)).r, uniforms);
}
)";

bool isDepthPixelFormat(MTLPixelFormat pixelFormat)
{
	switch (pixelFormat)
	{
	case MTLPixelFormatDepth16Unorm:
	case MTLPixelFormatDepth32Float:
	case MTLPixelFormatDepth24Unorm_Stencil8:
	case MTLPixelFormatDepth32Float_Stencil8:
		return true;
	default:
		return false;
	}
}
} // namespace

SyphonMetalDepthPacker::SyphonMetalDepthPacker(SharedTextureLogger& logger, SharedDepthBufferType depthBufferType)
	: m_logger(logger)
	, m_bIsSceneDepth(depthBufferType == SharedDepthBufferType::FLOAT_SCENE_DEPTH)
{
}

bool SyphonMetalDepthPacker::init(id<MTLDevice> device)
{
	m_device= device;

	NSError* error= nil;
	m_library= [device newLibraryWithSource:k_packDepthShaderSource options:nil error:&error];
	if (m_library == nil)
	{
		m_logger.log(SharedTextureLogLevel::error, std::string("SyphonMetalDepthPacker: the pack shader did not compile: ")
													   + error.localizedDescription.UTF8String);
		return false;
	}

	return true;
}

id<MTLRenderPipelineState> SyphonMetalDepthPacker::getPipelineState(MTLPixelFormat depthPixelFormat)
{
	const bool bIsDepthFormat= isDepthPixelFormat(depthPixelFormat);
	id<MTLRenderPipelineState> __strong& pipelineState=
		bIsDepthFormat ? m_depthFormatPipelineState : m_colorFormatPipelineState;
	if (pipelineState != nil)
		return pipelineState;

	MTLRenderPipelineDescriptor* descriptor= [MTLRenderPipelineDescriptor new];
	descriptor.label= @"Mikan depth pack";
	descriptor.vertexFunction= [m_library newFunctionWithName:@"packDepthVertex"];
	descriptor.fragmentFunction=
		[m_library newFunctionWithName:(bIsDepthFormat ? @"packDepthFormatFragment" : @"packColorFormatFragment")];
	descriptor.colorAttachments[0].pixelFormat= MTLPixelFormatRGBA8Unorm;

	NSError* error= nil;
	pipelineState= [m_device newRenderPipelineStateWithDescriptor:descriptor error:&error];
	if (pipelineState == nil)
	{
		m_logger.log(SharedTextureLogLevel::error, std::string("SyphonMetalDepthPacker: no pipeline for the depth format: ")
													   + error.localizedDescription.UTF8String);
	}

	return pipelineState;
}

id<MTLTexture> SyphonMetalDepthPacker::packDepthTexture(id<MTLTexture> depthTexture, id<MTLCommandBuffer> commandBuffer,
														float zNear, float zFar)
{
	if (depthTexture == nil || commandBuffer == nil)
		return nil;

	id<MTLRenderPipelineState> pipelineState= getPipelineState(depthTexture.pixelFormat);
	if (pipelineState == nil)
		return nil;

	if (m_packedTexture == nil || m_packedTexture.width != depthTexture.width
		|| m_packedTexture.height != depthTexture.height)
	{
		MTLTextureDescriptor* descriptor=
			[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
															   width:depthTexture.width
															  height:depthTexture.height
														   mipmapped:NO];
		descriptor.usage= MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
		descriptor.storageMode= MTLStorageModePrivate;
		m_packedTexture= [m_device newTextureWithDescriptor:descriptor];
		if (m_packedTexture == nil)
			return nil;
	}

	MTLRenderPassDescriptor* renderPass= [MTLRenderPassDescriptor renderPassDescriptor];
	renderPass.colorAttachments[0].texture= m_packedTexture;
	renderPass.colorAttachments[0].loadAction= MTLLoadActionDontCare;
	renderPass.colorAttachments[0].storeAction= MTLStoreActionStore;

	PackDepthUniforms uniforms;
	uniforms.zNear= zNear;
	uniforms.zFar= zFar;
	uniforms.bIsSceneDepth= m_bIsSceneDepth ? 1 : 0;

	id<MTLRenderCommandEncoder> encoder= [commandBuffer renderCommandEncoderWithDescriptor:renderPass];
	encoder.label= @"Mikan depth pack";
	[encoder setRenderPipelineState:pipelineState];
	[encoder setFragmentTexture:depthTexture atIndex:0];
	[encoder setFragmentBytes:&uniforms length:sizeof(uniforms) atIndex:0];
	[encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
	[encoder endEncoding];

	return m_packedTexture;
}
