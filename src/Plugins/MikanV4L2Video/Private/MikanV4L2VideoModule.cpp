// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "MikanV4L2VideoModule.h"
#include "MikanV4L2VideoDeviceManager.h"
#include "IUsbVideoDeviceModule.h"

class MikanV4L2VideoModule : public IUsbVideoDeviceModule
{
public:
	// V4L2 is a kernel interface with no library to bring up
	bool startup() override { return true; }
	void shutdown() override {}

	virtual IUsbVideoDeviceManagerPtr createUsbVideoDeviceManager() override
	{
		return std::make_shared<MikanV4L2VideoDeviceManager>();
	}
};

// C-API
IUsbVideoDeviceModule* AllocatePluginModule() { return new MikanV4L2VideoModule(); }

void FreePluginModule(IUsbVideoDeviceModule* module) { delete module; }
