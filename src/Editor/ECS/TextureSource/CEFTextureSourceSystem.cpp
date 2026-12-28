// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#include "CEFTextureSourceSystem.h"
#include "CEFTextureSourceComponent.h"

#include "lua.hpp"
#include "LuaBridge/LuaBridge.h"

// -- CEFTextureSourceSystemDefinition -----
CEFTextureSourceSystemDefinition::CEFTextureSourceSystemDefinition(const std::string& configName,
																   IEntityIDAllocatorPtr idAllocator)
	: Super::MikanTypedObjectSystemDefinition(configName, idAllocator)
{
}

// -- CEFTextureSourceSystem -----
CEFTextureSourceSystem::CEFTextureSourceSystem(ProjectManagerPtr ownerObjectSystem)
	: Super::MikanTypedObjectSystem(ownerObjectSystem)
{
}

TextureSourceComponentList CEFTextureSourceSystem::getTextureSourceComponentList() const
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

TextureSourceIdList CEFTextureSourceSystem::getTextureSourceIdList() const
{
	TextureSourceIdList textureSourceIdList;
	for (const auto& it : Super::getComponentMap())
	{
		CEFTextureSourceComponentPtr componentPtr= it.second.lock();
		if (componentPtr)
		{
			textureSourceIdList.push_back(componentPtr->getTextureSourceId());
		}
	}
	return textureSourceIdList;
}

// -- Lua Binding ----
void CEFTextureSourceSystem::bindLuaFunctions(struct lua_State* L)
{
	luabridge::getGlobalNamespace(L)
		.beginClass<CEFTextureSourceSystem>("CEFTextureSourceSystem")
		.addFunction("getTextureSourceById", [](CEFTextureSourceSystem* s, int id) -> CEFTextureSourceComponent*
					 { return s->getTypedComponentById(static_cast<MikanTextureSourceID>(id)).get(); })
		.addFunction("getTextureSourceByName",
					 [](CEFTextureSourceSystem* s, const std::string& name) -> CEFTextureSourceComponent*
					 { return s->getTypedComponentByName(name).get(); })
		.addFunction("getTextureSourceCount",
					 [](CEFTextureSourceSystem* s) -> int { return static_cast<int>(s->getComponentMap().size()); })
		.addFunction("getTextureSourceAtIndex",
					 [](CEFTextureSourceSystem* s, int i) -> CEFTextureSourceComponent*
					 {
						 int n= 0;
						 for (auto& [id, wp] : s->getComponentMap())
							 if (n++ == i)
								 return wp.lock().get();
						 return nullptr;
					 })
		.endClass();
}
