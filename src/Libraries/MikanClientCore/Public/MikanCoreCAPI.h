// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include "MikanCoreExport.h"
#include "MikanCoreTypes.h"

#include <stddef.h>
#include <stdint.h>

typedef void* MikanContext;

/** \brief Initializes the MikanXR Client API.
 This function must be called before calling any other client functions.
 Calling this function after the api is already initialized will return MikanCoreResult_Success.
 */
MIKAN_CORE_CAPI(MikanCoreResult)
Mikan_Initialize(const char* client_name, MikanLogLevel min_log_level, MikanLogCallback log_callback,
				 MikanContext* outContext);

MIKAN_CORE_CAPI(const char*)
Mikan_GetClientName(MikanContext context);

MIKAN_CORE_CAPI(bool)
Mikan_GetIsInitialized(MikanContext context);

MIKAN_CORE_CAPI(MikanCoreResult)
Mikan_SetGraphicsDeviceInterface(MikanContext context, MikanClientGraphicsApi api, void* graphicsDeviceInterface);

MIKAN_CORE_CAPI(MikanCoreResult)
Mikan_GetGraphicsDeviceInterface(MikanContext context, MikanClientGraphicsApi api, void** outGraphicsDeviceInterface);

MIKAN_CORE_CAPI(MikanCoreResult)
Mikan_SetGraphicsCommandQueueInterface(MikanContext context, MikanClientGraphicsApi api,
									   void* graphicsCommandQueueInterface);

MIKAN_CORE_CAPI(MikanCoreResult)
Mikan_GetGraphicsCommandQueueInterface(MikanContext context, MikanClientGraphicsApi api,
									   void** outGraphicsCommandQueueInterface);

MIKAN_CORE_CAPI(MikanCoreResult)
Mikan_GetCameraRenderTargetDescriptor(MikanContext context, MikanCameraID camera_id,
									  MikanRenderTargetDescriptor* out_descriptor);

MIKAN_CORE_CAPI(MikanCoreResult)
Mikan_AllocateCameraRenderTargetTextures(MikanContext context, MikanCameraID camera_id,
										 const MikanRenderTargetDescriptor* descriptor);

MIKAN_CORE_CAPI(MikanCoreResult)
Mikan_FreeCameraRenderTargetTextures(MikanContext context, MikanCameraID camera_id);

MIKAN_CORE_CAPI(MikanCoreResult)
Mikan_WriteCameraColorRenderTargetTexture(MikanContext context, MikanCameraID camera_id, void* color_texture);

MIKAN_CORE_CAPI(MikanCoreResult)
Mikan_WriteCameraDepthRenderTargetTexture(MikanContext context, MikanCameraID camera_id, void* depth_texture,
										  float z_near, float z_far);

MIKAN_CORE_CAPI(MikanCoreResult)
Mikan_WriteCameraShadowRenderTargetTexture(MikanContext context, MikanCameraID camera_id, void* shadow_texture);

/** \brief Marks the buffers written for a camera since the last call as one frame.
 Called after the frame's write calls and before its PublishCameraRenderTargetTextures request is sent,
 with the frame index that request carries.
 */
MIKAN_CORE_CAPI(MikanCoreResult)
Mikan_PublishCameraRenderTargetTextures(MikanContext context, MikanCameraID camera_id, int64_t frame_index);

MIKAN_CORE_CAPI(void*)
Mikan_GetCameraPackDepthTextureResourcePtr(MikanContext context, MikanCameraID camera_id);

/** \brief Initializes a connection to MikanXR.
 Starts connection process to MikanXR at the given address and port.
 \param host The address that MikanXR is running at, usually MIKANXR_DEFAULT_ADDRESS
 \param port The port that MikanXR is running at, usually MIKANXR_DEFAULT_PORT
 */
MIKAN_CORE_CAPI(MikanCoreResult)
Mikan_Connect(MikanContext context, const char* host, const char* port);

MIKAN_CORE_CAPI(MikanCoreResult)
Mikan_Disconnect(MikanContext context, uint16_t code, const char* reason);

/** \brief Get the client connection status
	\return true if the client is connected to MikanXR Client API
 */
MIKAN_CORE_CAPI(bool)
Mikan_GetIsConnected(MikanContext context);

// Copies the buffer into the provided buffer and returns the number of bytes written
// If no buffer is provided, the function will return the size of the buffer needed to store the event
MIKAN_CORE_CAPI(MikanCoreResult)
Mikan_FetchNextEvent(MikanContext context, size_t utf8_buffer_size, char* out_utf8_buffer,
					 size_t* out_utf8_bytes_written);

// Sends a MikanRequest as a UTF8 encoded JSON string
MIKAN_CORE_CAPI(MikanCoreResult)
Mikan_SendRequestJSON(MikanContext context, const char* utf8_request_json);

MIKAN_CORE_CAPI(MikanCoreResult)
Mikan_SetTextResponseCallback(MikanContext context, MikanTextResponseCallback callback, void* callback_userdata);

/** \brief Opens the avatar data buffer for a shot of a recording.
 The buffer is a file in the system temp directory, mikan_avatars_<client>_<recording id>_<shot index>.mkavtrk,
 that poses are appended to while the shot runs. Needs no connection. Opening the shot of a closed buffer that
 was never uploaded deletes that buffer, and opening a shot of a recording deletes the closed buffers of every
 other recording. One an upload holds is deleted when that upload ends. Mikan_Shutdown deletes every buffer
 left, the open one included, and Mikan_Initialize deletes the client's buffer files over a day old that an
 earlier run left behind. Fails with MikanCoreResult_RequestFailed while a buffer is open, or
 while the file it would write is still being uploaded, and with MikanCoreResult_InvalidParam for a negative
 shot index.

 The file is "mikan-avatar-track" version 2, little endian:
 - a 24 byte preamble: the magic "MKAVTRK" and a zero byte, uint32 version (2), uint32 reserved (0), and
   uint64 trailer_offset, which stays 0 until the buffer is closed
 - from offset 24, one record per written pose: uint32 record_bytes (the bytes that follow this field),
   int32 avatar_index, int64 client_frame_index, float[16] root transform (row major), float[7 * joint_count] joint
   poses, float[morph_target_count] morph weights
 - at trailer_offset, to the end of the file, a UTF-8 JSON trailer: {"format":"mikan-avatar-track",
   "version":2, "recording_id", "shot_index", "client_id", "record_count", "avatars":[{"id", "name",
   "model_sha256", "joint_names", "joint_parents", "rest_pose", "morph_target_names"}]}

 A record's avatar_index is the index of its avatar in the trailer's "avatars" table, and an entry's "id" is
 the client's own avatar id. Every registration appends an entry, so an id registered again after an
 unregister has an entry for each registration, and each record names the layout it was written with.
 */
MIKAN_CORE_CAPI(MikanCoreResult)
Mikan_OpenAvatarDataBuffer(MikanContext context, const char* recording_id, int32_t shot_index);

/** \brief Closes the open avatar data buffer, writing its trailer.
 The file joins the closed buffers, which stay on disk until they are uploaded, a shot of another recording
 opens, or the client shuts down. A buffer whose write or close failed is discarded.
 */
MIKAN_CORE_CAPI(MikanCoreResult)
Mikan_CloseAvatarDataBuffer(MikanContext context);

/** \brief Declares an avatar to the open buffer.
 Fails with MikanCoreResult_InvalidParam when the id is registered already, and with
 MikanCoreResult_MalformedParameters when a name list does not hold its count of names or a parent does not
 precede its joint.
 */
MIKAN_CORE_CAPI(MikanCoreResult)
Mikan_RegisterAvatar(MikanContext context, const MikanAvatarDescriptor* descriptor);

/** \brief Ends an avatar's poses in the open buffer. Its id may be registered again. */
MIKAN_CORE_CAPI(MikanCoreResult)
Mikan_UnregisterAvatar(MikanContext context, int32_t avatar_id);

/** \brief Appends one avatar's pose to the open buffer.
 \param client_frame_index The client frame index of the publish whose render shows the pose
 \param root_transform16_row_major Model space to stage space, 16 floats in row major order
 \param joint_poses 7 floats per registered joint, laid out as the rest pose is
 \param joint_float_count Must be 7 times the registered joint count
 \param morph_weights One weight per registered morph target
 \param morph_count Must be the registered morph target count
 Fails with MikanCoreResult_InvalidParam for an avatar not registered, and with
 MikanCoreResult_MalformedParameters when a count differs from the registration.
 */
MIKAN_CORE_CAPI(MikanCoreResult)
Mikan_WriteAvatarPose(MikanContext context, int32_t avatar_id, int64_t client_frame_index,
					  const float* root_transform16_row_major, const float* joint_poses, uint32_t joint_float_count,
					  const float* morph_weights, uint32_t morph_count);

/** \brief Uploads every closed avatar data buffer of a recording.
 POSTs each shot's file in turn to
 <http_base_url>/recordings/avatars?recording=<id>&shot=<shot index>&client=<client name> from the client's
 upload worker, as one upload queued behind any upload already under way. A 2xx reply is success, which deletes
 that file, and a failed file stays closed for a later call to retry, unless a shot of another recording has
 opened since, which deletes it. The upload's result is
 MikanCoreResult_Success only when every file succeeded, and otherwise the first failure's. On
 MikanCoreResult_Success the callback is called once from the worker when every file has ended, and on any
 other result it is never called. Fails with MikanCoreResult_NoData when the recording has no closed buffer,
 and with MikanCoreResult_RequestFailed while the open buffer is the recording's or one of its files is already
 being uploaded.
 */
MIKAN_CORE_CAPI(MikanCoreResult)
Mikan_UploadAvatarDataBuffer(MikanContext context, const char* http_base_url, const char* recording_id,
							 MikanUploadCallback callback, void* userdata);

/** \brief Uploads an avatar's model file to a recording.
 POSTs to <http_base_url>/recordings/models?recording=<recording_id>&sha256=<model_sha256>, the body read from
 file_path when it is not null or empty, and otherwise from data, which is copied before the call returns. The
 callback contract is that of Mikan_UploadAvatarDataBuffer.
 */
MIKAN_CORE_CAPI(MikanCoreResult)
Mikan_UploadAvatarModel(MikanContext context, const char* http_base_url, const char* recording_id,
						const char* model_sha256, const char* file_path, const void* data, uint64_t data_size,
						MikanUploadCallback callback, void* userdata);

/** \brief Cleans up the MikanXR Client API
 Free the resources allocated by the MikanXR Client API.
 Calling this function again after the api already cleaned up will return MikanCoreResult_Uninitialized.
 */
MIKAN_CORE_CAPI(MikanCoreResult)
Mikan_Shutdown(MikanContext context);