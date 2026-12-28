// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include <string>

enum class eAlignmentCalibrationMenuState : int
{
	INVALID= -1,

	inactive= 0,
	pendingVideoStart= 1,
	verifySetup= 2,
	capture= 3,
	testCalibration= 4,
	failedVideoStartStreamRequest= 5,
	measureDelay= 6,

	COUNT
};
extern const std::string* k_alignmentCalibrationMenuStateStrings;

enum class eAlignmentCalibrationViewpointMode : int
{
	INVALID= -1,

	calibration,
	stageView,
	xrView,

	COUNT
};
extern const std::string* k_alignmentCalibrationViewpointModeStrings;

#define DESIRED_CAPTURE_BOARD_COUNT 12
// Views of the stationary board a single-puck alignment is solved from
#define DESIRED_HAND_EYE_SAMPLE_COUNT 15
// A single-puck alignment fits poorly when its reprojection error exceeds this fraction of the frame width
#define MAX_HAND_EYE_ERROR_FRAME_FRACTION 0.004f
#define BOARD_NEW_LOCATION_PIXEL_DIST 100
