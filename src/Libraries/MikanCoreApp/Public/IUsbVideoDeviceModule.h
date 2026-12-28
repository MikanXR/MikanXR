// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "IMikanModule.h"
#include "IUsbVideoDeviceManager.h"

class IUsbVideoDeviceModule : public IMikanModule
{
public:
	IUsbVideoDeviceModule()= default;

	virtual IUsbVideoDeviceManagerPtr createUsbVideoDeviceManager()= 0;
};
