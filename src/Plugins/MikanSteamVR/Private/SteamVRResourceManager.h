// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include <string>
#include <map>

class SteamVRResourceManager
{
public:
	SteamVRResourceManager();
	virtual ~SteamVRResourceManager();

	void init(class IMkGraphicsContext* ownerWindow);
	void cleanup();

	// The cached model of that name, which is still loading when it is new
	class SteamVRRenderModelResource* fetchRenderModel(const std::string& renderModelName);
	// Moves every model that is still loading one step along (main thread only)
	void updatePendingRenderModels();

private:
	class IMkGraphicsContext* m_ownerContext= nullptr;
	std::map<std::string, class SteamVRRenderModelResource*> m_renderModelCache;
};