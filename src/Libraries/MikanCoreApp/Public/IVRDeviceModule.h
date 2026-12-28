// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "IMikanModule.h"
#include "IVRDeviceManager.h"

class IVRDeviceModule : public IMikanModule
{
public:
	IVRDeviceModule()= default;

	virtual IVRDeviceManagerPtr createTrackingRuntime()= 0;
};
