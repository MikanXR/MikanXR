#pragma once

#include "ComponentFwd.h"
#include "MikanTypedObjectSystem.h"
#include "MikanTextureSourceTypes.h"
#include "ObjectSystemConfigFwd.h"
#include "RemoteSpoutTextureSourceComponent.h"
#include "TextureSourceQueries.h"

#include <string>

class RemoteSpoutTextureSourceSystemDefinition
	: public MikanTypedObjectSystemDefinition<RemoteSpoutTextureSourceComponent, RemoteSpoutTextureSourceDefinition,
											  MikanTextureSourceID>
{
public:
	using Super= MikanTypedObjectSystemDefinition<RemoteSpoutTextureSourceComponent, RemoteSpoutTextureSourceDefinition,
												  MikanTextureSourceID>;

	RemoteSpoutTextureSourceSystemDefinition(const std::string& configName, IEntityIDAllocatorPtr idAllocator);
};

class RemoteSpoutTextureSourceSystem
	: public MikanTypedObjectSystem<RemoteSpoutTextureSourceComponent, RemoteSpoutTextureSourceDefinition,
									MikanTextureSourceID, RemoteSpoutTextureSourceSystem,
									RemoteSpoutTextureSourceSystemDefinition>
{
public:
	using Super= MikanTypedObjectSystem<RemoteSpoutTextureSourceComponent, RemoteSpoutTextureSourceDefinition,
										MikanTextureSourceID, RemoteSpoutTextureSourceSystem,
										RemoteSpoutTextureSourceSystemDefinition>;

	RemoteSpoutTextureSourceSystem(ProjectManagerPtr ownerObjectSystem);

	inline static const std::string k_objectSystemClassName= "RemoteSpoutTextureSourceSystem";
	virtual std::string getObjectSystemClassName() const { return k_objectSystemClassName; }

	TextureSourceComponentList getTextureSourceComponentList() const;
	TextureSourceIdList getTextureSourceIdList() const;
};

using RemoteSpoutTextureSourceSystemPtr= std::shared_ptr<RemoteSpoutTextureSourceSystem>;
