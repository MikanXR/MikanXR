// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

//-- includes -----
#include "SharedTextureFwd.h"
#include "SharedTextureWriter.h"
#include "MikanCoreTypes.h"
#include "MikanClientLogger.h"

#include <map>
#include <memory>
#include <mutex>

//-- definitions -----
class MikanAvatarDataBuffer;
class MikanUploadWorker;

class MikanClient
{
public:
	MikanClient();
	virtual ~MikanClient();

	// -- State Queries ----
	bool getIsConnected() const;
	const std::string& getClientName() const;

	// -- ClientMikanAPI System -----
	MikanCoreResult startup(const char* client_name, ClientLogSeverityLevel log_level, t_logCallback log_callback);
	MikanCoreResult connect(const std::string& host, const std::string& port);
	MikanCoreResult disconnect(uint16_t code, const std::string& reason);
	MikanCoreResult fetchNextEvent(size_t utf8_buffer_size, char* out_utf8_buffer, size_t* out_utf8_bytes_written);
	MikanCoreResult setTextResponseCallback(MikanTextResponseCallback callback, void* callback_userdata);
	MikanCoreResult sendRequestJSON(const char* utf8_request_json);
	MikanCoreResult shutdown();

	MikanCoreResult allocateCameraRenderTargetTextures(MikanCameraID cameraId,
													   const MikanRenderTargetDescriptor& descriptor);
	MikanCoreResult getCameraRenderTargetDescriptor(MikanCameraID cameraId, MikanRenderTargetDescriptor& outDescriptor);
	MikanCoreResult freeCameraRenderTargetTextures(MikanCameraID cameraId);
	MikanCoreResult freeAllCameraRenderTargetTextures();
	MikanCoreResult writeCameraColorRenderTargetTexture(MikanCameraID cameraId, void* ApiColorTexturePtr);
	MikanCoreResult writeCameraDepthRenderTargetTexture(MikanCameraID cameraId, void* ApiDepthTexturePtr, float zNear,
														float zFar);
	MikanCoreResult writeCameraShadowRenderTargetTexture(MikanCameraID cameraId, void* ApiShadowTexturePtr);
	MikanCoreResult publishCameraRenderTargetTextures(MikanCameraID cameraId, int64_t frameIndex);
	void* getCameraPackDepthTextureResourcePtr(MikanCameraID cameraId) const;
	MikanCoreResult setGraphicsDeviceInterface(MikanClientGraphicsApi api, void* graphicsDeviceInterface);
	MikanCoreResult getGraphicsDeviceInterface(MikanClientGraphicsApi api, void** outGraphicsDeviceInterface);
	MikanCoreResult setGraphicsCommandQueueInterface(MikanClientGraphicsApi api, void* graphicsCommandQueueInterface);
	MikanCoreResult getGraphicsCommandQueueInterface(MikanClientGraphicsApi api,
													 void** outGraphicsCommandQueueInterface);

	// -- Avatar Data Buffer -----
	MikanCoreResult openAvatarDataBuffer(const std::string& recordingId, int32_t shotIndex);
	MikanCoreResult closeAvatarDataBuffer();
	MikanCoreResult registerAvatar(const MikanAvatarDescriptor& descriptor);
	MikanCoreResult unregisterAvatar(int32_t avatarId);
	MikanCoreResult writeAvatarPose(int32_t avatarId, int64_t clientFrameIndex, const float* rootTransformRowMajor,
									const float* jointPoses, uint32_t jointFloatCount, const float* morphWeights,
									uint32_t morphCount);
	MikanCoreResult uploadAvatarDataBuffer(const std::string& httpBaseUrl, const std::string& recordingId,
										   MikanUploadCallback callback, void* userdata);
	MikanCoreResult uploadAvatarModel(const std::string& httpBaseUrl, const std::string& recordingId,
									  const std::string& modelSha256, const std::string& filePath, const void* data,
									  uint64_t dataSize, MikanUploadCallback callback, void* userdata);

protected:
	ISharedTextureWriteAccessorPtr getSharedTextureWriteAccessor(MikanCameraID camera_id) const;
	ISharedTextureWriteAccessorPtr addSharedTextureWriteAccessor(MikanCameraID camera_id);
	void textResponseHandler(MikanRequestID requestId, const std::string& utf8ResponseString);

private:
	std::array<void*, MikanClientGraphicsApi_COUNT> m_graphicsDeviceInterfaces= {};
	std::array<void*, MikanClientGraphicsApi_COUNT> m_graphicsCommandQueueInterfaces= {};
	// The Vulkan client's device in the shared texture library's own vocabulary, filled from the
	// client's MikanVulkanDeviceInterface when a Vulkan render target is allocated
	SharedVulkanDeviceInterface m_vulkanDeviceInterface;

	MikanTextResponseCallback m_textResponseCallback= nullptr;
	void* m_textResponseCallbackUserData= nullptr;

	std::string m_clientName;
	std::map<MikanCameraID, ISharedTextureWriteAccessorPtr> m_renderTargetWriterCameraMap;
	class IInterprocessMessageClient* m_messageClient;
	bool m_bIsConnected= false;

	// Declared ahead of the upload worker, whose uploads reach into it, so it is destroyed after
	std::unique_ptr<MikanAvatarDataBuffer> m_avatarDataBuffer;
	std::unique_ptr<MikanUploadWorker> m_uploadWorker;
};