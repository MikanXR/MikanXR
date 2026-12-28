// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "IMikanModule.h"
#include "MikanAVFVideoExport.h"
#include "IUsbVideoDeviceModule.h"

MIKAN_AVF_VIDEO_FUNC(IUsbVideoDeviceModule*)
AllocatePluginModule();
MIKAN_AVF_VIDEO_FUNC(void)
FreePluginModule(IUsbVideoDeviceModule* module);
