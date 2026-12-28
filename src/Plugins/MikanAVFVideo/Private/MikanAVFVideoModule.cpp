// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "MikanAVFVideoModule.h"
#include "MikanAVFVideoDeviceManager.h"
#include "IUsbVideoDeviceModule.h"

class MikanAVFVideoModule : public IUsbVideoDeviceModule
{
public:
	// AVFoundation is a system framework with no library to bring up
	bool startup() override { return true; }
	void shutdown() override {}

	virtual IUsbVideoDeviceManagerPtr createUsbVideoDeviceManager() override
	{
		return std::make_shared<MikanAVFVideoDeviceManager>();
	}
};

// C-API
IUsbVideoDeviceModule* AllocatePluginModule() { return new MikanAVFVideoModule(); }

void FreePluginModule(IUsbVideoDeviceModule* module) { delete module; }
