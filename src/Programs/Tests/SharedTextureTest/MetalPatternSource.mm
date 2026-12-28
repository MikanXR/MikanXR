// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "MetalPatternSource.h"

#import <Metal/Metal.h>

#include <vector>

struct MetalPatternSource::Impl
{
	id<MTLDevice> device= nil;
	id<MTLTexture> colorTexture= nil;
	id<MTLTexture> depthTexture= nil;
	std::vector<uint8_t> colorPixels;
	std::vector<_Float16> halfFloatPixels;
	bool bHalfFloat= false;
	int width= 0;
	int height= 0;
};

MetalPatternSource::MetalPatternSource(int width, int height, bool bHalfFloat) : m_impl(std::make_unique<Impl>())
{
	m_impl->bHalfFloat= bHalfFloat;
	m_impl->width= width;
	m_impl->height= height;
	m_impl->device= MTLCreateSystemDefaultDevice();
	if (m_impl->device == nil)
		return;

	MTLTextureDescriptor* colorDescriptor=
		[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:(bHalfFloat ? MTLPixelFormatRGBA16Float : MTLPixelFormatBGRA8Unorm)
														   width:(NSUInteger)width
														  height:(NSUInteger)height
													   mipmapped:NO];
	colorDescriptor.usage= MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget;
	colorDescriptor.storageMode= MTLStorageModeShared;
	m_impl->colorTexture= [m_impl->device newTextureWithDescriptor:colorDescriptor];
	m_impl->colorPixels.resize((size_t)width * height * 4);
	if (bHalfFloat)
		m_impl->halfFloatPixels.resize((size_t)width * height * 4);

	MTLTextureDescriptor* depthDescriptor=
		[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float
														   width:(NSUInteger)width
														  height:(NSUInteger)height
													   mipmapped:NO];
	depthDescriptor.usage= MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget;
	depthDescriptor.storageMode= MTLStorageModeShared;
	m_impl->depthTexture= [m_impl->device newTextureWithDescriptor:depthDescriptor];

	// The depth never changes, so it is filled once
	std::vector<float> depthValues((size_t)width * height);
	for (int y= 0; y < height; ++y)
	{
		for (int x= 0; x < width; ++x)
		{
			const int quadrant= (x >= width / 2 ? 1 : 0) | (y >= height / 2 ? 2 : 0);
			depthValues[(size_t)y * width + x]= k_metalPatternDeviceDepth[quadrant];
		}
	}
	[m_impl->depthTexture replaceRegion:MTLRegionMake2D(0, 0, (NSUInteger)width, (NSUInteger)height)
							mipmapLevel:0
							  withBytes:depthValues.data()
							bytesPerRow:(NSUInteger)width * sizeof(float)];
}

MetalPatternSource::~MetalPatternSource()= default;

bool MetalPatternSource::isValid() const
{
	return m_impl->device != nil && m_impl->colorTexture != nil && m_impl->depthTexture != nil;
}

void* MetalPatternSource::getDevice() const
{
	return (__bridge void*)m_impl->device;
}

void* MetalPatternSource::getColorTexture() const
{
	return (__bridge void*)m_impl->colorTexture;
}

void* MetalPatternSource::getDepthTexture() const
{
	return (__bridge void*)m_impl->depthTexture;
}

void MetalPatternSource::drawPattern(uint32_t frameIndex)
{
	const int width= m_impl->width;
	const int height= m_impl->height;
	const int barStart= width / 3;

	for (int y= 0; y < height; ++y)
	{
		uint8_t* pixel= m_impl->colorPixels.data() + (size_t)y * width * 4;
		for (int x= 0; x < width; ++x, pixel+= 4)
		{
			if (x >= barStart && x < barStart + 8)
			{
				// Magenta at half alpha, in BGRA order
				pixel[0]= 255;
				pixel[1]= 0;
				pixel[2]= 255;
				pixel[3]= 128;
			}
			else
			{
				const int quadrant= (x >= width / 2 ? 1 : 0) | (y >= height / 2 ? 2 : 0);
				pixel[0]= (uint8_t)(40 + quadrant * 50);
				pixel[1]= (uint8_t)((frameIndex >> 8) & 255);
				pixel[2]= (uint8_t)(frameIndex & 255);
				pixel[3]= 255;
			}
		}
	}

	if (m_impl->bHalfFloat)
	{
		// The same values as linear half floats, in RGBA order
		const size_t pixelCount= (size_t)width * height;
		for (size_t index= 0; index < pixelCount; ++index)
		{
			const uint8_t* source= m_impl->colorPixels.data() + index * 4;
			_Float16* target= m_impl->halfFloatPixels.data() + index * 4;
			target[0]= (_Float16)(source[2] / 255.f);
			target[1]= (_Float16)(source[1] / 255.f);
			target[2]= (_Float16)(source[0] / 255.f);
			target[3]= (_Float16)(source[3] / 255.f);
		}

		[m_impl->colorTexture replaceRegion:MTLRegionMake2D(0, 0, (NSUInteger)width, (NSUInteger)height)
								mipmapLevel:0
								  withBytes:m_impl->halfFloatPixels.data()
								bytesPerRow:(NSUInteger)width * 4 * sizeof(_Float16)];
	}
	else
	{
		[m_impl->colorTexture replaceRegion:MTLRegionMake2D(0, 0, (NSUInteger)width, (NSUInteger)height)
								mipmapLevel:0
								  withBytes:m_impl->colorPixels.data()
								bytesPerRow:(NSUInteger)width * 4];
	}
}
