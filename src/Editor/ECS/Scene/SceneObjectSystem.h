// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include "CommonConfig.h"
#include "ComponentFwd.h"
#include "MikanTypeFwd.h"
#include "MikanObjectSystem.h"
#include "MikanTypedObjectSystemDefinition.h"
#include "MikanTypedObjectSystem.h"
#include "MulticastDelegate.h"
#include "ObjectSystemFwd.h"
#include "ObjectSystemConfigFwd.h"
#include "SceneComponent.h"
#include "SceneFwd.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

#include <glm/glm.hpp>
#include <glm/ext/matrix_float4x4.hpp>

class GlmTransform;

class SceneObjectSystemDefinition
	: public MikanTypedObjectSystemDefinition<SceneComponent, SceneComponentDefinition, MikanSceneID>
{
public:
	using Super= MikanTypedObjectSystemDefinition<SceneComponent, SceneComponentDefinition, MikanSceneID>;

	SceneObjectSystemDefinition(const std::string& configName, IEntityIDAllocatorPtr idAllocator);

	virtual configuru::Config writeToJSON();
	virtual void readFromJSON(const configuru::Config& pt);

	static const std::string k_currentSceneIdPropertyId;
	inline MikanSceneID getCurrentSceneId() const { return m_currentSceneId; }
	void setCurrentSceneId(MikanSceneID sceneId);

private:
	MikanSceneID m_currentSceneId= -1;
};

class SceneObjectSystem : public MikanTypedObjectSystem<SceneComponent, SceneComponentDefinition, MikanSceneID,
														SceneObjectSystem, SceneObjectSystemDefinition>
{
public:
	using Super= MikanTypedObjectSystem<SceneComponent, SceneComponentDefinition, MikanSceneID, SceneObjectSystem,
										SceneObjectSystemDefinition>;

	SceneObjectSystem(ProjectManagerPtr ownerObjectSystem);

	inline static const std::string k_objectSystemClassName= "SceneObjectSystem";
	virtual std::string getObjectSystemClassName() const { return k_objectSystemClassName; }

	virtual bool init(MikanObjectSystemDefinitionPtr definitionPtr) override;
	virtual void dispose() override;

	// Creates a scene together with the compositor it owns, as one undo step. Every
	// create path routes here, so no scene exists without its compositor.
	SceneComponentPtr addNewScene(DefinitionInitFunction definitionInit= {});
	virtual MikanComponentPtr addNewObjectByUntypedDefinition(const std::string& primaryComponentClass,
															  Serialization::PolymorphicObjectPtr initParams) override;
	virtual MikanComponentPtr addNewObjectWithDefaultDefinition(const std::string& primaryComponentClass) override;
	// Destroys the scene's compositor and lighting probe with it, as one undo step
	virtual bool deleteObject(MikanObjectPtr objectPtr) override;

	MikanSceneID getCurrentSceneId() const;
	SceneComponentPtr getCurrentScene() const;
	void setCurrentScene(SceneComponentPtr scene);
	void setCurrentSceneById(MikanSceneID sceneId);

	inline SceneComponentPtr getSceneById(MikanSceneID sceneId) const { return Super::getTypedComponentById(sceneId); }
	inline SceneComponentPtr getSceneByName(const std::string& sceneName) const
	{
		return Super::getTypedComponentByName(sceneName);
	}

	// Writes the current scene's lighting preset to its fixture group. With a group
	// id it does so only when the preset addresses that group, which is how a
	// sequence ending falls back to it. A sequence still playing on the preset's
	// group holds the fixtures, so the preset waits for that one to end.
	void applyCurrentSceneLightingPreset(MikanDMXFixtureGroupID groupId= INVALID_MIKAN_ID);

	MulticastDelegate<void(SceneComponentPtr oldScene)> OnSceneDeactivated;
	MulticastDelegate<void(SceneComponentPtr newScene)> OnSceneActivated;

	// -- Lua Binding ----
	static void bindLuaFunctions(struct lua_State* L);

	// -- IEntityAccessor ----
	virtual Serialization::StructTypeHandle getClientAPIValuesStructType() const override;

	// -- IPropertyInterface ----
	static void getPropertyDescriptors(std::vector<PropertyDescriptorConstPtr>& outDescriptors);
	virtual bool getPropertyValue(const std::string& propertyName, MikanVariant& outValue) const override;
	virtual bool setPropertyValue(const std::string& propertyName, const MikanVariant& inValue) override;

protected:
	void onProjectLoaded(ProjectManagerPtr newProject);
};