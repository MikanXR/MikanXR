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
void TakeRecorderOutputSystem::notifyRecordingStarted(const TakeRecordingInfo& info)
{
	m_recordings[info.recordingId]= info;

	if (OnRecordingStarted)
		OnRecordingStarted(info);

	if (MikanServer* mikanServer= MikanServer::getInstance())
		mikanServer->getRecordingRequestHandler()->publishRecordingStartedEvent(info);
}

void TakeRecorderOutputSystem::notifyRecordingStopped(const TakeRecordingInfo& info)
{
	if (OnRecordingStopped)
		OnRecordingStopped(info);

	if (MikanServer* mikanServer= MikanServer::getInstance())
		mikanServer->getRecordingRequestHandler()->publishRecordingStoppedEvent(info);
}

bool TakeRecorderOutputSystem::findRecording(const std::string& recordingId, TakeRecordingInfo& outInfo) const
{
	auto it= m_recordings.find(recordingId);
	if (it == m_recordings.end())
		return false;

	outInfo= it->second;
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
