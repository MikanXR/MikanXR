// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "ComponentFwd.h"
#include "MikanTypedObjectSystem.h"
#include "MikanTypeFwd.h"
#include "ObjectSystemConfigFwd.h"
#include "SurfaceShapeComponent.h"

#include <memory>
#include <string>
#include <vector>

class SurfaceShapeSystemDefinition
	: public MikanTypedObjectSystemDefinition<SurfaceShapeComponent, SurfaceShapeDefinition, MikanShapeID>
{
public:
	using Super= MikanTypedObjectSystemDefinition<SurfaceShapeComponent, SurfaceShapeDefinition, MikanShapeID>;

	SurfaceShapeSystemDefinition(const std::string& configName, IEntityIDAllocatorPtr idAllocator);

	virtual configuru::Config writeToJSON();
	virtual void readFromJSON(const configuru::Config& pt);
};

class SurfaceShapeSystem : public MikanTypedObjectSystem<SurfaceShapeComponent, SurfaceShapeDefinition, MikanShapeID,
														 SurfaceShapeSystem, SurfaceShapeSystemDefinition>
{
public:
	using Super= MikanTypedObjectSystem<SurfaceShapeComponent, SurfaceShapeDefinition, MikanShapeID, SurfaceShapeSystem,
										SurfaceShapeSystemDefinition>;

	SurfaceShapeSystem(ProjectManagerPtr ownerObjectSystem);

	inline static const std::string k_objectSystemClassName= "SurfaceShapeSystem";
	virtual std::string getObjectSystemClassName() const { return k_objectSystemClassName; }

	inline SurfaceShapeComponentPtr getSurfaceShapeById(MikanShapeID shapeId) const
	{
		return Super::getTypedComponentById(shapeId);
	}

	inline SurfaceShapeComponentPtr getSurfaceShapeByName(const std::string& shapeName) const
	{
		return Super::getTypedComponentByName(shapeName);
	}

	void getSurfaceShapeComponentList(std::vector<SurfaceShapeComponentPtr>& outList) const;

	// -- IEntityAccessor ----
	virtual Serialization::StructTypeHandle getClientAPIValuesStructType() const override;

	// -- Lua Binding ----
	static void bindLuaFunctions(struct lua_State* L);

protected:
	virtual void additionalComponentFactory(MikanObjectPtr ownerComponentObject,
											ComponentDefinitionPtr componentDefinition) override;
};

using SurfaceShapeSystemPtr= std::shared_ptr<SurfaceShapeSystem>;
using SurfaceShapeSystemWeakPtr= std::weak_ptr<SurfaceShapeSystem>;
