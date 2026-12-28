// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#include "CameraObjectSystem.h"
#include "IconColliderComponent.h"
#include "MikanObject.h"
#include "SelectionComponent.h"

#include "lua.hpp"
#include "LuaBridge/LuaBridge.h"

// -- CameraObjectSystemDefinition -----
CameraObjectSystemDefinition::CameraObjectSystemDefinition(const std::string& configName,
														   IEntityIDAllocatorPtr idAllocator)
	: Super::MikanTypedObjectSystemDefinition(configName, idAllocator)
{
}

// -- CameraObjectSystem -----
CameraObjectSystem::CameraObjectSystem(ProjectManagerPtr ownerObjectSystem)
	: Super::MikanTypedObjectSystem(ownerObjectSystem)
{
}

void CameraObjectSystem::additionalComponentFactory(MikanObjectPtr ownerComponentObject,
													ComponentDefinitionPtr componentDefinition)
{
	// Scaling a camera would scale its view matrix, so the gizmo only moves and turns it
	SelectionComponentPtr selectionComponent= ownerComponentObject->addComponent<SelectionComponent>();
	selectionComponent->setIsGizmoScaleAllowed(false);

	IconColliderComponent::addToObject(ownerComponentObject);
}

// -- Lua Binding ----
void CameraObjectSystem::bindLuaFunctions(struct lua_State* L)
{
	luabridge::getGlobalNamespace(L)
		.beginClass<CameraObjectSystem>("CameraObjectSystem")
		.addFunction("getCameraById", [](CameraObjectSystem* s, int id) -> CameraComponent*
					 { return s->getCameraById(static_cast<MikanCameraID>(id)).get(); })
		.addFunction("getCameraByName", [](CameraObjectSystem* s, const std::string& name) -> CameraComponent*
					 { return s->getCameraByName(name).get(); })
		.addFunction("getCameraCount",
					 [](CameraObjectSystem* s) -> int { return static_cast<int>(s->getComponentMap().size()); })
		.addFunction("getCameraAtIndex",
					 [](CameraObjectSystem* s, int i) -> CameraComponent*
					 {
						 int n= 0;
						 for (auto& [id, wp] : s->getComponentMap())
							 if (n++ == i)
								 return wp.lock().get();
						 return nullptr;
					 })
		.endClass();
}
