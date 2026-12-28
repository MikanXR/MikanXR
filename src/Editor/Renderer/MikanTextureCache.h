// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include "AssetFwd.h"
#include "MikanRendererFwd.h"
#include "IMkTextureCache.h"

#include <filesystem>
#include <memory>
#include <string>
#include <map>

#define INTERNAL_TEXTURE_WHITE_RGB "Internal_White_RGB"
#define INTERNAL_TEXTURE_BLACK_RGB "Internal_Black_RGB"
#define INTERNAL_TEXTURE_WHITE_RGBA "Internal_White_RGBA"
#define INTERNAL_TEXTURE_BLACK_RGBA "Internal_Black_RGBA"
#define INTERNAL_TEXTURE_BLACK_RGBA_TRANSPARENT "Internal_Black_RGBA_Transparent"
#define INTERNAL_MISSING_TEXTURE_RGBA "Internal_Missing_Texture_RGBA"

class MikanTextureCache
{
public:
	MikanTextureCache()= delete;
	MikanTextureCache(IMkGraphicsContext* graphicsContext);

	IMkTexturePtr loadTextureAssetReference(TextureAssetReferencePtr textureAssetRef);

	virtual bool startup();
	virtual void shutdown();
	virtual IMkTexturePtr tryGetTextureByName(const std::string& textureName);
	virtual IMkTexturePtr loadTexturePath(const std::filesystem::path& texturePath,
										  const std::string& overrideName= "");
	virtual bool removeTexureFromCache(IMkTexturePtr texture);

private:
	IMkTextureCache* m_textureCache;
};