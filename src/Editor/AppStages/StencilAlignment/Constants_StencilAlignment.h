// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include <string>

enum class eStencilAlignmentMenuState : int
{
	INVALID= -1,

	inactive,
	pendingVideoStart,
	failedVideoStartStreamRequest,
	verifyInitialCameraSetup,
	// The video frame is held from here on
	capturePixel,
	captureVertex,
	traceOutline,
	review,

	COUNT
};
extern const std::string* k_StencilAlignmentMenuStateStrings;
