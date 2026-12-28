// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

// -- includes -----
#include "MikanCoreCAPI.h"
#include "MikanClient.h"
#include "MikanClientLogger.h"

#include <map>
#include <assert.h>

#include "MikanCoreTypes.rfks.h"

#ifdef _MSC_VER
#pragma warning(disable : 4996) // ignore strncpy warning
#endif

// -- public interface -----

MikanCoreResult Mikan_Initialize(const char* client_name, MikanLogLevel log_level, MikanLogCallback log_callback,
								 MikanContext* outContextPtr)
{
	assert(outContextPtr != nullptr);
	if (*outContextPtr != nullptr)
		return MikanCoreResult_Success;

	MikanClient* context= new MikanClient();

	MikanCoreResult resultCode= context->startup(client_name, (ClientLogSeverityLevel)log_level, log_callback);
	if (resultCode != MikanCoreResult_Success)
	{
		delete context;
		context= nullptr;
	}

	*outContextPtr= context;

	return resultCode;
}

const char* Mikan_GetClientName(MikanContext context)
{
	auto* mikanClient= reinterpret_cast<MikanClient*>(context);

	return (mikanClient != nullptr) ? mikanClient->getClientName().c_str() : nullptr;
}

bool Mikan_GetIsInitialized(MikanContext context) { return context != nullptr; }

MikanCoreResult Mikan_GetCameraRenderTargetDescriptor(MikanContext context, MikanCameraID camera_id,
													  MikanRenderTargetDescriptor* out_descriptor)
{
	auto* mikanClient= reinterpret_cast<MikanClient*>(context);
	if (mikanClient == nullptr)
		return MikanCoreResult_Uninitialized;

	if (!mikanClient->getIsConnected())
		return MikanCoreResult_NotConnected;
	if (out_descriptor == nullptr)
		return MikanCoreResult_NullParam;

	return mikanClient->getCameraRenderTargetDescriptor(camera_id, *out_descriptor);
}

MikanCoreResult Mikan_AllocateCameraRenderTargetTextures(MikanContext context, MikanCameraID camera_id,
														 const MikanRenderTargetDescriptor* descriptor)
{
	auto* mikanClient= reinterpret_cast<MikanClient*>(context);
	if (mikanClient == nullptr)
		return MikanCoreResult_Uninitialized;

	if (!mikanClient->getIsConnected())
		return MikanCoreResult_NotConnected;
	if (descriptor == nullptr)
		return MikanCoreResult_NullParam;

	return mikanClient->allocateCameraRenderTargetTextures(camera_id, *descriptor);
}

MikanCoreResult Mikan_FreeCameraRenderTargetTextures(MikanContext context, MikanCameraID camera_id)
{
	auto* mikanClient= reinterpret_cast<MikanClient*>(context);
	if (mikanClient == nullptr)
		return MikanCoreResult_Uninitialized;

	return mikanClient->freeCameraRenderTargetTextures(camera_id);
}

MikanCoreResult Mikan_WriteCameraColorRenderTargetTexture(MikanContext context, MikanCameraID camera_id,
														  void* color_texture)
{
	auto* mikanClient= reinterpret_cast<MikanClient*>(context);
	if (mikanClient == nullptr)
		return MikanCoreResult_Uninitialized;
	if (!mikanClient->getIsConnected())
		return MikanCoreResult_NotConnected;
	if (color_texture == nullptr)
		return MikanCoreResult_NullParam;

	return mikanClient->writeCameraColorRenderTargetTexture(camera_id, color_texture);
}

MikanCoreResult Mikan_WriteCameraDepthRenderTargetTexture(MikanContext context, MikanCameraID camera_id,
														  void* depth_texture, float z_near, float z_far)
{
	auto* mikanClient= reinterpret_cast<MikanClient*>(context);
	if (mikanClient == nullptr)
		return MikanCoreResult_Uninitialized;
	if (!mikanClient->getIsConnected())
		return MikanCoreResult_NotConnected;
	if (depth_texture == nullptr)
		return MikanCoreResult_NullParam;

	return mikanClient->writeCameraDepthRenderTargetTexture(camera_id, depth_texture, z_near, z_far);
}

MikanCoreResult Mikan_WriteCameraShadowRenderTargetTexture(MikanContext context, MikanCameraID camera_id,
														   void* shadow_texture)
{
	auto* mikanClient= reinterpret_cast<MikanClient*>(context);
	if (mikanClient == nullptr)
		return MikanCoreResult_Uninitialized;
	if (!mikanClient->getIsConnected())
		return MikanCoreResult_NotConnected;
	if (shadow_texture == nullptr)
		return MikanCoreResult_NullParam;

	return mikanClient->writeCameraShadowRenderTargetTexture(camera_id, shadow_texture);
}

MikanCoreResult Mikan_PublishCameraRenderTargetTextures(MikanContext context, MikanCameraID camera_id,
														int64_t frame_index)
{
	auto* mikanClient= reinterpret_cast<MikanClient*>(context);
	if (mikanClient == nullptr)
		return MikanCoreResult_Uninitialized;
	if (!mikanClient->getIsConnected())
		return MikanCoreResult_NotConnected;

	return mikanClient->publishCameraRenderTargetTextures(camera_id, frame_index);
}

void* Mikan_GetCameraPackDepthTextureResourcePtr(MikanContext context, MikanCameraID camera_id)
{
	auto* mikanClient= reinterpret_cast<MikanClient*>(context);

	return mikanClient != nullptr ? mikanClient->getCameraPackDepthTextureResourcePtr(camera_id) : nullptr;
}

MikanCoreResult Mikan_Connect(MikanContext context, const char* host, const char* port)
{
	auto* mikanClient= reinterpret_cast<MikanClient*>(context);
	if (mikanClient == nullptr)
		return MikanCoreResult_Uninitialized;

	if (mikanClient == nullptr)
		return MikanCoreResult_Uninitialized;
	if (host == nullptr)
		return MikanCoreResult_NullParam;
	if (port == nullptr)
		return MikanCoreResult_NullParam;

	if (mikanClient->getIsConnected())
		return MikanCoreResult_Success;

	return mikanClient->connect(host, port);
}

bool Mikan_GetIsConnected(MikanContext context)
{
	auto* mikanClient= reinterpret_cast<MikanClient*>(context);

	return mikanClient != nullptr && mikanClient->getIsConnected();
}

MikanCoreResult Mikan_FetchNextEvent(MikanContext context, size_t utf8_buffer_size, char* out_utf8_buffer,
									 size_t* out_utf8_bytes_written)
{
	auto* mikanClient= reinterpret_cast<MikanClient*>(context);
	if (mikanClient == nullptr)
		return MikanCoreResult_Uninitialized;

	// Poll events queued up by the call to g_mikanClient->update()
	return mikanClient->fetchNextEvent(utf8_buffer_size, out_utf8_buffer, out_utf8_bytes_written);
}

MikanCoreResult Mikan_SendRequestJSON(MikanContext context, const char* utf8_request_json)
{
	auto* mikanClient= reinterpret_cast<MikanClient*>(context);
	if (mikanClient == nullptr)
		return MikanCoreResult_Uninitialized;

	return mikanClient->sendRequestJSON(utf8_request_json);
}

MikanCoreResult Mikan_SetTextResponseCallback(MikanContext context, MikanTextResponseCallback callback,
											  void* callback_userdata)
{
	auto* mikanClient= reinterpret_cast<MikanClient*>(context);

	if (mikanClient == nullptr)
		return MikanCoreResult_Uninitialized;

	return mikanClient->setTextResponseCallback(callback, callback_userdata);
}

MikanCoreResult Mikan_SetGraphicsDeviceInterface(MikanContext context, MikanClientGraphicsApi api,
												 void* graphicsDeviceInterface)
{
	auto* mikanClient= reinterpret_cast<MikanClient*>(context);

	if (mikanClient == nullptr)
		return MikanCoreResult_Uninitialized;

	return mikanClient->setGraphicsDeviceInterface(api, graphicsDeviceInterface);
}

MikanCoreResult Mikan_GetGraphicsDeviceInterface(MikanContext context, MikanClientGraphicsApi api,
												 void** outGraphicsDeviceInterface)
{
	auto* mikanClient= reinterpret_cast<MikanClient*>(context);

	if (mikanClient == nullptr)
		return MikanCoreResult_Uninitialized;

	return mikanClient->getGraphicsDeviceInterface(api, outGraphicsDeviceInterface);
}

MikanCoreResult Mikan_SetGraphicsCommandQueueInterface(MikanContext context, MikanClientGraphicsApi api,
													   void* graphicsCommandQueueInterface)
{
	auto* mikanClient= reinterpret_cast<MikanClient*>(context);

	if (mikanClient == nullptr)
		return MikanCoreResult_Uninitialized;

	return mikanClient->setGraphicsCommandQueueInterface(api, graphicsCommandQueueInterface);
}

MikanCoreResult Mikan_GetGraphicsCommandQueueInterface(MikanContext context, MikanClientGraphicsApi api,
													   void** outGraphicsCommandQueueInterface)
{
	auto* mikanClient= reinterpret_cast<MikanClient*>(context);

	if (mikanClient == nullptr)
		return MikanCoreResult_Uninitialized;

	return mikanClient->getGraphicsCommandQueueInterface(api, outGraphicsCommandQueueInterface);
}

MikanCoreResult Mikan_Disconnect(MikanContext context, uint16_t code, const char* reason)
{
	auto* mikanClient= reinterpret_cast<MikanClient*>(context);

	if (mikanClient == nullptr)
		return MikanCoreResult_Uninitialized;

	return mikanClient->disconnect(code, reason);
}

// The avatar data buffer is local file work, so none of its calls needs a connection
MikanCoreResult Mikan_OpenAvatarDataBuffer(MikanContext context, const char* recording_id, int32_t shot_index)
{
	auto* mikanClient= reinterpret_cast<MikanClient*>(context);
	if (mikanClient == nullptr)
		return MikanCoreResult_Uninitialized;
	if (recording_id == nullptr)
		return MikanCoreResult_NullParam;
	if (shot_index < 0)
		return MikanCoreResult_InvalidParam;

	return mikanClient->openAvatarDataBuffer(recording_id, shot_index);
}

MikanCoreResult Mikan_CloseAvatarDataBuffer(MikanContext context)
{
	auto* mikanClient= reinterpret_cast<MikanClient*>(context);
	if (mikanClient == nullptr)
		return MikanCoreResult_Uninitialized;

	return mikanClient->closeAvatarDataBuffer();
}

MikanCoreResult Mikan_RegisterAvatar(MikanContext context, const MikanAvatarDescriptor* descriptor)
{
	auto* mikanClient= reinterpret_cast<MikanClient*>(context);
	if (mikanClient == nullptr)
		return MikanCoreResult_Uninitialized;
	if (descriptor == nullptr)
		return MikanCoreResult_NullParam;

	return mikanClient->registerAvatar(*descriptor);
}

MikanCoreResult Mikan_UnregisterAvatar(MikanContext context, int32_t avatar_id)
{
	auto* mikanClient= reinterpret_cast<MikanClient*>(context);
	if (mikanClient == nullptr)
		return MikanCoreResult_Uninitialized;

	return mikanClient->unregisterAvatar(avatar_id);
}

MikanCoreResult Mikan_WriteAvatarPose(MikanContext context, int32_t avatar_id, int64_t client_frame_index,
									  const float* root_transform16_row_major, const float* joint_poses,
									  uint32_t joint_float_count, const float* morph_weights, uint32_t morph_count)
{
	auto* mikanClient= reinterpret_cast<MikanClient*>(context);
	if (mikanClient == nullptr)
		return MikanCoreResult_Uninitialized;

	return mikanClient->writeAvatarPose(avatar_id, client_frame_index, root_transform16_row_major, joint_poses,
										joint_float_count, morph_weights, morph_count);
}

MikanCoreResult Mikan_UploadAvatarDataBuffer(MikanContext context, const char* http_base_url, const char* recording_id,
											 MikanUploadCallback callback, void* userdata)
{
	auto* mikanClient= reinterpret_cast<MikanClient*>(context);
	if (mikanClient == nullptr)
		return MikanCoreResult_Uninitialized;
	if (http_base_url == nullptr || recording_id == nullptr)
		return MikanCoreResult_NullParam;

	return mikanClient->uploadAvatarDataBuffer(http_base_url, recording_id, callback, userdata);
}

MikanCoreResult Mikan_UploadAvatarModel(MikanContext context, const char* http_base_url, const char* recording_id,
										const char* model_sha256, const char* file_path, const void* data,
										uint64_t data_size, MikanUploadCallback callback, void* userdata)
{
	auto* mikanClient= reinterpret_cast<MikanClient*>(context);
	if (mikanClient == nullptr)
		return MikanCoreResult_Uninitialized;
	if (http_base_url == nullptr || recording_id == nullptr || model_sha256 == nullptr)
		return MikanCoreResult_NullParam;

	return mikanClient->uploadAvatarModel(http_base_url, recording_id, model_sha256,
										  file_path != nullptr ? file_path : "", data, data_size, callback, userdata);
}

MikanCoreResult Mikan_Shutdown(MikanContext context)
{
	auto* mikanClient= reinterpret_cast<MikanClient*>(context);

	if (mikanClient == nullptr)
		return MikanCoreResult_Uninitialized;

	MikanCoreResult resultCode= mikanClient->shutdown();

	// Deallocate the client
	// Up to the caller to invalidate the context pointer
	delete mikanClient;

	return resultCode;
}