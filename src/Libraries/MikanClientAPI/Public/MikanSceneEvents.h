// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "MikanAPIExport.h"
#include "MikanAPITypes.h"
#include "SerializableString.h"
#include "SerializationProperty.h"

#ifdef MIKANAPI_REFLECTION_ENABLED
#include "MikanSceneEvents.rfkh.h"
#endif

/// The editor's current scene became the named scene, whose camera a client
/// renders the scene's frames from.
struct MIKAN_API STRUCT(Serialization::CodeGenModule("MikanSceneEvents")) MikanSceneChangedEvent : public MikanEvent
{
	MikanSceneChangedEvent(){MIKAN_EVENT_TYPE_INFO_INIT(MikanSceneChangedEvent)}

	FIELD() MikanSceneID scene_id= INVALID_MIKAN_ID;
	FIELD() Serialization::String scene_name;
	/// The scene's camera, INVALID_MIKAN_ID when the scene has none
	FIELD() MikanCameraID camera_id= INVALID_MIKAN_ID;

#ifdef MIKANAPI_REFLECTION_ENABLED
	MikanSceneChangedEvent_GENERATED
#endif
};

#ifdef MIKANAPI_REFLECTION_ENABLED
File_MikanSceneEvents_GENERATED
#endif
