// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "IMikanModule.h"
#include "MikanV4L2VideoExport.h"
#include "IUsbVideoDeviceModule.h"

MIKAN_V4L2_VIDEO_FUNC(IUsbVideoDeviceModule*)
AllocatePluginModule();
MIKAN_V4L2_VIDEO_FUNC(void)
FreePluginModule(IUsbVideoDeviceModule* module);
