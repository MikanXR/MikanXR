// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include <algorithm>
#include <cmath>

// Node settings that count pixels are stored in video pixels, and the passes they drive
// run in buffers that may be larger or smaller than the video. These scale one to the other.
namespace VideoPixelRadius
{
// The radius range the depth min/max shaders clamp to (getPTDepthMinMaxHShaderCode and
// getPTDepthMinMaxVShaderCode), which hold the same numbers as literals
constexpr int k_minPassRadius= 1;
constexpr int k_maxPassRadius= 256;

// A stored radius in the pixels of a buffer this wide, held to [k_minPassRadius, maxRadius].
// With no video width known the stored radius is taken as buffer pixels.
inline int scaleToBuffer(int storedRadius, int bufferWidth, int videoWidth, int maxRadius= k_maxPassRadius)
{
	int radius= storedRadius;
	if (bufferWidth > 0 && videoWidth > 0)
	{
		radius= (int)std::lround((double)storedRadius * (double)bufferWidth / (double)videoWidth);
	}

	return std::clamp(radius, k_minPassRadius, maxRadius);
}
} // namespace VideoPixelRadius
