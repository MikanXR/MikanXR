// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "MikanAPIExport.h"
#include "MikanAPITypes.h"
#include "MikanMathTypes.h"
#include "SerializableList.h"
#include "SerializableString.h"
#include "SerializationProperty.h"

#ifdef MIKANAPI_REFLECTION_ENABLED
#include "MikanAvatarRequests.rfkh.h"
#endif

// The avatar requests are handled inside the client SDK and never reach the
// editor's request channel. A client holds one open avatar data buffer at a time:
// a local file the SDK appends poses to while a shot of a take records. Closed
// buffers stay on disk until they are uploaded to the editor over HTTP, a shot
// of another recording opens, or the client shuts down. Each request answers
// with a result code alone.

/// Opens the avatar data buffer for a shot, named by the recording id and the
/// shot index of a MikanRecordingShotStartedEvent. Fails while a buffer is
/// already open.
struct MIKAN_API STRUCT(Serialization::CodeGenModule("MikanAvatarRequests")) OpenAvatarDataBuffer : public MikanRequest
{
public:
	OpenAvatarDataBuffer(){MIKAN_REQUEST_TYPE_INFO_INIT(OpenAvatarDataBuffer)}

	FIELD() Serialization::String recording_id;
	FIELD() int32_t shot_index= 0;

#ifdef MIKANAPI_REFLECTION_ENABLED
	OpenAvatarDataBuffer_GENERATED
#endif
};

/// Closes the open buffer, which completes its file. Poses are refused from here
/// on, and the file stays on disk until it is uploaded or another recording opens.
struct MIKAN_API STRUCT(Serialization::CodeGenModule("MikanAvatarRequests")) CloseAvatarDataBuffer : public MikanRequest
{
public:
	CloseAvatarDataBuffer(){MIKAN_REQUEST_TYPE_INFO_INIT(CloseAvatarDataBuffer)}

#ifdef MIKANAPI_REFLECTION_ENABLED
	CloseAvatarDataBuffer_GENERATED
#endif
};

/// Declares an avatar to the open buffer: its skeleton and morph targets, which
/// fix the layout of every pose written for it. An avatar may register at any
/// point while the buffer is open.
struct MIKAN_API STRUCT(Serialization::CodeGenModule("MikanAvatarRequests")) RegisterAvatar : public MikanRequest
{
public:
	RegisterAvatar(){MIKAN_REQUEST_TYPE_INFO_INIT(RegisterAvatar)}

	/// The client's own id for the avatar, unique within the buffer
	FIELD() int32_t avatar_id= 0;
	FIELD() Serialization::String name;
	/// Lowercase hex SHA-256 of the avatar's model file, which names the model
	/// in the take whether or not the file is uploaded
	FIELD() Serialization::String model_sha256;
	/// One per joint. A reader matches joints to the model's bones by name.
	FIELD() Serialization::List<Serialization::String> joint_names;
	/// The parent joint's index per joint, -1 for a root. Parents precede children.
	FIELD() Serialization::List<int32_t> joint_parents;
	/// The rest pose in model space, seven floats per joint: the rotation
	/// quaternion (x, y, z, w) then the translation (x, y, z), in meters
	FIELD() Serialization::List<float> rest_pose;
	FIELD() Serialization::List<Serialization::String> morph_target_names;

#ifdef MIKANAPI_REFLECTION_ENABLED
	RegisterAvatar_GENERATED
#endif
};

/// Ends an avatar's poses in the open buffer. Its id may be registered again.
struct MIKAN_API STRUCT(Serialization::CodeGenModule("MikanAvatarRequests")) UnregisterAvatar : public MikanRequest
{
public:
	UnregisterAvatar(){MIKAN_REQUEST_TYPE_INFO_INIT(UnregisterAvatar)}

	FIELD() int32_t avatar_id= 0;

#ifdef MIKANAPI_REFLECTION_ENABLED
	UnregisterAvatar_GENERATED
#endif
};

/// Appends one avatar's pose to the open buffer, for the picture the client
/// publishes under client_frame_index: the pose that render shows.
struct MIKAN_API STRUCT(Serialization::CodeGenModule("MikanAvatarRequests")) WriteAvatarPose : public MikanRequest
{
public:
	WriteAvatarPose(){MIKAN_REQUEST_TYPE_INFO_INIT(WriteAvatarPose)}

	FIELD() int32_t avatar_id= 0;
	/// The client_frame_index of the PublishCameraRenderTargetTextures this pose goes with.
	/// A pose left at -1 joins no picture.
	FIELD() int64_t client_frame_index= -1;
	/// Model space to stage space, the space the camera's pose arrives in
	FIELD() MikanMatrix4f root_transform;
	/// Model space, seven floats per registered joint, laid out as rest_pose is
	FIELD() Serialization::List<float> joint_poses;
	/// One weight per registered morph target
	FIELD() Serialization::List<float> morph_weights;

#ifdef MIKANAPI_REFLECTION_ENABLED
	WriteAvatarPose_GENERATED
#endif
};

/// Uploads every closed buffer of a recording, one shot after another. The
/// response arrives once every upload has ended, and is a success only when each
/// one succeeded. An uploaded file is removed, and a failed one stays for a later
/// request to retry until a shot of another recording opens.
struct MIKAN_API STRUCT(Serialization::CodeGenModule("MikanAvatarRequests")) UploadAvatarDataBuffer
	: public MikanRequest
{
public:
	UploadAvatarDataBuffer(){MIKAN_REQUEST_TYPE_INFO_INIT(UploadAvatarDataBuffer)}

	FIELD() Serialization::String recording_id;

#ifdef MIKANAPI_REFLECTION_ENABLED
	UploadAvatarDataBuffer_GENERATED
#endif
};

/// Uploads an avatar's model file to a recording, from a file or from memory.
/// The response arrives once the upload has ended.
struct MIKAN_API STRUCT(Serialization::CodeGenModule("MikanAvatarRequests")) UploadAvatarModel : public MikanRequest
{
public:
	UploadAvatarModel(){MIKAN_REQUEST_TYPE_INFO_INIT(UploadAvatarModel)}

	FIELD() Serialization::String recording_id;
	FIELD() Serialization::String model_sha256;
	/// The model file to send. Empty sends model_data instead.
	FIELD() Serialization::String model_path;
	/// The model's bytes, copied before the request returns
	FIELD() const void* model_data= nullptr;
	/// The byte count at model_data. A negative count answers MalformedParameters.
	FIELD() int64_t model_data_size= 0;

#ifdef MIKANAPI_REFLECTION_ENABLED
	UploadAvatarModel_GENERATED
#endif
};

#ifdef MIKANAPI_REFLECTION_ENABLED
File_MikanAvatarRequests_GENERATED
#endif
