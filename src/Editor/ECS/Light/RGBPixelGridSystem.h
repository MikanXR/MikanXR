// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include "ComponentFwd.h"
#include "LightSystemFwd.h"
#include "MikanLightTypes.h"
#include "MikanTypedObjectSystem.h"
#include "ObjectSystemConfigFwd.h"
#include "RGBPixelGridComponent.h"

#include <memory>
#include <string>
#include <vector>

class IDMXManager;

// -- RGBPixelGridSystemDefinition -----
class RGBPixelGridSystemDefinition
	: public MikanTypedObjectSystemDefinition<RGBPixelGridComponent, RGBPixelGridDefinition, MikanLightID>
{
public:
	using Super= MikanTypedObjectSystemDefinition<RGBPixelGridComponent, RGBPixelGridDefinition, MikanLightID>;

	RGBPixelGridSystemDefinition(const std::string& configName, IEntityIDAllocatorPtr idAllocator);
};

// -- RGBPixelGridSystem -----
class RGBPixelGridSystem : public MikanTypedObjectSystem<RGBPixelGridComponent, RGBPixelGridDefinition, MikanLightID,
														 RGBPixelGridSystem, RGBPixelGridSystemDefinition>
{
public:
	using Super= MikanTypedObjectSystem<RGBPixelGridComponent, RGBPixelGridDefinition, MikanLightID, RGBPixelGridSystem,
										RGBPixelGridSystemDefinition>;

	RGBPixelGridSystem(ProjectManagerPtr ownerProjectManager);

	inline static const std::string k_objectSystemClassName= "RGBPixelGridSystem";
	virtual std::string getObjectSystemClassName() const override { return k_objectSystemClassName; }

	inline RGBPixelGridComponentPtr getGridById(MikanLightID gridId) const
	{
		return Super::getTypedComponentById(gridId);
	}
	inline RGBPixelGridComponentPtr getGridByName(const std::string& name) const
	{
		return Super::getTypedComponentByName(name);
	}

	// The enabled grids of a stage, in grid id order, the set a scene on that stage is lit by. Empty for an invalid
	// stage id.
	void getEnabledStageGrids(MikanStageID stageId, std::vector<RGBPixelGridComponentPtr>& outGrids) const;
	// Whether a grid belongs to that set: not disabled, and owned by that stage, which is a valid id
	static bool isEnabledStageGrid(const RGBPixelGridDefinition& definition, MikanStageID stageId);

protected:
	virtual void additionalComponentFactory(MikanObjectPtr ownerComponentObject,
											ComponentDefinitionPtr componentDefinition) override;
};
