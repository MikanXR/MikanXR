#pragma once

#include "MikanAPIExport.h"
#include "MikanAPITypes.h"
#include "SerializableString.h"
#include "SerializationProperty.h"

#ifdef MIKANAPI_REFLECTION_ENABLED
#include "MikanRecordingEvents.rfkh.h"
#endif

/// The editor began recording a take from a camera. A client with avatars opens
/// an avatar data buffer for the recording and writes each avatar's pose beside
/// every frame it publishes for the camera.
struct MIKAN_API STRUCT(Serialization::CodeGenModule("MikanRecordingEvents")) MikanRecordingStartedEvent
	: public MikanEvent
{
	MikanRecordingStartedEvent(){MIKAN_EVENT_TYPE_INFO_INIT(MikanRecordingStartedEvent)}

	/// Names the recording in the avatar requests and the upload
	FIELD() Serialization::String recording_id;
	FIELD() MikanCameraID camera_id= INVALID_MIKAN_ID;
	FIELD() float frame_rate= 0.f;

#ifdef MIKANAPI_REFLECTION_ENABLED
	MikanRecordingStartedEvent_GENERATED
#endif
};

/// The editor stopped recording a take. A client closes its avatar data buffer
/// and uploads it, with the avatar models, to the recording.
struct MIKAN_API STRUCT(Serialization::CodeGenModule("MikanRecordingEvents")) MikanRecordingStoppedEvent
	: public MikanEvent
{
	MikanRecordingStoppedEvent(){MIKAN_EVENT_TYPE_INFO_INIT(MikanRecordingStoppedEvent)}

	FIELD() Serialization::String recording_id;
	FIELD() MikanCameraID camera_id= INVALID_MIKAN_ID;

#ifdef MIKANAPI_REFLECTION_ENABLED
	MikanRecordingStoppedEvent_GENERATED
#endif
};

#ifdef MIKANAPI_REFLECTION_ENABLED
File_MikanRecordingEvents_GENERATED
#endif
