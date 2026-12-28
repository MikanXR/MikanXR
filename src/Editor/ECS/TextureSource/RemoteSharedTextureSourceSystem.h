// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include "ComponentFwd.h"
#include "MikanTypedObjectSystem.h"
#include "MikanTextureSourceTypes.h"
#include "ObjectSystemConfigFwd.h"
#include "RemoteSharedTextureSourceComponent.h"
#include "TextureSourceQueries.h"

#include <string>

class RemoteSharedTextureSourceSystemDefinition
	: public MikanTypedObjectSystemDefinition<RemoteSharedTextureSourceComponent, RemoteSharedTextureSourceDefinition,
											  MikanTextureSourceID>
{
public:
	using Super= MikanTypedObjectSystemDefinition<RemoteSharedTextureSourceComponent,
												  RemoteSharedTextureSourceDefinition, MikanTextureSourceID>;

	RemoteSharedTextureSourceSystemDefinition(const std::string& configName, IEntityIDAllocatorPtr idAllocator);
};

class RemoteSharedTextureSourceSystem
	: public MikanTypedObjectSystem<RemoteSharedTextureSourceComponent, RemoteSharedTextureSourceDefinition,
									MikanTextureSourceID, RemoteSharedTextureSourceSystem,
									RemoteSharedTextureSourceSystemDefinition>
{
public:
	using Super= MikanTypedObjectSystem<RemoteSharedTextureSourceComponent, RemoteSharedTextureSourceDefinition,
										MikanTextureSourceID, RemoteSharedTextureSourceSystem,
										RemoteSharedTextureSourceSystemDefinition>;

	RemoteSharedTextureSourceSystem(ProjectManagerPtr ownerObjectSystem);

	inline static const std::string k_objectSystemClassName= "RemoteSharedTextureSourceSystem";
	virtual std::string getObjectSystemClassName() const { return k_objectSystemClassName; }

	TextureSourceComponentList getTextureSourceComponentList() const;
	TextureSourceIdList getTextureSourceIdList() const;
};

using RemoteSharedTextureSourceSystemPtr= std::shared_ptr<RemoteSharedTextureSourceSystem>;
