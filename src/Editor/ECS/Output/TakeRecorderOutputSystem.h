// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "ComponentFwd.h"
#include "MikanTypedObjectSystem.h"
#include "MulticastDelegate.h"
#include "ObjectSystemConfigFwd.h"
#include "ObjectSystemFwd.h"
#include "ShotAvatarJoiner.h"
#include "TakeRecorderOutputComponent.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <set>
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

	// Finishes the avatar joins asked for once the outputs are disposed, whose disposal writes the shots it finishes.
	// The recordings stay known, so an upload for one of them after another project is loaded is still joined.
	virtual void dispose() override;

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
	// Fired on the main thread with each recording event as the clients receive it, in the order they do
	MulticastDelegate<void(const std::string& eventJson)> OnRecordingEventPublished;

	// Called by a take recorder output as its recording and each of its shots begin and stop, in the
	// order the clients hear them: the recording, each shot from 0, then the recording's stop. Each
	// publishes its event to every client.
	void notifyRecordingStarted(const std::string& recordingId, const std::filesystem::path& sharedFolder);
	void notifyShotStarted(const TakeRecordingShotInfo& shot);
	void notifyShotStopped(const std::string& recordingId, int32_t shotIndex);
	void notifyRecordingStopped(const std::string& recordingId);
	// Called by a take recorder output once a shot's members are whole. Joins the avatar tracks already uploaded into
	// it. An empty or failed shot is never written.
	void notifyShotWritten(const std::string& recordingId, int32_t shotIndex);

	// Called on the main thread once an avatar track is in place in a shot's folder. Joins it once the shot is
	// written.
	void notifyAvatarTrackPlaced(const std::string& recordingId, int32_t shotIndex);
	// Called on the main thread once an avatar model is in place in a recording's shared folder. Joins every written
	// shot of the recording with a track uploaded.
	void notifyAvatarModelPlaced(const std::string& recordingId);
	// Runs the avatar joins already asked for
	void finishAvatarJoins();
	// The joins the system runs, for a test to look at
	const ShotAvatarJoiner& getAvatarJoiner() const { return m_avatarJoiner; }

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
		// The shots whose members are whole
		std::set<int32_t> writtenShots;
	};

	void requestAvatarJoin(const TakeRecordingEntry& entry, int32_t shotIndex);

	// Every recording begun this session, kept after it stops and across projects so its uploads find it
	std::map<std::string, TakeRecordingEntry> m_recordings;
	ShotAvatarJoiner m_avatarJoiner;
};
