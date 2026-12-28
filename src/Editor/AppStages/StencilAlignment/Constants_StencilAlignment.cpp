// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#include "Constants_StencilAlignment.h"

const std::string g_StencilAlignmentMenuStateStrings[(int)eStencilAlignmentMenuState::COUNT]= {
	"inactive",
	"pendingVideoStart",
	"failedVideoStartStreamRequest",
	"verifyInitialCameraSetup",
	"capturePixel",
	"captureVertex",
	"traceOutline",
	"review"};
const std::string* k_StencilAlignmentMenuStateStrings= g_StencilAlignmentMenuStateStrings;
