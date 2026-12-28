// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "MikanAPIExport.h"
#include "MikanAPITypes.h"
#include "SerializableString.h"
#include "SerializationProperty.h"

#ifdef MIKANAPI_REFLECTION_ENABLED
#include "MikanRecordingEvents.rfkh.h"
#endif

// A recording is a run of shots, one per stretch of a scene. On the wire a
// recording reads RecordingStarted, then ShotStarted and ShotStopped for each
// shot in order from shot 0, then RecordingStopped.

/// The editor began recording a take. Its shots follow.
struct MIKAN_API STRUCT(Serialization::CodeGenModule("MikanRecordingEvents")) MikanRecordingStartedEvent
	: public MikanEvent
{
	MikanRecordingStartedEvent(){MIKAN_EVENT_TYPE_INFO_INIT(MikanRecordingStartedEvent)}

	/// Names the recording in the avatar requests and the uploads
	FIELD() Serialization::String recording_id;

#ifdef MIKANAPI_REFLECTION_ENABLED
	MikanRecordingStartedEvent_GENERATED
#endif
};

/// The editor stopped recording a take, after its last shot stopped. A client
/// uploads its closed avatar data buffers and the avatar models to the recording.
struct MIKAN_API STRUCT(Serialization::CodeGenModule("MikanRecordingEvents")) MikanRecordingStoppedEvent
	: public MikanEvent
{
	MikanRecordingStoppedEvent(){MIKAN_EVENT_TYPE_INFO_INIT(MikanRecordingStoppedEvent)}

	FIELD() Serialization::String recording_id;

#ifdef MIKANAPI_REFLECTION_ENABLED
	MikanRecordingStoppedEvent_GENERATED
#endif
};

/// A shot of the recording began through a camera. A client that renders the
/// camera opens an avatar data buffer for the shot and writes each avatar's pose
/// beside every frame it publishes for the camera.
struct MIKAN_API STRUCT(Serialization::CodeGenModule("MikanRecordingEvents")) MikanRecordingShotStartedEvent
	: public MikanEvent
{
	MikanRecordingShotStartedEvent(){MIKAN_EVENT_TYPE_INFO_INIT(MikanRecordingShotStartedEvent)}

	FIELD() Serialization::String recording_id;
	/// The shot's place in the recording, from 0
	FIELD() int32_t shot_index= 0;
	FIELD() MikanSceneID scene_id= INVALID_MIKAN_ID;
	FIELD() MikanCameraID camera_id= INVALID_MIKAN_ID;
	FIELD() float frame_rate= 0.f;

#ifdef MIKANAPI_REFLECTION_ENABLED
	MikanRecordingShotStartedEvent_GENERATED
#endif
};

/// A shot of the recording stopped. A client closes the shot's avatar data buffer.
struct MIKAN_API STRUCT(Serialization::CodeGenModule("MikanRecordingEvents")) MikanRecordingShotStoppedEvent
	: public MikanEvent
{
	MikanRecordingShotStoppedEvent(){MIKAN_EVENT_TYPE_INFO_INIT(MikanRecordingShotStoppedEvent)}

	FIELD() Serialization::String recording_id;
	FIELD() int32_t shot_index= 0;

#ifdef MIKANAPI_REFLECTION_ENABLED
	MikanRecordingShotStoppedEvent_GENERATED
#endif
};

#ifdef MIKANAPI_REFLECTION_ENABLED
File_MikanRecordingEvents_GENERATED
#endif
