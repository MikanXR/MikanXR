// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "LightEnvironmentSystem.h"
#include "MikanObject.h"
#include "SelectionComponent.h"

// -- LightEnvironmentSystemDefinition -----
LightEnvironmentSystemDefinition::LightEnvironmentSystemDefinition(const std::string& configName,
																   IEntityIDAllocatorPtr idAllocator)
	: Super::MikanTypedObjectSystemDefinition(configName, idAllocator)
{
}

// -- LightEnvironmentSystem -----
LightEnvironmentSystem::LightEnvironmentSystem(ProjectManagerPtr ownerProjectManager)
	: Super::MikanTypedObjectSystem(ownerProjectManager)
{
}

void LightEnvironmentSystem::additionalComponentFactory(MikanObjectPtr ownerComponentObject,
														ComponentDefinitionPtr componentDefinition)
{
	// Selectable from the outliner only: a probe has no collider, since its sphere encloses the scene
	SelectionComponentPtr selectionComponent= ownerComponentObject->addComponent<SelectionComponent>();
	selectionComponent->setIsTransformGizmoAllowed(false);
}
