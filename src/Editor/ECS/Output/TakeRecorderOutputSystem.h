#pragma once

#include "ComponentFwd.h"
#include "MikanTypedObjectSystem.h"
#include "MulticastDelegate.h"
#include "ObjectSystemConfigFwd.h"
#include "ObjectSystemFwd.h"
#include "TakeRecorderOutputComponent.h"

#include <map>
#include <string>

class TakeRecorderOutputSystemDefinition
	: public MikanTypedObjectSystemDefinition<TakeRecorderOutputComponent, TakeRecorderOutputDefinition, MikanOutputID>
{
public:
	using Super=
		MikanTypedObjectSystemDefinition<TakeRecorderOutputComponent, TakeRecorderOutputDefinition, MikanOutputID>;

	TakeRecorderOutputSystemDefinition(const std::string& configName, IEntityIDAllocatorPtr idAllocator);
};

class TakeRecorderOutputSystem
	: public MikanTypedObjectSystem<TakeRecorderOutputComponent, TakeRecorderOutputDefinition, MikanOutputID,
									TakeRecorderOutputSystem, TakeRecorderOutputSystemDefinition>
{
public:
	using Super= MikanTypedObjectSystem<TakeRecorderOutputComponent, TakeRecorderOutputDefinition, MikanOutputID,
										TakeRecorderOutputSystem, TakeRecorderOutputSystemDefinition>;

	TakeRecorderOutputSystem(ProjectManagerPtr ownerObjectSystem);

	inline static const std::string k_objectSystemClassName= "TakeRecorderOutputSystem";
	virtual std::string getObjectSystemClassName() const { return k_objectSystemClassName; }

	inline TakeRecorderOutputComponentPtr getOutputById(MikanOutputID outputId) const
	{
		return Super::getTypedComponentById(outputId);
	}
	inline TakeRecorderOutputComponentPtr getOutputByName(const std::string& outputName) const
	{
		return Super::getTypedComponentByName(outputName);
	}

	// -- Recordings ----
	// Fired when a recording begins, with the capture path it will be packed into
	MulticastDelegate<void(const TakeRecordingInfo&)> OnRecordingStarted;
	// Fired when the encoder is asked to finish, by a stop or by the output closing
	MulticastDelegate<void(const TakeRecordingInfo&)> OnRecordingStopped;

	// Called by a take recorder output as its recording begins and stops
	void notifyRecordingStarted(const TakeRecordingInfo& info);
	void notifyRecordingStopped(const TakeRecordingInfo& info);

	// Any recording an output of this system began during this editor session
	bool findRecording(const std::string& recordingId, TakeRecordingInfo& outInfo) const;

	// -- Lua Binding ----
	static void bindLuaFunctions(struct lua_State* L);

private:
	std::map<std::string, TakeRecordingInfo> m_recordings;
};
