#pragma once

#include "ComponentFwd.h"
#include "MikanTypedObjectSystem.h"
#include "MulticastDelegate.h"
#include "ObjectSystemConfigFwd.h"
#include "ObjectSystemFwd.h"
#include "TakeRecorderOutputComponent.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>

// One shot of a recording: a stretch of the take through one scene's camera
struct TakeRecordingShotInfo
{
	std::string recordingId;
	int32_t shotIndex= 0;
	MikanSceneID sceneId= INVALID_MIKAN_ID;
	MikanCameraID cameraId= INVALID_MIKAN_ID;
	float frameRate= 0.f;
	// The shot's folder in its recording folder, which receives its avatar tracks
	std::filesystem::path shotFolder;
};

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
	// Fired on the main thread once a client's avatar track for a shot has been moved into place
	MulticastDelegate<void(const TakeRecordingShotInfo& shot, const std::string& clientId,
						   const std::filesystem::path& trackPath)>
		OnAvatarTrackUploaded;
	// Fired on the main thread once an avatar model has been moved into the recording's shared folder
	MulticastDelegate<void(const std::string& recordingId, const std::string& modelSha256,
						   const std::filesystem::path& modelPath)>
		OnAvatarModelUploaded;
	// Fired on the main thread with each recording event as the clients receive it, in the order they do
	MulticastDelegate<void(const std::string& eventJson)> OnRecordingEventPublished;

	// Called by a take recorder output as its recording and each of its shots begin and stop, in the
	// order the clients hear them: the recording, each shot from 0, then the recording's stop. Each
	// publishes its event to every client.
	void notifyRecordingStarted(const std::string& recordingId, const std::filesystem::path& sharedFolder);
	void notifyShotStarted(const TakeRecordingShotInfo& shot);
	void notifyShotStopped(const std::string& recordingId, int32_t shotIndex);
	void notifyRecordingStopped(const std::string& recordingId);

	// A shot of a recording an output of this system began during this editor session
	bool findShot(const std::string& recordingId, int32_t shotIndex, TakeRecordingShotInfo& outShot) const;
	// The folder a recording's shots share, which receives its avatar models
	bool findSharedFolder(const std::string& recordingId, std::filesystem::path& outFolder) const;

	// -- Lua Binding ----
	static void bindLuaFunctions(struct lua_State* L);

private:
	struct TakeRecordingEntry
	{
		std::filesystem::path sharedFolder;
		std::map<int32_t, TakeRecordingShotInfo> shots;
	};

	// Every recording begun this session, kept after it stops so its uploads find it
	std::map<std::string, TakeRecordingEntry> m_recordings;
};
