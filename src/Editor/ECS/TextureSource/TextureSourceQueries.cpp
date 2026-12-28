// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#include "TextureSourceQueries.h"
#include "CEFTextureSourceSystem.h"
#include "RemoteClientTextureSourceSystem.h"
#include "RemoteSharedTextureSourceSystem.h"
#include "CEFTextureSourceComponent.h"
#include "RemoteClientTextureSourceComponent.h"
#include "RemoteSharedTextureSourceComponent.h"
#include "ClientTextureSourceSystem.h"
#include "ClientTextureSourceComponent.h"
#include "ProjectManager.h"
#include "SpoutTextureSourceSystem.h"
#include "SpoutTextureSourceComponent.h"

namespace TextureSourceQueries
{
TextureSourceComponentList getTextureSourceComponentList(ProjectManagerPtr projectManager)
{
	TextureSourceComponentList componentList;

	auto clientTextureSourceSystem= projectManager->getSystemOfType<ClientTextureSourceSystem>();
	auto clientTextureSourceComponents= clientTextureSourceSystem->getTextureSourceComponentList();
	componentList.insert(componentList.end(), clientTextureSourceComponents.begin(),
						 clientTextureSourceComponents.end());

	auto spoutTextureSourceSystem= projectManager->getSystemOfType<SpoutTextureSourceSystem>();
	auto spoutTextureSourceComponents= spoutTextureSourceSystem->getTextureSourceComponentList();
	componentList.insert(componentList.end(), spoutTextureSourceComponents.begin(), spoutTextureSourceComponents.end());

	auto cefTextureSourceSystem= projectManager->getSystemOfType<CEFTextureSourceSystem>();
	auto cefTextureSourceComponents= cefTextureSourceSystem->getTextureSourceComponentList();
	componentList.insert(componentList.end(), cefTextureSourceComponents.begin(), cefTextureSourceComponents.end());

	auto remoteSharedTextureSourceSystem= projectManager->getSystemOfType<RemoteSharedTextureSourceSystem>();
	auto remoteSharedTextureSourceComponents= remoteSharedTextureSourceSystem->getTextureSourceComponentList();
	componentList.insert(componentList.end(), remoteSharedTextureSourceComponents.begin(),
						 remoteSharedTextureSourceComponents.end());

	auto remoteClientTextureSourceSystem= projectManager->getSystemOfType<RemoteClientTextureSourceSystem>();
	auto remoteClientTextureSourceComponents= remoteClientTextureSourceSystem->getTextureSourceComponentList();
	componentList.insert(componentList.end(), remoteClientTextureSourceComponents.begin(),
						 remoteClientTextureSourceComponents.end());

	return componentList;
}

TextureSourceIdList getTextureSourceIdList(ProjectManagerPtr projectManager)
{
	TextureSourceIdList textureSourceIdList;

	auto clientTextureSourceSystem= projectManager->getSystemOfType<ClientTextureSourceSystem>();
	auto clientTextureSourceIds= clientTextureSourceSystem->getTextureSourceIdList();
	textureSourceIdList.insert(textureSourceIdList.end(), clientTextureSourceIds.begin(), clientTextureSourceIds.end());

	auto spoutTextureSourceSystem= projectManager->getSystemOfType<SpoutTextureSourceSystem>();
	auto spoutTextureSourceIds= spoutTextureSourceSystem->getTextureSourceIdList();
	textureSourceIdList.insert(textureSourceIdList.end(), spoutTextureSourceIds.begin(), spoutTextureSourceIds.end());

	auto cefTextureSourceSystem= projectManager->getSystemOfType<CEFTextureSourceSystem>();
	auto cefTextureSourceIds= cefTextureSourceSystem->getTextureSourceIdList();
	textureSourceIdList.insert(textureSourceIdList.end(), cefTextureSourceIds.begin(), cefTextureSourceIds.end());

	auto remoteSharedTextureSourceSystem= projectManager->getSystemOfType<RemoteSharedTextureSourceSystem>();
	auto remoteSharedTextureSourceIds= remoteSharedTextureSourceSystem->getTextureSourceIdList();
	textureSourceIdList.insert(textureSourceIdList.end(), remoteSharedTextureSourceIds.begin(),
							   remoteSharedTextureSourceIds.end());

	auto remoteClientTextureSourceSystem= projectManager->getSystemOfType<RemoteClientTextureSourceSystem>();
	auto remoteClientTextureSourceIds= remoteClientTextureSourceSystem->getTextureSourceIdList();
	textureSourceIdList.insert(textureSourceIdList.end(), remoteClientTextureSourceIds.begin(),
							   remoteClientTextureSourceIds.end());

	return textureSourceIdList;
}

TextureSourceComponentPtr getTextureSourceById(ProjectManagerPtr projectManager, MikanTextureSourceID textureSourceId)
{
	auto clientTextureSourceSystem= projectManager->getSystemOfType<ClientTextureSourceSystem>();
	auto clientTextureSourcePtr= clientTextureSourceSystem->getTypedComponentById(textureSourceId);
	if (clientTextureSourcePtr)
	{
		return clientTextureSourcePtr;
	}

	auto spoutTextureSourceSystem= projectManager->getSystemOfType<SpoutTextureSourceSystem>();
	auto spoutTextureSourcePtr= spoutTextureSourceSystem->getTypedComponentById(textureSourceId);
	if (spoutTextureSourcePtr)
	{
		return spoutTextureSourcePtr;
	}

	auto cefTextureSourceSystem= projectManager->getSystemOfType<CEFTextureSourceSystem>();
	auto cefTextureSourcePtr= cefTextureSourceSystem->getTypedComponentById(textureSourceId);
	if (cefTextureSourcePtr)
	{
		return cefTextureSourcePtr;
	}

	auto remoteSharedTextureSourceSystem= projectManager->getSystemOfType<RemoteSharedTextureSourceSystem>();
	auto remoteSharedTextureSourcePtr= remoteSharedTextureSourceSystem->getTypedComponentById(textureSourceId);
	if (remoteSharedTextureSourcePtr)
	{
		return remoteSharedTextureSourcePtr;
	}

	auto remoteClientTextureSourceSystem= projectManager->getSystemOfType<RemoteClientTextureSourceSystem>();
	auto remoteClientTextureSourcePtr= remoteClientTextureSourceSystem->getTypedComponentById(textureSourceId);
	if (remoteClientTextureSourcePtr)
	{
		return remoteClientTextureSourcePtr;
	}

	return TextureSourceComponentPtr();
}

eTextureSourceType getTextureSourceType(ProjectManagerPtr projectManager, MikanTextureSourceID textureSourceId)
{
	auto clientTextureSourceSystem= projectManager->getSystemOfType<ClientTextureSourceSystem>();
	auto clientTextureSourcePtr= clientTextureSourceSystem->getTypedComponentById(textureSourceId);
	if (clientTextureSourcePtr)
	{
		return eTextureSourceType::client;
	}

	auto spoutTextureSourceSystem= projectManager->getSystemOfType<SpoutTextureSourceSystem>();
	auto spoutTextureSourcePtr= spoutTextureSourceSystem->getTypedComponentById(textureSourceId);
	if (spoutTextureSourcePtr)
	{
		return eTextureSourceType::spout;
	}

	auto cefTextureSourceSystem= projectManager->getSystemOfType<CEFTextureSourceSystem>();
	auto cefTextureSourcePtr= cefTextureSourceSystem->getTypedComponentById(textureSourceId);
	if (cefTextureSourcePtr)
	{
		return eTextureSourceType::cef;
	}

	auto remoteSharedTextureSourceSystem= projectManager->getSystemOfType<RemoteSharedTextureSourceSystem>();
	auto remoteSharedTextureSourcePtr= remoteSharedTextureSourceSystem->getTypedComponentById(textureSourceId);
	if (remoteSharedTextureSourcePtr)
	{
		return eTextureSourceType::remoteShared;
	}

	auto remoteClientTextureSourceSystem= projectManager->getSystemOfType<RemoteClientTextureSourceSystem>();
	auto remoteClientTextureSourcePtr= remoteClientTextureSourceSystem->getTypedComponentById(textureSourceId);
	if (remoteClientTextureSourcePtr)
	{
		return eTextureSourceType::remoteClient;
	}

	return eTextureSourceType::INVALID;
}

bool removeTextureSource(ProjectManagerPtr projectManager, MikanTextureSourceID textureSourceId)
{
	switch (getTextureSourceType(projectManager, textureSourceId))
	{
	case eTextureSourceType::client:
	{
		auto clientTextureSourceSystem= projectManager->getSystemOfType<ClientTextureSourceSystem>();
		return clientTextureSourceSystem->removeObjectByPrimaryComponentId(textureSourceId);
	}
	case eTextureSourceType::spout:
	{
		auto spoutTextureSourceSystem= projectManager->getSystemOfType<SpoutTextureSourceSystem>();
		return spoutTextureSourceSystem->removeObjectByPrimaryComponentId(textureSourceId);
	}
	case eTextureSourceType::cef:
	{
		auto cefTextureSourceSystem= projectManager->getSystemOfType<CEFTextureSourceSystem>();
		return cefTextureSourceSystem->removeObjectByPrimaryComponentId(textureSourceId);
	}
	case eTextureSourceType::remoteShared:
	{
		auto remoteSharedTextureSourceSystem= projectManager->getSystemOfType<RemoteSharedTextureSourceSystem>();
		return remoteSharedTextureSourceSystem->removeObjectByPrimaryComponentId(textureSourceId);
	}
	case eTextureSourceType::remoteClient:
	{
		auto remoteClientTextureSourceSystem= projectManager->getSystemOfType<RemoteClientTextureSourceSystem>();
		return remoteClientTextureSourceSystem->removeObjectByPrimaryComponentId(textureSourceId);
	}
	}

	return false;
}
} // namespace TextureSourceQueries
