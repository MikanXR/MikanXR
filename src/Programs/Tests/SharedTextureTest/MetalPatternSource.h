// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include <cstdint>
#include <memory>

// The device depth each quadrant of a Metal pattern source's depth texture holds, and the
// planes a sender passes with it. A receiver works the packed value it expects from these.
constexpr float k_metalPatternDeviceDepth[4]= {0.1f, 0.5f, 0.9f, 0.99f};
constexpr float k_patternZNear= 0.1f;
constexpr float k_patternZFar= 100.f;

// The test pattern held in Metal textures, for sending through the Metal writer: a color
// texture redrawn for each frame index, BGRA or half float RGBA, and a depth texture of
// one device depth per quadrant. Row 0 of both is the top of the picture, as a Metal
// client renders.
class MetalPatternSource
{
public:
	MetalPatternSource(int width, int height, bool bHalfFloat);
	~MetalPatternSource();

	bool isValid() const;

	void* getDevice() const;       // id<MTLDevice>
	void* getColorTexture() const; // id<MTLTexture>, BGRA8Unorm or RGBA16Float
	void* getDepthTexture() const; // id<MTLTexture>, Depth32Float

	void drawPattern(uint32_t frameIndex);

private:
	struct Impl;
	std::unique_ptr<Impl> m_impl;
};
