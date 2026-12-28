// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

enum class eMonoLensCalibrationMenuState : int
{
	INVALID= -1,

	inactive= 0,
	capture= 1,
	processingCalibration= 2,
	testCalibration= 3,
	failedCalibration= 4,
	failedVideoStartStreamRequest= 5,
	pendingVideoStart= 6,

	COUNT
};

#define DESIRED_CAPTURE_BOARD_COUNT 12
