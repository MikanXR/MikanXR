#include "RemoteSpoutTextureSourceSystem.h"
#include "RemoteSpoutTextureSourceComponent.h"

// -- RemoteSpoutTextureSourceSystemDefinition -----
RemoteSpoutTextureSourceSystemDefinition::RemoteSpoutTextureSourceSystemDefinition(const std::string& configName,
																				   IEntityIDAllocatorPtr idAllocator)
	: Super::MikanTypedObjectSystemDefinition(configName, idAllocator)
{
}

// -- RemoteSpoutTextureSourceSystem -----
RemoteSpoutTextureSourceSystem::RemoteSpoutTextureSourceSystem(ProjectManagerPtr ownerObjectSystem)
	: Super::MikanTypedObjectSystem(ownerObjectSystem)
{
}

TextureSourceComponentList RemoteSpoutTextureSourceSystem::getTextureSourceComponentList() const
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

TextureSourceIdList RemoteSpoutTextureSourceSystem::getTextureSourceIdList() const
{
	TextureSourceIdList textureSourceIdList;
	for (const auto& it : Super::getComponentMap())
	{
		RemoteSpoutTextureSourceComponentPtr componentPtr= it.second.lock();
		if (componentPtr)
		{
			textureSourceIdList.push_back(componentPtr->getTextureSourceId());
		}
	}
	return textureSourceIdList;
}
