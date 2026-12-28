// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "MikanCameraEvents.h"
#include "TestCameraRenderTarget_Metal.h"
#include "TestGraphicsContext_Metal.h"
#include "TestOpenGLMath.h"
#include "Logger.h"

#include <glm/ext/matrix_clip_space.hpp>

#import <Metal/Metal.h>

struct TestCameraRenderTarget_Metal::MetalTextures
{
	id<MTLTexture> colorTexture= nil;
	id<MTLTexture> depthTexture= nil;
	id<MTLTexture> shadowTexture= nil;
};

// The frustum the OpenGL path derives from the intrinsics, with Metal's clip conventions: depth in
// 0..1 and NDC y up. A Metal texture's first row is the top of the picture, so the cube lands upright.
static glm::mat4 mikan_camera_intrinsics_to_metal_projection_matrix(float fx, float fy, float cx, float cy, float width,
																	float height, float zNear, float zFar)
{
	const float left= -cx * zNear / fx;
	const float right= (width - cx) * zNear / fx;
	const float bottom= -(height - cy) * zNear / fy;
	const float top= cy * zNear / fy;

	return glm::frustumRH_ZO(left, right, bottom, top, zNear, zFar);
}

TestCameraRenderTarget_Metal::TestCameraRenderTarget_Metal(TestGraphicsContextPtr ownerContext, MikanCameraID cameraId)
	: TestCameraRenderTarget(ownerContext, cameraId)
	, m_textures(std::make_unique<MetalTextures>())
{
}

TestCameraRenderTarget_Metal::~TestCameraRenderTarget_Metal()
{
	// We should have already called dispose() and cleaned this stuff up before the destructor is called
	assert(m_textures->colorTexture == nil);
	assert(m_textures->depthTexture == nil);
	assert(m_textures->shadowTexture == nil);
	assert(!m_bHasAllocatedRemoteTexture);
}

void* TestCameraRenderTarget_Metal::getColorTexture() const { return (__bridge void*)m_textures->colorTexture; }

void* TestCameraRenderTarget_Metal::getDepthTexture() const { return (__bridge void*)m_textures->depthTexture; }

void* TestCameraRenderTarget_Metal::getShadowTexture() const { return (__bridge void*)m_textures->shadowTexture; }

bool TestCameraRenderTarget_Metal::getIsInitialized() const
{
	return m_textures->colorTexture != nil && m_textures->depthTexture != nil;
}

bool TestCameraRenderTarget_Metal::createGraphicsAPIResources(int textureWidth, int textureHeight)
{
	auto metalContext= std::static_pointer_cast<TestGraphicsContext_Metal>(m_ownerContext.lock());
	id<MTLDevice> device= (__bridge id<MTLDevice>)metalContext->getMetalDevice();
	if (device == nil)
		return false;

	// Both targets are drawn into by the camera pass and sampled by the window pass and Mikan's writer
	MTLTextureDescriptor* colorDescriptor=
		[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
														   width:(NSUInteger)textureWidth
														  height:(NSUInteger)textureHeight
													   mipmapped:NO];
	colorDescriptor.usage= MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
	colorDescriptor.storageMode= MTLStorageModePrivate;
	m_textures->colorTexture= [device newTextureWithDescriptor:colorDescriptor];
	if (m_textures->colorTexture == nil)
	{
		MIKAN_LOG_ERROR("TestCameraRenderTarget_Metal::createGraphicsAPIResources")
			<< "Failed to create color render target";
		return false;
	}
	m_textures->colorTexture.label= @"Camera color target";

	MTLTextureDescriptor* depthDescriptor=
		[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float
														   width:(NSUInteger)textureWidth
														  height:(NSUInteger)textureHeight
													   mipmapped:NO];
	depthDescriptor.usage= MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
	depthDescriptor.storageMode= MTLStorageModePrivate;
	m_textures->depthTexture= [device newTextureWithDescriptor:depthDescriptor];
	if (m_textures->depthTexture == nil)
	{
		MIKAN_LOG_ERROR("TestCameraRenderTarget_Metal::createGraphicsAPIResources")
			<< "Failed to create depth render target";
		m_textures->colorTexture= nil;
		return false;
	}
	m_textures->depthTexture.label= @"Camera depth target";

	// The shadow target has the color target's format and size
	m_textures->shadowTexture= [device newTextureWithDescriptor:colorDescriptor];
	if (m_textures->shadowTexture == nil)
	{
		MIKAN_LOG_ERROR("TestCameraRenderTarget_Metal::createGraphicsAPIResources")
			<< "Failed to create shadow render target";
		m_textures->colorTexture= nil;
		m_textures->depthTexture= nil;
		return false;
	}
	m_textures->shadowTexture.label= @"Camera shadow target";

	return true;
}

void TestCameraRenderTarget_Metal::freeGraphicsAPIResources()
{
	m_width= 0;
	m_height= 0;

	m_textures->colorTexture= nil;
	m_textures->depthTexture= nil;
	m_textures->shadowTexture= nil;
}

// A Metal render pass names its attachments and clears them when the context encodes it, so there
// is no binding to set or reset around the camera pass
void TestCameraRenderTarget_Metal::bindGraphicsAPIResource() {}

void TestCameraRenderTarget_Metal::unbindGraphicsAPIResource() {}

void* TestCameraRenderTarget_Metal::getGraphicsApiColorTexturePtr() const { return getColorTexture(); }

void* TestCameraRenderTarget_Metal::getGraphicsApiDepthTexturePtr() const { return getDepthTexture(); }

void* TestCameraRenderTarget_Metal::getGraphicsApiShadowTexturePtr() const { return getShadowTexture(); }

void TestCameraRenderTarget_Metal::updateCameraViewMatrix(const MikanCameraNewFrameEvent& newFrameEvent)
{
	m_cameraPosition= MikanVector3f_to_glm_vec3(newFrameEvent.camera_position);
	m_cameraForward= MikanVector3f_to_glm_vec3(newFrameEvent.camera_forward);
	m_cameraUp= MikanVector3f_to_glm_vec3(newFrameEvent.camera_up);
	m_cameraRight= glm::normalize(glm::cross(m_cameraForward, m_cameraUp));

	m_viewMatrix= mikan_camera_pose_to_glm_view_matrix(newFrameEvent.camera_forward, newFrameEvent.camera_up,
													   newFrameEvent.camera_position);
}

void TestCameraRenderTarget_Metal::updateCameraProjectionMatrix(const MikanCameraNewFrameEvent& newFrameEvent)
{
	m_projMatrix= mikan_camera_intrinsics_to_metal_projection_matrix(
		newFrameEvent.focal_length.x, newFrameEvent.focal_length.y, newFrameEvent.principal_point.x,
		newFrameEvent.principal_point.y, newFrameEvent.pixel_size.x, newFrameEvent.pixel_size.y,
		newFrameEvent.z_bounds.x, newFrameEvent.z_bounds.y);
}
