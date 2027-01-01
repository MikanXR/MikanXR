// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

// The sizes the composite and its outputs are built at. A size is stated as a height, and
// the width follows the source's aspect ratio, so every picture made from one video frame
// lines up with it.
namespace OutputFrameSize
{
inline constexpr int k_minFrameHeight= 64;
inline constexpr int k_maxFrameHeight= 4320;

// The frame of the given height at the source's aspect ratio, both dimensions even. A
// height of 0 or less, or the source's own, keeps the source size as it is. False when the
// source has no size.
bool computeFrameSizeForHeight(int sourceWidth, int sourceHeight, int height, int& outWidth, int& outHeight);

// The size a composite over the given video is built at: the video's, or the size of the
// largest height an output asked for when that is taller
bool computeCompositeSize(int videoWidth, int videoHeight, int largestRequestedHeight, int& outWidth, int& outHeight);
} // namespace OutputFrameSize
