// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "IRemoteClientHost.h"
#include "MikanRemoteClientExport.h"

MIKAN_REMOTE_CLIENT_FUNC(IRemoteClientModule*)
AllocatePluginModule();
MIKAN_REMOTE_CLIENT_FUNC(void)
FreePluginModule(IRemoteClientModule* module);
