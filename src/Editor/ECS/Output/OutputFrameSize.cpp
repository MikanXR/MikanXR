// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "OutputFrameSize.h"

#include <algorithm>
#include <cmath>

namespace OutputFrameSize
{
bool computeFrameSizeForHeight(int sourceWidth, int sourceHeight, int height, int& outWidth, int& outHeight)
{
	if (sourceWidth <= 0 || sourceHeight <= 0)
	{
		outWidth= 0;
		outHeight= 0;
		return false;
	}

	if (height <= 0 || height == sourceHeight)
	{
		outWidth= sourceWidth;
		outHeight= sourceHeight;
		return true;
	}

	const int clampedHeight= std::clamp(height, k_minFrameHeight, k_maxFrameHeight) & ~1;
	const int width= static_cast<int>(std::lround(static_cast<double>(clampedHeight) * sourceWidth / sourceHeight));

	outWidth= std::max(width & ~1, 2);
	outHeight= clampedHeight;
	return true;
}

bool computeCompositeSize(int videoWidth, int videoHeight, int largestRequestedHeight, int& outWidth, int& outHeight)
{
	const int height= largestRequestedHeight > videoHeight ? largestRequestedHeight : 0;

	return computeFrameSizeForHeight(videoWidth, videoHeight, height, outWidth, outHeight);
}
} // namespace OutputFrameSize
