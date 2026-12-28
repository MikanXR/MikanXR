// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "TestApp.h"
#include "TestGraphicsContext_Metal.h"
#include "TestCameraRenderTarget_Metal.h"
#include "Logger.h"

#include <SDL.h>
#include <SDL_metal.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>

// Metal Shading Language compiled when the context is created, so the build has no shader step
static const char* k_shaderSource= R"(
	#include <metal_stdlib>
	using namespace metal;

	struct CubeVertex
	{
		float4 position;
		float4 color;
	};

	struct CubeFragment
	{
		float4 position [[position]];
		float4 color;
	};

	vertex CubeFragment cube_vs(const device CubeVertex* vertices [[buffer(0)]],
								constant float4x4& worldViewProj [[buffer(1)]],
								uint vertexId [[vertex_id]])
	{
		CubeFragment output;
		output.position= worldViewProj * vertices[vertexId].position;
		output.color= vertices[vertexId].color;
		return output;
	}

	fragment float4 cube_fs(CubeFragment input [[stage_in]])
	{
		return input.color;
	}

	struct QuadFragment
	{
		float4 position [[position]];
		float2 uv;
	};

	// Two triangles covering the target, made from the vertex index. A uv of (0, 0) is the
	// first texel of a Metal texture, the top left of the picture.
	vertex QuadFragment quad_vs(uint vertexId [[vertex_id]])
	{
		const float2 corners[6]= {
			float2(-1.0, -1.0), float2(1.0, -1.0), float2(-1.0, 1.0),
			float2(1.0, -1.0), float2(1.0, 1.0), float2(-1.0, 1.0)};
		const float2 corner= corners[vertexId];

		QuadFragment output;
		output.position= float4(corner, 0.0, 1.0);
		output.uv= float2(corner.x * 0.5 + 0.5, 0.5 - corner.y * 0.5);
		return output;
	}

	fragment float4 quad_texture_fs(QuadFragment input [[stage_in]],
									texture2d<float> inputTexture [[texture(0)]],
									sampler inputSampler [[sampler(0)]])
	{
		return inputTexture.sample(inputSampler, input.uv);
	}

	// The shadow scene as the window shows it: the color target over a white backdrop that the
	// shadow darkens, so the shadow is seen without an editor
	fragment float4 shadow_scene_fs(QuadFragment input [[stage_in]],
									texture2d<float> colorTexture [[texture(0)]],
									texture2d<float> shadowTexture [[texture(1)]],
									sampler inputSampler [[sampler(0)]])
	{
		const float4 color= colorTexture.sample(inputSampler, input.uv);
		const float3 backdrop= shadowTexture.sample(inputSampler, input.uv).rgb;

		return float4(mix(backdrop, color.rgb, color.a), 1.0);
	}

	struct DepthNormalizeConstants
	{
		float zNear;
		float zFar;
	};

	fragment float4 depth_normalize_fs(QuadFragment input [[stage_in]],
									   depth2d<float> depthTexture [[texture(0)]],
									   sampler depthSampler [[sampler(0)]],
									   constant DepthNormalizeConstants& constants [[buffer(0)]])
	{
		// Device depth in 0..1 from a standard (not reversed) perspective projection
		const float depth= depthTexture.sample(depthSampler, input.uv);

		// Linear eye-space depth, normalized by the far plane for display
		const float eyeDepth=
			constants.zNear * constants.zFar / (constants.zFar - depth * (constants.zFar - constants.zNear));
		const float zNorm= eyeDepth / constants.zFar;

		return float4(zNorm, zNorm, zNorm, 1.0);
	}

	struct ShadowConstants
	{
		float4x4 worldToBox;
		float4 boxHalfExtents;
		float4 cameraPosition;
		float4 rayTopLeft;
		float4 rayAcross;
		float4 rayDown;
		float4 floorPoint;
		float4 floorNormal;
		float4 wallPoint;
		float4 wallNormal;
		float4 lightDirection;
	};

	// segShadow and boxSoftShadow are from "Analytic fake soft shadow for boxes" by Inigo Quilez.
	//
	// The MIT License
	// Copyright (c) 2018 Inigo Quilez
	// Permission is hereby granted, free of charge, to any person obtaining a copy of this software
	// and associated documentation files (the "Software"), to deal in the Software without
	// restriction, including without limitation the rights to use, copy, modify, merge, publish,
	// distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the
	// Software is furnished to do so, subject to the following conditions: The above copyright
	// notice and this permission notice shall be included in all copies or substantial portions of
	// the Software. THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
	// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A
	// PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE
	// LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
	// OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
	// DEALINGS IN THE SOFTWARE.
	static float dot2(float3 v) { return dot(v, v); }

	static float segShadow(float3 ro, float3 rd, float3 pa, float sh)
	{
		const float dm= dot(rd.yz, rd.yz);
		const float k1= (ro.x - pa.x) * dm;
		const float k2= (ro.x + pa.x) * dm;
		const float2 k5= (ro.yz + pa.yz) * dm;
		const float k3= dot(ro.yz + pa.yz, rd.yz);
		const float2 k4= (pa.yz + pa.yz) * rd.yz;
		const float2 k6= (pa.yz + pa.yz) * dm;

		for (int i= 0; i < 4; i++)
		{
			const float2 s= float2(i & 1, i >> 1);
			const float t= dot(s, k4) - k3;

			if (t > 0.0)
				sh= min(sh, dot2(float3(clamp(-rd.x * t, k1, k2), k5 - k6 * s) + rd * t) / (t * t));
		}

		return sh;
	}

	// The light that reaches ro from the direction rd past a box of half extents rad, 0 for none
	// and 1 for all of it. txx takes world space to the box's space, and sk sharpens the edge.
	static float boxSoftShadow(float3 ro, float3 rd, float4x4 txx, float3 rad, float sk)
	{
		const float3 rdd= (txx * float4(rd, 0.0)).xyz;
		const float3 roo= (txx * float4(ro, 1.0)).xyz;

		const float3 m= 1.0 / rdd;
		const float3 n= m * roo;
		const float3 k= abs(m) * rad;
		const float3 t1= -n - k;
		const float3 t2= -n + k;

		const float tN= max(max(t1.x, t1.y), t1.z);
		const float tF= min(min(t2.x, t2.y), t2.z);
		if (tN < tF && tF > 0.0)
			return 0.0;

		float sh= 1.0;
		sh= segShadow(roo.xyz, rdd.xyz, rad.xyz, sh);
		sh= segShadow(roo.yzx, rdd.yzx, rad.yzx, sh);
		sh= segShadow(roo.zxy, rdd.zxy, rad.zxy, sh);
		sh= clamp(sk * sqrt(sh), 0.0, 1.0);
		return sh * sh * (3.0 - 2.0 * sh);
	}

	// The distance along the ray to the front of a plane, negative when the ray does not reach it
	static float planeHit(float3 ro, float3 rd, float3 planePoint, float3 planeNormal)
	{
		const float facing= dot(rd, planeNormal);
		if (facing > -0.00001)
			return -1.0;

		return dot(planePoint - ro, planeNormal) / facing;
	}

	// The share of the light each pixel of the picture keeps: white, but for where the pixel's view
	// ray lands on the floor or the wall inside the box's shadow
	fragment float4 shadow_fs(QuadFragment input [[stage_in]], constant ShadowConstants& constants [[buffer(0)]])
	{
		const float3 ro= constants.cameraPosition.xyz;
		const float3 rd= normalize(constants.rayTopLeft.xyz + input.uv.x * constants.rayAcross.xyz
								   + input.uv.y * constants.rayDown.xyz);

		const float floorDistance= planeHit(ro, rd, constants.floorPoint.xyz, constants.floorNormal.xyz);
		const float wallDistance= planeHit(ro, rd, constants.wallPoint.xyz, constants.wallNormal.xyz);

		// The nearer of the two is the one the camera sees
		float hitDistance= floorDistance;
		float3 hitNormal= constants.floorNormal.xyz;
		if (wallDistance > 0.0 && (floorDistance <= 0.0 || wallDistance < floorDistance))
		{
			hitDistance= wallDistance;
			hitNormal= constants.wallNormal.xyz;
		}

		float light= 1.0;
		if (hitDistance > 0.0)
		{
			const float3 hitPoint= ro + rd * hitDistance;
			const float lit= boxSoftShadow(hitPoint + 0.01 * hitNormal, constants.lightDirection.xyz,
										   constants.worldToBox, constants.boxHalfExtents.xyz, 4.0);

			light= mix(constants.lightDirection.w, 1.0, lit);
		}

		return float4(light, light, light, 1.0);
	}
)";

struct DepthNormalizeConstants
{
	float zNear;
	float zFar;
};

struct TestGraphicsContext_Metal::MetalState
{
	id<MTLDevice> device= nil;
	id<MTLCommandQueue> commandQueue= nil;
	CAMetalLayer* metalLayer= nil;

	id<MTLRenderPipelineState> cubePipeline= nil;
	id<MTLRenderPipelineState> quadTexturePipeline= nil;
	id<MTLRenderPipelineState> depthNormalizePipeline= nil;
	id<MTLRenderPipelineState> shadowPipeline= nil;
	id<MTLRenderPipelineState> shadowScenePipeline= nil;
	id<MTLDepthStencilState> cubeDepthState= nil;
	id<MTLSamplerState> linearSampler= nil;
	id<MTLSamplerState> nearestSampler= nil;

	id<MTLBuffer> cubeVertexBuffer= nil;
	NSUInteger cubeVertexCount= 0;
};

static id<MTLRenderPipelineState> createPipeline(id<MTLDevice> device, id<MTLLibrary> library, NSString* vertexFunction,
												 NSString* fragmentFunction, MTLPixelFormat depthFormat)
{
	MTLRenderPipelineDescriptor* descriptor= [[MTLRenderPipelineDescriptor alloc] init];
	descriptor.label= fragmentFunction;
	descriptor.vertexFunction= [library newFunctionWithName:vertexFunction];
	descriptor.fragmentFunction= [library newFunctionWithName:fragmentFunction];
	descriptor.colorAttachments[0].pixelFormat= MTLPixelFormatBGRA8Unorm;
	descriptor.depthAttachmentPixelFormat= depthFormat;

	NSError* error= nil;
	id<MTLRenderPipelineState> pipeline= [device newRenderPipelineStateWithDescriptor:descriptor error:&error];
	if (pipeline == nil)
	{
		MIKAN_LOG_ERROR("TestGraphicsContext_Metal::createPipeline")
			<< "Failed to create pipeline " << fragmentFunction.UTF8String << ": "
			<< (error != nil ? error.localizedDescription.UTF8String : "unknown error");
	}

	return pipeline;
}

TestGraphicsContext_Metal::TestGraphicsContext_Metal(TestApp* ownerApp)
	: TestGraphicsContext(ownerApp)
	, m_metal(std::make_unique<MetalState>())
{
}

TestGraphicsContext_Metal::~TestGraphicsContext_Metal() { dispose(); }

void* TestGraphicsContext_Metal::getMetalDevice() const { return (__bridge void*)m_metal->device; }

void* TestGraphicsContext_Metal::getMetalCommandQueue() const { return (__bridge void*)m_metal->commandQueue; }

void* TestGraphicsContext_Metal::getGraphicsDeviceInterface() const { return getMetalDevice(); }

void* TestGraphicsContext_Metal::getGraphicsCommandQueueInterface() const { return getMetalCommandQueue(); }

TestCameraRenderTargetPtr TestGraphicsContext_Metal::allocateCameraRenderTarget(int cameraId)
{
	return std::make_shared<TestCameraRenderTarget_Metal>(shared_from_this(), cameraId);
}

bool TestGraphicsContext_Metal::create(int windowWidth, int windowHeight)
{
	const SDL_WindowFlags windowFlags=
		(SDL_WindowFlags)(SDL_WINDOW_METAL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
	m_sdlWindow= SDL_CreateWindow("Mikan Client Test", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, windowWidth,
								  windowHeight, windowFlags);
	if (m_sdlWindow == nullptr)
	{
		MIKAN_LOG_ERROR("startup") << "Unable to initialize window: " << SDL_GetError();
		return false;
	}

	m_sdlMetalView= SDL_Metal_CreateView(m_sdlWindow);
	if (m_sdlMetalView == nullptr)
	{
		MIKAN_LOG_ERROR("startup") << "Unable to create the Metal view: " << SDL_GetError();
		return false;
	}

	m_metal->device= MTLCreateSystemDefaultDevice();
	if (m_metal->device == nil)
	{
		MIKAN_LOG_ERROR("startup") << "No Metal device is available";
		return false;
	}
	m_metal->commandQueue= [m_metal->device newCommandQueue];
	m_metal->commandQueue.label= @"Mikan client test queue";

	m_metal->metalLayer= (__bridge CAMetalLayer*)SDL_Metal_GetLayer(m_sdlMetalView);
	m_metal->metalLayer.device= m_metal->device;
	m_metal->metalLayer.pixelFormat= MTLPixelFormatBGRA8Unorm;
	m_metal->metalLayer.framebufferOnly= YES;
	recreateMainRenderTarget();

	NSError* error= nil;
	id<MTLLibrary> library= [m_metal->device newLibraryWithSource:@(k_shaderSource) options:nil error:&error];
	if (library == nil)
	{
		MIKAN_LOG_ERROR("startup") << "Failed to compile the Metal shaders: "
								   << (error != nil ? error.localizedDescription.UTF8String : "unknown error");
		return false;
	}

	m_metal->cubePipeline= createPipeline(m_metal->device, library, @"cube_vs", @"cube_fs", MTLPixelFormatDepth32Float);
	m_metal->quadTexturePipeline=
		createPipeline(m_metal->device, library, @"quad_vs", @"quad_texture_fs", MTLPixelFormatInvalid);
	m_metal->depthNormalizePipeline=
		createPipeline(m_metal->device, library, @"quad_vs", @"depth_normalize_fs", MTLPixelFormatInvalid);
	m_metal->shadowPipeline= createPipeline(m_metal->device, library, @"quad_vs", @"shadow_fs", MTLPixelFormatInvalid);
	m_metal->shadowScenePipeline=
		createPipeline(m_metal->device, library, @"quad_vs", @"shadow_scene_fs", MTLPixelFormatInvalid);
	if (m_metal->cubePipeline == nil || m_metal->quadTexturePipeline == nil || m_metal->depthNormalizePipeline == nil
		|| m_metal->shadowPipeline == nil || m_metal->shadowScenePipeline == nil)
	{
		MIKAN_LOG_ERROR("startup") << "Failed to initialize shaders!";
		return false;
	}

	MTLDepthStencilDescriptor* depthDescriptor= [[MTLDepthStencilDescriptor alloc] init];
	depthDescriptor.depthCompareFunction= MTLCompareFunctionLess;
	depthDescriptor.depthWriteEnabled= YES;
	m_metal->cubeDepthState= [m_metal->device newDepthStencilStateWithDescriptor:depthDescriptor];

	MTLSamplerDescriptor* samplerDescriptor= [[MTLSamplerDescriptor alloc] init];
	samplerDescriptor.sAddressMode= MTLSamplerAddressModeClampToEdge;
	samplerDescriptor.tAddressMode= MTLSamplerAddressModeClampToEdge;
	samplerDescriptor.minFilter= MTLSamplerMinMagFilterLinear;
	samplerDescriptor.magFilter= MTLSamplerMinMagFilterLinear;
	m_metal->linearSampler= [m_metal->device newSamplerStateWithDescriptor:samplerDescriptor];

	// Depth is read unfiltered, which every Metal device supports for a 32-bit float depth format
	samplerDescriptor.minFilter= MTLSamplerMinMagFilterNearest;
	samplerDescriptor.magFilter= MTLSamplerMinMagFilterNearest;
	m_metal->nearestSampler= [m_metal->device newSamplerStateWithDescriptor:samplerDescriptor];

	struct CubeVertex
	{
		glm::vec4 position;
		glm::vec4 color;
	};

	// Cube vertex data (position + color)
	const CubeVertex vertices[]= {
		// Front face (Red)
		{{-1.0f, -1.0f, -1.0f, 1.0f}, {1.0f, 0.0f, 0.0f, 1.0f}},
		{{-1.0f, 1.0f, -1.0f, 1.0f}, {1.0f, 0.0f, 0.0f, 1.0f}},
		{{1.0f, 1.0f, -1.0f, 1.0f}, {1.0f, 0.0f, 0.0f, 1.0f}},
		{{-1.0f, -1.0f, -1.0f, 1.0f}, {1.0f, 0.0f, 0.0f, 1.0f}},
		{{1.0f, 1.0f, -1.0f, 1.0f}, {1.0f, 0.0f, 0.0f, 1.0f}},
		{{1.0f, -1.0f, -1.0f, 1.0f}, {1.0f, 0.0f, 0.0f, 1.0f}},

		// Back face (Green)
		{{-1.0f, -1.0f, 1.0f, 1.0f}, {0.0f, 1.0f, 0.0f, 1.0f}},
		{{1.0f, 1.0f, 1.0f, 1.0f}, {0.0f, 1.0f, 0.0f, 1.0f}},
		{{-1.0f, 1.0f, 1.0f, 1.0f}, {0.0f, 1.0f, 0.0f, 1.0f}},
		{{-1.0f, -1.0f, 1.0f, 1.0f}, {0.0f, 1.0f, 0.0f, 1.0f}},
		{{1.0f, -1.0f, 1.0f, 1.0f}, {0.0f, 1.0f, 0.0f, 1.0f}},
		{{1.0f, 1.0f, 1.0f, 1.0f}, {0.0f, 1.0f, 0.0f, 1.0f}},

		// Top face (Blue)
		{{-1.0f, 1.0f, -1.0f, 1.0f}, {0.0f, 0.0f, 1.0f, 1.0f}},
		{{-1.0f, 1.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 1.0f, 1.0f}},
		{{1.0f, 1.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 1.0f, 1.0f}},
		{{-1.0f, 1.0f, -1.0f, 1.0f}, {0.0f, 0.0f, 1.0f, 1.0f}},
		{{1.0f, 1.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 1.0f, 1.0f}},
		{{1.0f, 1.0f, -1.0f, 1.0f}, {0.0f, 0.0f, 1.0f, 1.0f}},

		// Bottom face (Yellow)
		{{-1.0f, -1.0f, -1.0f, 1.0f}, {1.0f, 1.0f, 0.0f, 1.0f}},
		{{1.0f, -1.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 0.0f, 1.0f}},
		{{-1.0f, -1.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 0.0f, 1.0f}},
		{{-1.0f, -1.0f, -1.0f, 1.0f}, {1.0f, 1.0f, 0.0f, 1.0f}},
		{{1.0f, -1.0f, -1.0f, 1.0f}, {1.0f, 1.0f, 0.0f, 1.0f}},
		{{1.0f, -1.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 0.0f, 1.0f}},

		// Left face (Magenta)
		{{-1.0f, -1.0f, -1.0f, 1.0f}, {1.0f, 0.0f, 1.0f, 1.0f}},
		{{-1.0f, -1.0f, 1.0f, 1.0f}, {1.0f, 0.0f, 1.0f, 1.0f}},
		{{-1.0f, 1.0f, 1.0f, 1.0f}, {1.0f, 0.0f, 1.0f, 1.0f}},
		{{-1.0f, -1.0f, -1.0f, 1.0f}, {1.0f, 0.0f, 1.0f, 1.0f}},
		{{-1.0f, 1.0f, 1.0f, 1.0f}, {1.0f, 0.0f, 1.0f, 1.0f}},
		{{-1.0f, 1.0f, -1.0f, 1.0f}, {1.0f, 0.0f, 1.0f, 1.0f}},

		// Right face (Cyan)
		{{1.0f, -1.0f, -1.0f, 1.0f}, {0.0f, 1.0f, 1.0f, 1.0f}},
		{{1.0f, 1.0f, 1.0f, 1.0f}, {0.0f, 1.0f, 1.0f, 1.0f}},
		{{1.0f, -1.0f, 1.0f, 1.0f}, {0.0f, 1.0f, 1.0f, 1.0f}},
		{{1.0f, -1.0f, -1.0f, 1.0f}, {0.0f, 1.0f, 1.0f, 1.0f}},
		{{1.0f, 1.0f, -1.0f, 1.0f}, {0.0f, 1.0f, 1.0f, 1.0f}},
		{{1.0f, 1.0f, 1.0f, 1.0f}, {0.0f, 1.0f, 1.0f, 1.0f}},
	};

	m_metal->cubeVertexCount= sizeof(vertices) / sizeof(vertices[0]);
	m_metal->cubeVertexBuffer= [m_metal->device newBufferWithBytes:vertices
															length:sizeof(vertices)
														   options:MTLResourceStorageModeShared];
	if (m_metal->cubeVertexBuffer == nil)
	{
		MIKAN_LOG_ERROR("startup") << "Failed to initialize geometry!";
		return false;
	}

	return true;
}

void TestGraphicsContext_Metal::recreateMainRenderTarget()
{
	if (m_sdlWindow == nullptr || m_metal->metalLayer == nil)
		return;

	// The layer's drawables follow the window's size in pixels
	int drawableWidth= 0;
	int drawableHeight= 0;
	SDL_Metal_GetDrawableSize(m_sdlWindow, &drawableWidth, &drawableHeight);
	m_metal->metalLayer.drawableSize= CGSizeMake(drawableWidth, drawableHeight);
}

void TestGraphicsContext_Metal::renderMainTarget() const
{
	if (m_metal->metalLayer == nil)
		return;

	@autoreleasepool
	{
		id<CAMetalDrawable> drawable= [m_metal->metalLayer nextDrawable];
		if (drawable == nil)
			return;

		MTLRenderPassDescriptor* passDescriptor= [MTLRenderPassDescriptor renderPassDescriptor];
		passDescriptor.colorAttachments[0].texture= drawable.texture;
		passDescriptor.colorAttachments[0].loadAction= MTLLoadActionClear;
		passDescriptor.colorAttachments[0].storeAction= MTLStoreActionStore;
		passDescriptor.colorAttachments[0].clearColor= MTLClearColorMake(0.0, 0.0, 1.0, 1.0);

		id<MTLCommandBuffer> commandBuffer= [m_metal->commandQueue commandBuffer];
		commandBuffer.label= @"Window pass";
		id<MTLRenderCommandEncoder> encoder= [commandBuffer renderCommandEncoderWithDescriptor:passDescriptor];

		// Draw the most recently rendered camera texture to the back buffer
		TestCameraRenderTargetPtr renderTarget= getCameraRenderTarget(m_lastRenderedCameraId);
		auto metalRenderTarget= std::static_pointer_cast<TestCameraRenderTarget_Metal>(renderTarget);
		if (metalRenderTarget && metalRenderTarget->getIsInitialized())
		{
			switch (m_ownerApp->getRenderMode())
			{
			case TestRenderMode::Color:
				{
					if (m_ownerApp->getScene() == TestScene::Shadow)
					{
						[encoder setRenderPipelineState:m_metal->shadowScenePipeline];
						[encoder setFragmentTexture:(__bridge id<MTLTexture>)metalRenderTarget->getShadowTexture()
											atIndex:1];
					}
					else
					{
						[encoder setRenderPipelineState:m_metal->quadTexturePipeline];
					}
					[encoder setFragmentTexture:(__bridge id<MTLTexture>)metalRenderTarget->getColorTexture()
										atIndex:0];
					[encoder setFragmentSamplerState:m_metal->linearSampler atIndex:0];
					[encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
				}
				break;
			case TestRenderMode::DepthNormalize:
				{
					DepthNormalizeConstants constants= {};
					constants.zNear= metalRenderTarget->getZNear();
					constants.zFar= metalRenderTarget->getZFar();

					[encoder setRenderPipelineState:m_metal->depthNormalizePipeline];
					[encoder setFragmentTexture:(__bridge id<MTLTexture>)metalRenderTarget->getDepthTexture()
										atIndex:0];
					[encoder setFragmentSamplerState:m_metal->nearestSampler atIndex:0];
					[encoder setFragmentBytes:&constants length:sizeof(constants) atIndex:0];
					[encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
				}
				break;
			case TestRenderMode::PackedDepth:
				{
					// The writer's packed depth texture exists once Mikan has taken a depth frame
					void* packedDepthTexturePtr= nullptr;
					IMikanAPIPtr mikanApi= getOwnerApp()->getMikanAPI();
					if (mikanApi->getCameraPackDepthTextureResourcePtr(metalRenderTarget->getCameraId(),
																	   &packedDepthTexturePtr)
							== MikanAPIResult::Success
						&& packedDepthTexturePtr != nullptr)
					{
						[encoder setRenderPipelineState:m_metal->quadTexturePipeline];
						[encoder setFragmentTexture:(__bridge id<MTLTexture>)packedDepthTexturePtr atIndex:0];
						[encoder setFragmentSamplerState:m_metal->linearSampler atIndex:0];
						[encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
					}
				}
				break;
			case TestRenderMode::Shadow:
				{
					// The shadow target is drawn in the shadow scene only
					if (m_ownerApp->getScene() == TestScene::Shadow)
					{
						[encoder setRenderPipelineState:m_metal->quadTexturePipeline];
						[encoder setFragmentTexture:(__bridge id<MTLTexture>)metalRenderTarget->getShadowTexture()
											atIndex:0];
						[encoder setFragmentSamplerState:m_metal->linearSampler atIndex:0];
						[encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
					}
				}
				break;
			}
		}

		[encoder endEncoding];
		[commandBuffer presentDrawable:drawable];
		[commandBuffer commit];
	}
}

bool TestGraphicsContext_Metal::renderToCameraTarget(TestCameraRenderTarget* cameraRenderTarget)
{
	auto* metalRenderTarget= static_cast<TestCameraRenderTarget_Metal*>(cameraRenderTarget);
	if (!metalRenderTarget->getIsInitialized())
		return false;

	@autoreleasepool
	{
		// The depth target is kept, since Mikan's writer reads it after this pass
		MTLRenderPassDescriptor* passDescriptor= [MTLRenderPassDescriptor renderPassDescriptor];
		passDescriptor.colorAttachments[0].texture= (__bridge id<MTLTexture>)metalRenderTarget->getColorTexture();
		passDescriptor.colorAttachments[0].loadAction= MTLLoadActionClear;
		passDescriptor.colorAttachments[0].storeAction= MTLStoreActionStore;
		passDescriptor.colorAttachments[0].clearColor= MTLClearColorMake(0.0, 0.0, 0.0, 0.0);
		passDescriptor.depthAttachment.texture= (__bridge id<MTLTexture>)metalRenderTarget->getDepthTexture();
		passDescriptor.depthAttachment.loadAction= MTLLoadActionClear;
		passDescriptor.depthAttachment.storeAction= MTLStoreActionStore;
		passDescriptor.depthAttachment.clearDepth= 1.0;

		id<MTLCommandBuffer> commandBuffer= [m_metal->commandQueue commandBuffer];
		commandBuffer.label= @"Camera pass";
		id<MTLRenderCommandEncoder> encoder= [commandBuffer renderCommandEncoderWithDescriptor:passDescriptor];

		const float time= m_ownerApp->getTimeSeconds();
		const MikanVector3f& cubeOffset= m_ownerApp->getCubeOffset();

		const bool bIsShadowScene= m_ownerApp->getScene() == TestScene::Shadow;

		glm::mat4 cubeXform= glm::mat4(1.0f);
		if (bIsShadowScene)
		{
			// The cube stays where the shadow scene was placed
			cubeXform= m_ownerApp->getShadowScene().getCubeTransform(cubeOffset, time);
		}
		else
		{
			// Compute cube position
			const glm::vec3 cubePosition= metalRenderTarget->getCameraPosition()
										  + metalRenderTarget->getCameraForward() * cubeOffset.z
										  + metalRenderTarget->getCameraUp() * cubeOffset.y
										  + metalRenderTarget->getCameraRight() * cubeOffset.x;

			// Build cube transformation matrix
			cubeXform= glm::translate(glm::mat4(1.0f), cubePosition)
					   * glm::rotate(glm::mat4(1.0f), time * 0.7f, glm::vec3(0.0f, 0.0f, 1.0f))
					   * glm::rotate(glm::mat4(1.0f), time * 2.0f, glm::vec3(0.0f, 1.0f, 0.0f))
					   * glm::rotate(glm::mat4(1.0f), time, glm::vec3(1.0f, 0.0f, 0.0f))
					   * glm::scale(glm::mat4(1.0f), glm::vec3(0.1f));
		}
		const glm::mat4 worldViewProj= metalRenderTarget->getViewProjectionMatrix() * cubeXform;

		[encoder setRenderPipelineState:m_metal->cubePipeline];
		[encoder setDepthStencilState:m_metal->cubeDepthState];
		[encoder setVertexBuffer:m_metal->cubeVertexBuffer offset:0 atIndex:0];
		[encoder setVertexBytes:&worldViewProj length:sizeof(worldViewProj) atIndex:1];
		[encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:m_metal->cubeVertexCount];
		[encoder endEncoding];

		if (bIsShadowScene)
		{
			// The quad covers the whole shadow target, so nothing of it needs clearing
			MTLRenderPassDescriptor* shadowPassDescriptor= [MTLRenderPassDescriptor renderPassDescriptor];
			shadowPassDescriptor.colorAttachments[0].texture=
				(__bridge id<MTLTexture>)metalRenderTarget->getShadowTexture();
			shadowPassDescriptor.colorAttachments[0].loadAction= MTLLoadActionDontCare;
			shadowPassDescriptor.colorAttachments[0].storeAction= MTLStoreActionStore;

			const TestShadowConstants& shadowConstants= metalRenderTarget->getShadowConstants();

			id<MTLRenderCommandEncoder> shadowEncoder=
				[commandBuffer renderCommandEncoderWithDescriptor:shadowPassDescriptor];
			[shadowEncoder setRenderPipelineState:m_metal->shadowPipeline];
			[shadowEncoder setFragmentBytes:&shadowConstants length:sizeof(shadowConstants) atIndex:0];
			[shadowEncoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
			[shadowEncoder endEncoding];
		}

		// Committed before the caller publishes, so the writer's copies, encoded on this same queue,
		// run after this rendering
		[commandBuffer commit];
	}

	// Remember the last rendered camera ID
	// We will render this camera in renderMainTarget
	m_lastRenderedCameraId= metalRenderTarget->getCameraId();

	return true;
}

bool TestGraphicsContext_Metal::readCameraTargetPixels(TestCameraRenderTarget* cameraRenderTarget,
													   std::vector<uint8_t>& outRgbaPixels, int& outWidth,
													   int& outHeight)
{
	auto* metalRenderTarget= static_cast<TestCameraRenderTarget_Metal*>(cameraRenderTarget);
	if (!metalRenderTarget->getIsInitialized())
		return false;

	@autoreleasepool
	{
		id<MTLTexture> colorTexture= (__bridge id<MTLTexture>)metalRenderTarget->getColorTexture();
		const NSUInteger width= colorTexture.width;
		const NSUInteger height= colorTexture.height;
		const NSUInteger bytesPerRow= width * 4;

		// The target is private to the GPU, so it is copied into a buffer the CPU can read
		id<MTLBuffer> readbackBuffer= [m_metal->device newBufferWithLength:bytesPerRow * height
																   options:MTLResourceStorageModeShared];
		if (readbackBuffer == nil)
			return false;

		id<MTLCommandBuffer> commandBuffer= [m_metal->commandQueue commandBuffer];
		commandBuffer.label= @"Camera readback";
		id<MTLBlitCommandEncoder> blitEncoder= [commandBuffer blitCommandEncoder];
		[blitEncoder copyFromTexture:colorTexture
						 sourceSlice:0
						 sourceLevel:0
						sourceOrigin:MTLOriginMake(0, 0, 0)
						  sourceSize:MTLSizeMake(width, height, 1)
							toBuffer:readbackBuffer
				   destinationOffset:0
			  destinationBytesPerRow:bytesPerRow
			destinationBytesPerImage:bytesPerRow * height];
		[blitEncoder endEncoding];
		[commandBuffer commit];
		[commandBuffer waitUntilCompleted];

		if (commandBuffer.status != MTLCommandBufferStatusCompleted)
			return false;

		outWidth= (int)width;
		outHeight= (int)height;
		outRgbaPixels.resize((size_t)bytesPerRow * height);

		// The target is BGRA with its top row first; swizzle to RGBA
		const uint8_t* source= (const uint8_t*)readbackBuffer.contents;
		for (size_t pixelIndex= 0; pixelIndex < (size_t)width * height; ++pixelIndex)
		{
			outRgbaPixels[pixelIndex * 4 + 0]= source[pixelIndex * 4 + 2];
			outRgbaPixels[pixelIndex * 4 + 1]= source[pixelIndex * 4 + 1];
			outRgbaPixels[pixelIndex * 4 + 2]= source[pixelIndex * 4 + 0];
			outRgbaPixels[pixelIndex * 4 + 3]= source[pixelIndex * 4 + 3];
		}
	}

	return true;
}

void TestGraphicsContext_Metal::dispose()
{
	// Let the queued work finish before the objects it uses are released
	if (m_metal->commandQueue != nil)
	{
		id<MTLCommandBuffer> commandBuffer= [m_metal->commandQueue commandBuffer];
		[commandBuffer commit];
		[commandBuffer waitUntilCompleted];
	}

	m_metal= std::make_unique<MetalState>();

	if (m_sdlMetalView != nullptr)
	{
		SDL_Metal_DestroyView(m_sdlMetalView);
		m_sdlMetalView= nullptr;
	}

	if (m_sdlWindow != nullptr)
	{
		SDL_DestroyWindow(m_sdlWindow);
		m_sdlWindow= nullptr;
	}
}
