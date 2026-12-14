#include "TakeRecorderOutputSystem.h"
#include "MikanObject.h"
#include "MikanPropertyDatabase.h"
#include "MikanServer.h"
#include "ProjectConfig.h"
#include "RecordingRequestHandler.h"

#include "lua.hpp"
#include "LuaBridge/LuaBridge.h"

// -- TakeRecorderOutputSystemDefinition -----
TakeRecorderOutputSystemDefinition::TakeRecorderOutputSystemDefinition(const std::string& configName,
																	   IEntityIDAllocatorPtr idAllocator)
	: Super::MikanTypedObjectSystemDefinition(configName, idAllocator)
{
}

// -- TakeRecorderOutputSystem -----
TakeRecorderOutputSystem::TakeRecorderOutputSystem(ProjectManagerPtr ownerObjectSystem)
	: Super::MikanTypedObjectSystem(ownerObjectSystem)
{
}

// -- Recordings ----
void TakeRecorderOutputSystem::notifyRecordingStarted(const std::string& recordingId,
													  const std::filesystem::path& sharedFolder)
{
	TakeRecordingEntry& entry= m_recordings[recordingId];
	entry.sharedFolder= sharedFolder;
	entry.shots.clear();

	if (MikanServer* mikanServer= MikanServer::getInstance())
		mikanServer->getRecordingRequestHandler()->publishRecordingStartedEvent(recordingId);
	if (OnRecordingEventPublished)
		OnRecordingEventPublished(RecordingRequestHandler::makeRecordingStartedEventJson(recordingId));
}

void TakeRecorderOutputSystem::notifyShotStarted(const TakeRecordingShotInfo& shot)
{
	m_recordings[shot.recordingId].shots[shot.shotIndex]= shot;

	if (MikanServer* mikanServer= MikanServer::getInstance())
		mikanServer->getRecordingRequestHandler()->publishShotStartedEvent(shot);
	if (OnRecordingEventPublished)
		OnRecordingEventPublished(RecordingRequestHandler::makeShotStartedEventJson(shot));
}

void TakeRecorderOutputSystem::notifyShotStopped(const std::string& recordingId, int32_t shotIndex)
{
	if (MikanServer* mikanServer= MikanServer::getInstance())
		mikanServer->getRecordingRequestHandler()->publishShotStoppedEvent(recordingId, shotIndex);
	if (OnRecordingEventPublished)
		OnRecordingEventPublished(RecordingRequestHandler::makeShotStoppedEventJson(recordingId, shotIndex));
}

void TakeRecorderOutputSystem::notifyRecordingStopped(const std::string& recordingId)
{
	if (MikanServer* mikanServer= MikanServer::getInstance())
		mikanServer->getRecordingRequestHandler()->publishRecordingStoppedEvent(recordingId);
	if (OnRecordingEventPublished)
		OnRecordingEventPublished(RecordingRequestHandler::makeRecordingStoppedEventJson(recordingId));
}

bool TakeRecorderOutputSystem::findShot(const std::string& recordingId, int32_t shotIndex,
										TakeRecordingShotInfo& outShot) const
{
	auto recordingIt= m_recordings.find(recordingId);
	if (recordingIt == m_recordings.end())
		return false;

	auto shotIt= recordingIt->second.shots.find(shotIndex);
	if (shotIt == recordingIt->second.shots.end())
		return false;

	outShot= shotIt->second;
	return true;
}

bool TakeRecorderOutputSystem::findSharedFolder(const std::string& recordingId, std::filesystem::path& outFolder) const
{
	auto it= m_recordings.find(recordingId);
	if (it == m_recordings.end())
		return false;

	outFolder= it->second.sharedFolder;
	return true;
}

// -- Lua Binding ----
void TakeRecorderOutputSystem::bindLuaFunctions(struct lua_State* L)
{
	luabridge::getGlobalNamespace(L)
		.beginClass<TakeRecorderOutputSystem>("TakeRecorderOutputSystem")
		.addFunction("getOutputById", [](TakeRecorderOutputSystem* s, int id) -> TakeRecorderOutputComponent*
					 { return s->getOutputById(static_cast<MikanOutputID>(id)).get(); })
		.addFunction("getOutputByName",
					 [](TakeRecorderOutputSystem* s, const std::string& name) -> TakeRecorderOutputComponent*
					 { return s->getOutputByName(name).get(); })
		.addFunction("getOutputCount",
					 [](TakeRecorderOutputSystem* s) -> int { return static_cast<int>(s->getComponentMap().size()); })
		.addFunction("getOutputAtIndex",
					 [](TakeRecorderOutputSystem* s, int i) -> TakeRecorderOutputComponent*
					 {
						 int n= 0;
						 for (auto& [id, wp] : s->getComponentMap())
							 if (n++ == i)
								 return wp.lock().get();
						 return nullptr;
					 })
		.endClass();
}
