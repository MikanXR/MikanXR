// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#include "RemoteClientTextureSourceSystem.h"
#include "RemoteClientTextureSourceComponent.h"

// -- RemoteClientTextureSourceSystemDefinition -----
RemoteClientTextureSourceSystemDefinition::RemoteClientTextureSourceSystemDefinition(const std::string& configName,
																					 IEntityIDAllocatorPtr idAllocator)
	: Super::MikanTypedObjectSystemDefinition(configName, idAllocator)
{
}

// -- RemoteClientTextureSourceSystem -----
RemoteClientTextureSourceSystem::RemoteClientTextureSourceSystem(ProjectManagerPtr ownerObjectSystem)
	: Super::MikanTypedObjectSystem(ownerObjectSystem)
{
}

TextureSourceComponentList RemoteClientTextureSourceSystem::getTextureSourceComponentList() const
{
	TextureSourceComponentList textureSourceComponentList;
	for (const auto& it : Super::getComponentMap())
	{
		TextureSourceComponentPtr componentPtr= it.second.lock();
		if (componentPtr)
		{
			textureSourceComponentList.push_back(componentPtr);
		}
	}
	return textureSourceComponentList;
}

TextureSourceIdList RemoteClientTextureSourceSystem::getTextureSourceIdList() const
{
	TextureSourceIdList textureSourceIdList;
	for (const auto& it : Super::getComponentMap())
	{
		RemoteClientTextureSourceComponentPtr componentPtr= it.second.lock();
		if (componentPtr)
		{
			textureSourceIdList.push_back(componentPtr->getTextureSourceId());
		}
	}
	return textureSourceIdList;
}
