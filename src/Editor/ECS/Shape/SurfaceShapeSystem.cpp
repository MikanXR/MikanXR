// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "SurfaceShapeSystem.h"
#include "MikanObject.h"
#include "MikanShapeTypes.h"
#include "SelectionComponent.h"

#include "lua.hpp"
#include "LuaBridge/LuaBridge.h"

// -- SurfaceShapeSystemDefinition -----
SurfaceShapeSystemDefinition::SurfaceShapeSystemDefinition(const std::string& configName,
														   IEntityIDAllocatorPtr idAllocator)
	: Super::MikanTypedObjectSystemDefinition(configName, idAllocator)
{
}

configuru::Config SurfaceShapeSystemDefinition::writeToJSON() { return Super::writeToJSON(); }

void SurfaceShapeSystemDefinition::readFromJSON(const configuru::Config& pt) { Super::readFromJSON(pt); }

// -- SurfaceShapeSystem ----
SurfaceShapeSystem::SurfaceShapeSystem(ProjectManagerPtr ownerObjectSystem)
	: Super::MikanTypedObjectSystem(ownerObjectSystem)
{
}

// -- IEntityAccessor ----
Serialization::StructTypeHandle SurfaceShapeSystem::getClientAPIValuesStructType() const
{
	return &MikanSurfaceShapeSystemValues::staticGetArchetype();
}

void SurfaceShapeSystem::getSurfaceShapeComponentList(std::vector<SurfaceShapeComponentPtr>& outList) const
{
	outList.clear();
	for (const auto& pair : Super::getComponentMap())
	{
		SurfaceShapeComponentPtr comp= pair.second.lock();
		if (comp)
			outList.push_back(comp);
	}
}

void SurfaceShapeSystem::additionalComponentFactory(MikanObjectPtr ownerComponentObject,
													ComponentDefinitionPtr componentDefinition)
{
	// The mesh collider follows the bent mesh, so SurfaceShapeComponent makes it with the mesh
	ownerComponentObject->addComponent<SelectionComponent>();
}

// -- Lua Binding ----
void SurfaceShapeSystem::bindLuaFunctions(struct lua_State* L)
{
	luabridge::getGlobalNamespace(L)
		.beginClass<SurfaceShapeSystem>("SurfaceShapeSystem")
		.addFunction("getSurfaceShapeById", [](SurfaceShapeSystem* s, int id) -> SurfaceShapeComponent*
					 { return s->getSurfaceShapeById(static_cast<MikanShapeID>(id)).get(); })
		.addFunction("getSurfaceShapeByName",
					 [](SurfaceShapeSystem* s, const std::string& name) -> SurfaceShapeComponent*
					 { return s->getSurfaceShapeByName(name).get(); })
		.addFunction("getSurfaceShapeCount",
					 [](SurfaceShapeSystem* s) -> int { return static_cast<int>(s->getComponentMap().size()); })
		.addFunction("getSurfaceShapeAtIndex",
					 [](SurfaceShapeSystem* s, int i) -> SurfaceShapeComponent*
					 {
						 int n= 0;
						 for (auto& [id, wp] : s->getComponentMap())
							 if (n++ == i)
								 return wp.lock().get();
						 return nullptr;
					 })
		.endClass();
}
