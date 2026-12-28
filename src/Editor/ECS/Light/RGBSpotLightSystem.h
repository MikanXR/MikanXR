// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include "ComponentFwd.h"
#include "DMXManagerConfig.h"
#include "LightSystemFwd.h"
#include "MikanLightTypes.h"
#include "MikanTypedObjectSystem.h"
#include "ObjectSystemConfigFwd.h"
#include "RGBSpotLightComponent.h"

#include <memory>
#include <string>
#include <vector>

// -- RGBSpotLightSystemDefinition -----
class RGBSpotLightSystemDefinition
	: public MikanTypedObjectSystemDefinition<RGBSpotLightComponent, RGBSpotLightDefinition, MikanLightID>
{
public:
	using Super= MikanTypedObjectSystemDefinition<RGBSpotLightComponent, RGBSpotLightDefinition, MikanLightID>;

	RGBSpotLightSystemDefinition(const std::string& configName, IEntityIDAllocatorPtr idAllocator);
};

// -- RGBSpotLightSystem -----
class RGBSpotLightSystem : public MikanTypedObjectSystem<RGBSpotLightComponent, RGBSpotLightDefinition, MikanLightID,
														 RGBSpotLightSystem, RGBSpotLightSystemDefinition>
{
public:
	using Super= MikanTypedObjectSystem<RGBSpotLightComponent, RGBSpotLightDefinition, MikanLightID, RGBSpotLightSystem,
										RGBSpotLightSystemDefinition>;

	RGBSpotLightSystem(ProjectManagerPtr ownerProjectManager);

	inline static const std::string k_objectSystemClassName= "RGBSpotLightSystem";
	virtual std::string getObjectSystemClassName() const override { return k_objectSystemClassName; }

	inline RGBSpotLightComponentPtr getLightById(MikanLightID lightId) const
	{
		return Super::getTypedComponentById(lightId);
	}
	inline RGBSpotLightComponentPtr getLightByName(const std::string& name) const
	{
		return Super::getTypedComponentByName(name);
	}

	RGBSpotLightComponentPtr createLight(MikanStageID stageId, const std::string& name);
	bool removeLight(MikanLightID lightId);

	// The enabled lights of a stage, in light id order, which is the set a scene on that stage is lit by. Empty for an
	// invalid stage id.
	void getEnabledStageLights(MikanStageID stageId, std::vector<RGBSpotLightComponentPtr>& outLights) const;
	// Whether a light belongs to that set: not disabled, and owned by that stage, which is a valid id
	static bool isEnabledStageLight(const RGBSpotLightDefinition& definition, MikanStageID stageId);

	// The selected light's additive cone, for the translucent pass after the scene
	void renderConeVolumes(IMkGraphicsContext* graphicsContext, MikanCameraPtr viewportCamera) const;

	// -- Lua Binding ----
	static void bindLuaFunctions(struct lua_State* L);

protected:
	virtual void additionalComponentFactory(MikanObjectPtr ownerComponentObject,
											ComponentDefinitionPtr componentDefinition) override;
};
