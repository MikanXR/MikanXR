// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include "ComponentFwd.h"
#include "MikanTypedObjectSystem.h"
#include "MikanTextureSourceTypes.h"
#include "ObjectSystemConfigFwd.h"
#include "RemoteClientTextureSourceComponent.h"
#include "TextureSourceQueries.h"

#include <string>

class RemoteClientTextureSourceSystemDefinition
	: public MikanTypedObjectSystemDefinition<RemoteClientTextureSourceComponent, RemoteClientTextureSourceDefinition,
											  MikanTextureSourceID>
{
public:
	using Super= MikanTypedObjectSystemDefinition<RemoteClientTextureSourceComponent,
												  RemoteClientTextureSourceDefinition, MikanTextureSourceID>;

	RemoteClientTextureSourceSystemDefinition(const std::string& configName, IEntityIDAllocatorPtr idAllocator);
};

class RemoteClientTextureSourceSystem
	: public MikanTypedObjectSystem<RemoteClientTextureSourceComponent, RemoteClientTextureSourceDefinition,
									MikanTextureSourceID, RemoteClientTextureSourceSystem,
									RemoteClientTextureSourceSystemDefinition>
{
public:
	using Super= MikanTypedObjectSystem<RemoteClientTextureSourceComponent, RemoteClientTextureSourceDefinition,
										MikanTextureSourceID, RemoteClientTextureSourceSystem,
										RemoteClientTextureSourceSystemDefinition>;

	RemoteClientTextureSourceSystem(ProjectManagerPtr ownerObjectSystem);

	inline static const std::string k_objectSystemClassName= "RemoteClientTextureSourceSystem";
	virtual std::string getObjectSystemClassName() const { return k_objectSystemClassName; }

	TextureSourceComponentList getTextureSourceComponentList() const;
	TextureSourceIdList getTextureSourceIdList() const;
};

using RemoteClientTextureSourceSystemPtr= std::shared_ptr<RemoteClientTextureSourceSystem>;
