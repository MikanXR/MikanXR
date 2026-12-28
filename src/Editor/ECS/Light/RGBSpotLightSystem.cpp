// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#include "RGBSpotLightSystem.h"
#include "IconColliderComponent.h"
#include "MikanCoreTypes.h"
#include "MikanObject.h"
#include "SelectionComponent.h"
#include "Transform.h"

#include "lua.hpp"
#include "LuaBridge/LuaBridge.h"

// -- RGBSpotLightSystemDefinition -----
RGBSpotLightSystemDefinition::RGBSpotLightSystemDefinition(const std::string& configName,
														   IEntityIDAllocatorPtr idAllocator)
	: Super::MikanTypedObjectSystemDefinition(configName, idAllocator)
{
}

// -- RGBSpotLightSystem -----
RGBSpotLightSystem::RGBSpotLightSystem(ProjectManagerPtr ownerProjectManager)
	: Super::MikanTypedObjectSystem(ownerProjectManager)
{
}

void RGBSpotLightSystem::additionalComponentFactory(MikanObjectPtr ownerComponentObject,
													ComponentDefinitionPtr componentDefinition)
{
	// The light is clicked through its viewport icon
	ownerComponentObject->addComponent<SelectionComponent>();
	IconColliderComponent::addToObject(ownerComponentObject);

	RGBSpotLightComponentPtr lightComponentPtr= ownerComponentObject->getComponentOfType<RGBSpotLightComponent>();
	if (lightComponentPtr)
		lightComponentPtr->rebuildConeMesh();
}

RGBSpotLightComponentPtr RGBSpotLightSystem::createLight(MikanStageID stageId, const std::string& name)
{
	return addNewObjectByTypedDefinition(
		[stageId, name](auto def)
		{
			def->setOwnerStageId(stageId);
			def->setParentTransformId(stageId);
			def->setRelativeTransform(GlmTransform());
			if (!name.empty())
				def->setComponentName(name);
			return true;
		});
}

bool RGBSpotLightSystem::removeLight(MikanLightID lightId) { return removeObjectByPrimaryComponentId(lightId); }

void RGBSpotLightSystem::getEnabledStageLights(MikanStageID stageId,
											   std::vector<RGBSpotLightComponentPtr>& outLights) const
{
	outLights.clear();
	if (stageId == INVALID_MIKAN_ID)
		return;

	for (const auto& lightPair : getComponentMap())
	{
		RGBSpotLightComponentPtr light= lightPair.second.lock();
		if (!light)
			continue;

		if (isEnabledStageLight(*light->getRGBSpotLightDefinition(), stageId))
		{
			outLights.push_back(light);
		}
	}
}

bool RGBSpotLightSystem::isEnabledStageLight(const RGBSpotLightDefinition& definition, MikanStageID stageId)
{
	return stageId != INVALID_MIKAN_ID && !definition.getIsDisabled() && definition.getOwnerStageId() == stageId;
}

void RGBSpotLightSystem::renderConeVolumes(IMkGraphicsContext* graphicsContext, MikanCameraPtr viewportCamera) const
{
	visitComponents([graphicsContext, viewportCamera](RGBSpotLightComponentPtr light)
					{ light->renderConeVolume(graphicsContext, viewportCamera); });
}

// -- Lua Binding ----
void RGBSpotLightSystem::bindLuaFunctions(struct lua_State* L)
{
	luabridge::getGlobalNamespace(L)
		.beginClass<RGBSpotLightSystem>("RGBSpotLightSystem")
		.addFunction("getLightById", [](RGBSpotLightSystem* s, int id) -> RGBSpotLightComponent*
					 { return s->getLightById(static_cast<MikanLightID>(id)).get(); })
		.addFunction("getLightByName", [](RGBSpotLightSystem* s, const std::string& name) -> RGBSpotLightComponent*
					 { return s->getLightByName(name).get(); })
		.addFunction("getLightCount",
					 [](RGBSpotLightSystem* s) -> int { return static_cast<int>(s->getComponentMap().size()); })
		.addFunction("getLightAtIndex",
					 [](RGBSpotLightSystem* s, int i) -> RGBSpotLightComponent*
					 {
						 int n= 0;
						 for (auto& [id, wp] : s->getComponentMap())
							 if (n++ == i)
								 return wp.lock().get();
						 return nullptr;
					 })
		.addFunction("createLight",
					 [](RGBSpotLightSystem* s, int stageId, const std::string& name) -> RGBSpotLightComponent*
					 { return s->createLight(static_cast<MikanStageID>(stageId), name).get(); })
		.addFunction("removeLight", [](RGBSpotLightSystem* s, int lightId) -> bool
					 { return s->removeLight(static_cast<MikanLightID>(lightId)); })
		.endClass();
}