// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

//-- includes -----
#include "WebsocketInterprocessMessageClient.h"
#include "MikanClientLogger.h"
#include "MikanClient.h"
#include "MikanAvatarDataBuffer.h"
#include "MikanAvatarUploadRelease.h"
#include "MikanUploadWorker.h"
#include "MikanCoreCAPI.h"
#include "MikanCoreTypes.h"
#include "MikanCoreVulkanTypes.h"
#include "JsonSerializer.h"
#include "SharedTextureWriter.h"
#include "HttpDownloader.h"
#include "PathUtils.h"

#include "ixwebsocket/IXNetSystem.h"

#include <assert.h>
#include <chrono>
#include <filesystem>
#include <vector>

namespace
{
// How old a buffer file left by an earlier run of the client must be before its startup deletes it.
// A day outlasts any recording and its upload, so the files of a running client whose name begins
// with this one's are left alone.
constexpr std::chrono::hours k_staleAvatarFileAge(24);

// A Vulkan client's frame image crosses into the shared texture library in that library's own
// vocabulary, converted on the stack since the write completes before the call returns. Every
// other graphics API's texture pointer passes through untouched.
void* resolveApiTexturePtr(const ISharedTextureWriteAccessorPtr& writer, void* apiTexturePtr,
						   SharedVulkanTexture& outVulkanTexture)
{
	if (writer->getRenderTargetDescriptor()->graphicsAPI != SharedClientGraphicsApi::Vulkan || apiTexturePtr == nullptr)
		return apiTexturePtr;

	const auto* vulkanTexture= static_cast<const MikanVulkanTexture*>(apiTexturePtr);
	outVulkanTexture.image= vulkanTexture->image;
	outVulkanTexture.layout= (int32_t)vulkanTexture->layout;
	outVulkanTexture.format= (int32_t)vulkanTexture->format;
	outVulkanTexture.width= vulkanTexture->width;
	outVulkanTexture.height= vulkanTexture->height;

	return &outVulkanTexture;
}

// Percent-encodes a query value: every byte outside the unreserved set becomes %XX
std::string percentEncode(const std::string& text)
{
	static const char k_hexDigits[]= "0123456789ABCDEF";

	std::string result;
	result.reserve(text.size());
	for (const char c : text)
	{
		const unsigned char byte= (unsigned char)c;
		const bool bUnreserved= (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z')
								|| (byte >= '0' && byte <= '9') || byte == '-' || byte == '.' || byte == '_'
								|| byte == '~';
		if (bUnreserved)
		{
			result+= c;
		}
		else
		{
			result+= '%';
			result+= k_hexDigits[byte >> 4];
			result+= k_hexDigits[byte & 0x0F];
		}
	}

	return result;
}

// The base URL may or may not end in a slash, and the path always starts with one
std::string joinUrl(const std::string& baseUrl, const std::string& pathAndQuery)
{
	std::string result= baseUrl;
	while (!result.empty() && result.back() == '/')
	{
		result.pop_back();
	}

	return result + pathAndQuery;
}

// An upload's outcome as a result code, logged when it failed
MikanCoreResult getUploadResult(const HttpDownloader::Result& result, const std::string& url)
{
	if (result.bSuccess)
		return MikanCoreResult_Success;

	if (result.bCancelled)
	{
		MIKAN_MT_LOG_WARNING("MikanClient::upload()") << "Upload to " << url << " canceled";
		return MikanCoreResult_Canceled;
	}

	MIKAN_MT_LOG_ERROR("MikanClient::upload()") << "Upload to " << url << " failed: " << result.errorMessage;

	// No status means the server was never heard from
	return result.httpStatus == 0 ? MikanCoreResult_SocketError : MikanCoreResult_RequestFailed;
}
} // namespace

// -- methods -----
MikanClient::MikanClient()
	: m_messageClient(new WebsocketInterprocessMessageClient(MikanConstants_ClientAPIVersion))
	, m_avatarDataBuffer(std::make_unique<MikanAvatarDataBuffer>())
	, m_uploadWorker(std::make_unique<MikanUploadWorker>())
{
	for (int i= 0; i < MikanClientGraphicsApi_COUNT; i++)
	{
		m_graphicsDeviceInterfaces[i]= nullptr;
		m_graphicsCommandQueueInterfaces[i]= nullptr;
	};

	m_messageClient->setTextResponseHandler([this](MikanRequestID requestId, const std::string& utf8ResponseString)
											{ textResponseHandler(requestId, utf8ResponseString); });
}

MikanClient::~MikanClient()
{
	// As in shutdown, the buffers go once no upload can reach them
	m_uploadWorker->shutdown();
	m_avatarDataBuffer->discardAll();
	freeAllCameraRenderTargetTextures();
	delete m_messageClient;
}

// -- ClientMikanAPI System -----
MikanCoreResult MikanClient::startup(const char* client_name, ClientLogSeverityLevel log_level,
									 t_logCallback log_callback)
{
	MikanCoreResult resultCode= MikanCoreResult_Success;

	// Store the client name
	m_clientName= client_name;

	// Reset status flags
	m_bIsConnected= false;

	ClientLoggerSettings settings= {};
	settings.min_log_level= log_level;
	settings.log_callback= log_callback;

	client_log_init(settings);

	// Buffer files of this client that a crash left behind
	MikanAvatarDataBuffer::deleteStaleFiles(m_clientName, k_staleAvatarFileAge);

	if (!ix::initNetSystem())
	{
		MIKAN_LOG_WARNING("WebsocketInterprocessMessageServer::initialize()") << "Failed to initialize net system";
		resultCode= MikanCoreResult_RequestFailed;
	}

	return resultCode;
}

MikanCoreResult MikanClient::connect(const std::string& host, const std::string& port)
{
	return m_messageClient->connect(host, port);
}

bool MikanClient::getIsConnected() const { return m_messageClient->getIsConnected(); }

const std::string& MikanClient::getClientName() const { return m_clientName; }

MikanCoreResult MikanClient::disconnect(uint16_t code, const std::string& reason)
{
	MikanCoreResult resultCode= MikanCoreResult_NotConnected;

	// Free any existing buffer if we called allocate already
	freeAllCameraRenderTargetTextures();

	if (m_messageClient->getIsConnected())
	{
		m_messageClient->disconnect(code, reason);
		resultCode= MikanCoreResult_Success;
	}

	return resultCode;
}

MikanCoreResult MikanClient::fetchNextEvent(size_t utf8_buffer_size, char* out_utf8_buffer,
											size_t* out_utf8_bytes_written)
{
	// Events can arrive even when not connected (e.g. disconnect event)
	// So we don't check for connection here
	return m_messageClient->fetchNextEvent(utf8_buffer_size, out_utf8_buffer, out_utf8_bytes_written);
}

MikanCoreResult MikanClient::setTextResponseCallback(MikanTextResponseCallback callback, void* callback_userdata)
{
	m_textResponseCallback= callback;
	m_textResponseCallbackUserData= callback_userdata;

	return MikanCoreResult_Success;
}

MikanCoreResult MikanClient::sendRequestJSON(const char* utf8_request_json)
{
	if (m_messageClient->getIsConnected())
	{
		return m_messageClient->sendRequest(utf8_request_json);
	}

	return MikanCoreResult_NotConnected;
}

// The request id is the response envelope's id, read when the frame was classified
void MikanClient::textResponseHandler(MikanRequestID requestId, const std::string& utf8ResponseString)
{
	if (m_textResponseCallback != nullptr)
	{
		m_textResponseCallback(requestId, utf8ResponseString.c_str(), m_textResponseCallbackUserData);
	}
	else
	{
		MIKAN_MT_LOG_WARNING("MikanClient::responseHandler()") << "No response callback set";
	}
}

MikanCoreResult MikanClient::shutdown()
{
	if (m_messageClient != nullptr)
	{
		m_messageClient->disconnect(0, "");
	}

	// Uploads end while the log can still report them. Every avatar data buffer is then deleted, the
	// open one too, since nothing can upload them any more. Called from an upload callback, the worker
	// cancels the queued uploads without running them, so their files are still held and go here too.
	m_uploadWorker->shutdown();
	m_avatarDataBuffer->discardAll();

	ix::uninitNetSystem();
	client_log_dispose();

	return MikanCoreResult_Success;
}

ISharedTextureWriteAccessorPtr MikanClient::getSharedTextureWriteAccessor(MikanCameraID camera_id) const
{
	auto it= m_renderTargetWriterCameraMap.find(camera_id);
	if (it != m_renderTargetWriterCameraMap.end())
	{
		return it->second;
	}

	return ISharedTextureWriteAccessorPtr();
}

ISharedTextureWriteAccessorPtr MikanClient::addSharedTextureWriteAccessor(MikanCameraID camera_id)
{
	ISharedTextureWriteAccessorPtr writeAccessor= createSharedTextureWriteAccessor(m_clientName, camera_id);

	// Route the writer's diagnostics through the client log, so a failed shared texture
	// allocation names its reason to the client instead of failing silently
	writeAccessor->setLogCallback(
		[](SharedTextureLogLevel level, const std::string& message)
		{
			if (level == SharedTextureLogLevel::error)
			{
				MIKAN_LOG_ERROR("SharedTextureWriter") << message;
			}
			else
			{
				MIKAN_LOG_INFO("SharedTextureWriter") << message;
			}
		});

	m_renderTargetWriterCameraMap.insert({camera_id, writeAccessor});

	return writeAccessor;
}

MikanCoreResult MikanClient::allocateCameraRenderTargetTextures(MikanCameraID cameraId,
																const MikanRenderTargetDescriptor& mkDesiredDescriptor)
{
	MikanCoreResult resultCode;

	// Fetch the cached graphics API interface, if any
	void* apiInterface= nullptr;
	void* apiCommandQueueInterface= nullptr;
	if (mkDesiredDescriptor.graphicsAPI != MikanClientGraphicsApi_UNKNOWN)
	{
		Mikan_GetGraphicsDeviceInterface(this, mkDesiredDescriptor.graphicsAPI, &apiInterface);
		Mikan_GetGraphicsCommandQueueInterface(this, mkDesiredDescriptor.graphicsAPI, &apiCommandQueueInterface);
	}

	// A Vulkan client's device crosses in the shared texture library's own vocabulary,
	// so the client SDK header is the only side naming a Vulkan type
	if (mkDesiredDescriptor.graphicsAPI == MikanClientGraphicsApi_Vulkan && apiInterface != nullptr)
	{
		const auto* vulkanInterface= static_cast<const MikanVulkanDeviceInterface*>(apiInterface);

		m_vulkanDeviceInterface.instance= vulkanInterface->instance;
		m_vulkanDeviceInterface.physicalDevice= vulkanInterface->physicalDevice;
		m_vulkanDeviceInterface.device= vulkanInterface->device;
		m_vulkanDeviceInterface.queue= vulkanInterface->queue;
		m_vulkanDeviceInterface.queueFamilyIndex= vulkanInterface->queueFamilyIndex;
		apiInterface= &m_vulkanDeviceInterface;
	}

	SharedTextureDescriptor descriptor;

	switch (mkDesiredDescriptor.color_buffer_type)
	{
	case MikanColorBuffer_NOCOLOR:
		descriptor.color_buffer_type= SharedColorBufferType::NOCOLOR;
		break;
	case MikanColorBuffer_RGB24:
		descriptor.color_buffer_type= SharedColorBufferType::RGB24;
		break;
	case MikanColorBuffer_RGBA32:
		descriptor.color_buffer_type= SharedColorBufferType::RGBA32;
		break;
	case MikanColorBuffer_BGRA32:
		descriptor.color_buffer_type= SharedColorBufferType::BGRA32;
		break;
	case MikanColorBuffer_RGBA16F:
		descriptor.color_buffer_type= SharedColorBufferType::RGBA16F;
		break;
	}

	switch (mkDesiredDescriptor.depth_buffer_type)
	{
	case MikanDepthBuffer_NODEPTH:
		descriptor.depth_buffer_type= SharedDepthBufferType::NODEPTH;
		break;
	case MikanDepthBuffer_FLOAT_DEVICE_DEPTH:
		descriptor.depth_buffer_type= SharedDepthBufferType::FLOAT_DEVICE_DEPTH;
		break;
	case MikanDepthBuffer_FLOAT_SCENE_DEPTH:
		descriptor.depth_buffer_type= SharedDepthBufferType::FLOAT_SCENE_DEPTH;
		break;
	case MikanDepthBuffer_PACK_DEPTH_RGBA:
		descriptor.depth_buffer_type= SharedDepthBufferType::PACK_DEPTH_RGBA;
		break;
	}

	switch (mkDesiredDescriptor.shadow_buffer_type)
	{
	case MikanShadowBuffer_NOSHADOW:
		descriptor.shadow_buffer_type= SharedShadowBufferType::NOSHADOW;
		break;
	case MikanShadowBuffer_RGB24:
		descriptor.shadow_buffer_type= SharedShadowBufferType::RGB24;
		break;
	case MikanShadowBuffer_RGBA32:
		descriptor.shadow_buffer_type= SharedShadowBufferType::RGBA32;
		break;
	case MikanShadowBuffer_BGRA32:
		descriptor.shadow_buffer_type= SharedShadowBufferType::BGRA32;
		break;
	case MikanShadowBuffer_RGBA16F:
		descriptor.shadow_buffer_type= SharedShadowBufferType::RGBA16F;
		break;
	}

	switch (mkDesiredDescriptor.graphicsAPI)
	{
	case MikanClientGraphicsApi_Direct3D9:
		descriptor.graphicsAPI= SharedClientGraphicsApi::Direct3D9;
		break;
	case MikanClientGraphicsApi_Direct3D11:
		descriptor.graphicsAPI= SharedClientGraphicsApi::Direct3D11;
		break;
	case MikanClientGraphicsApi_Direct3D12:
		descriptor.graphicsAPI= SharedClientGraphicsApi::Direct3D12;
		break;
	case MikanClientGraphicsApi_OpenGL:
		descriptor.graphicsAPI= SharedClientGraphicsApi::OpenGL;
		break;
	case MikanClientGraphicsApi_Metal:
		descriptor.graphicsAPI= SharedClientGraphicsApi::Metal;
		break;
	case MikanClientGraphicsApi_Vulkan:
		descriptor.graphicsAPI= SharedClientGraphicsApi::Vulkan;
		break;
	default:
		descriptor.graphicsAPI= SharedClientGraphicsApi::UNKNOWN;
		break;
	}

	descriptor.width= mkDesiredDescriptor.width;
	descriptor.height= mkDesiredDescriptor.height;
	descriptor.aux_width= mkDesiredDescriptor.aux_width;
	descriptor.aux_height= mkDesiredDescriptor.aux_height;

	// Create a unique write for each camera id
	ISharedTextureWriteAccessorPtr renderTargetWriter= getSharedTextureWriteAccessor(cameraId);
	if (!renderTargetWriter)
	{
		renderTargetWriter= addSharedTextureWriteAccessor(cameraId);
	}

	// Create the shared texture
	bool bSuccess= false;
	const bool bEnableFrameCounter= false; // use frameRendered RPC to send frame index
	if (renderTargetWriter->initialize(&descriptor, bEnableFrameCounter, apiInterface, apiCommandQueueInterface))
	{
		resultCode= MikanCoreResult_Success;
	}
	else
	{
		resultCode= MikanCoreResult_RequestFailed;
	}

	return resultCode;
}

MikanCoreResult MikanClient::getCameraRenderTargetDescriptor(MikanCameraID cameraId,
															 MikanRenderTargetDescriptor& outDescriptor)
{
	ISharedTextureWriteAccessorPtr renderTargetWriter= getSharedTextureWriteAccessor(cameraId);
	if (renderTargetWriter)
	{
		const SharedTextureDescriptor* desc= renderTargetWriter->getRenderTargetDescriptor();
		if (desc != nullptr)
		{
			switch (desc->color_buffer_type)
			{
			case SharedColorBufferType::NOCOLOR:
				outDescriptor.color_buffer_type= MikanColorBuffer_NOCOLOR;
				break;
			case SharedColorBufferType::RGB24:
				outDescriptor.color_buffer_type= MikanColorBuffer_RGB24;
				break;
			case SharedColorBufferType::RGBA32:
				outDescriptor.color_buffer_type= MikanColorBuffer_RGBA32;
				break;
			case SharedColorBufferType::BGRA32:
				outDescriptor.color_buffer_type= MikanColorBuffer_BGRA32;
				break;
			case SharedColorBufferType::RGBA16F:
				outDescriptor.color_buffer_type= MikanColorBuffer_RGBA16F;
				break;
			}

			switch (desc->depth_buffer_type)
			{
			case SharedDepthBufferType::NODEPTH:
				outDescriptor.depth_buffer_type= MikanDepthBuffer_NODEPTH;
				break;
			case SharedDepthBufferType::FLOAT_DEVICE_DEPTH:
				outDescriptor.depth_buffer_type= MikanDepthBuffer_FLOAT_DEVICE_DEPTH;
				break;
			case SharedDepthBufferType::FLOAT_SCENE_DEPTH:
				outDescriptor.depth_buffer_type= MikanDepthBuffer_FLOAT_SCENE_DEPTH;
				break;
			case SharedDepthBufferType::PACK_DEPTH_RGBA:
				outDescriptor.depth_buffer_type= MikanDepthBuffer_PACK_DEPTH_RGBA;
				break;
			}

			switch (desc->shadow_buffer_type)
			{
			case SharedShadowBufferType::NOSHADOW:
				outDescriptor.shadow_buffer_type= MikanShadowBuffer_NOSHADOW;
				break;
			case SharedShadowBufferType::RGB24:
				outDescriptor.shadow_buffer_type= MikanShadowBuffer_RGB24;
				break;
			case SharedShadowBufferType::RGBA32:
				outDescriptor.shadow_buffer_type= MikanShadowBuffer_RGBA32;
				break;
			case SharedShadowBufferType::BGRA32:
				outDescriptor.shadow_buffer_type= MikanShadowBuffer_BGRA32;
				break;
			case SharedShadowBufferType::RGBA16F:
				outDescriptor.shadow_buffer_type= MikanShadowBuffer_RGBA16F;
				break;
			}

			switch (desc->graphicsAPI)
			{
			case SharedClientGraphicsApi::Direct3D9:
				outDescriptor.graphicsAPI= MikanClientGraphicsApi_Direct3D9;
				break;
			case SharedClientGraphicsApi::Direct3D11:
				outDescriptor.graphicsAPI= MikanClientGraphicsApi_Direct3D11;
				break;
			case SharedClientGraphicsApi::Direct3D12:
				outDescriptor.graphicsAPI= MikanClientGraphicsApi_Direct3D12;
				break;
			case SharedClientGraphicsApi::OpenGL:
				outDescriptor.graphicsAPI= MikanClientGraphicsApi_OpenGL;
				break;
			case SharedClientGraphicsApi::Metal:
				outDescriptor.graphicsAPI= MikanClientGraphicsApi_Metal;
				break;
			case SharedClientGraphicsApi::Vulkan:
				outDescriptor.graphicsAPI= MikanClientGraphicsApi_Vulkan;
				break;
			default:
				outDescriptor.graphicsAPI= MikanClientGraphicsApi_UNKNOWN;
				break;
			}

			outDescriptor.width= desc->width;
			outDescriptor.height= desc->height;
			outDescriptor.aux_width= desc->aux_width;
			outDescriptor.aux_height= desc->aux_height;

			return MikanCoreResult_Success;
		}
	}

	return MikanCoreResult_Uninitialized;
}

MikanCoreResult MikanClient::freeCameraRenderTargetTextures(MikanCameraID cameraId)
{
	ISharedTextureWriteAccessorPtr renderTargetWriter= getSharedTextureWriteAccessor(cameraId);
	if (renderTargetWriter)
	{
		renderTargetWriter->dispose();
	}

	return MikanCoreResult_Success;
}

MikanCoreResult MikanClient::freeAllCameraRenderTargetTextures()
{
	for (auto it : m_renderTargetWriterCameraMap)
	{
		it.second->dispose();
	}

	return MikanCoreResult_Success;
}

MikanCoreResult MikanClient::writeCameraColorRenderTargetTexture(MikanCameraID cameraId, void* apiColorTexturePtr)
{
	ISharedTextureWriteAccessorPtr renderTargetWriter= getSharedTextureWriteAccessor(cameraId);
	if (renderTargetWriter)
	{
		SharedVulkanTexture vulkanTexture;
		apiColorTexturePtr= resolveApiTexturePtr(renderTargetWriter, apiColorTexturePtr, vulkanTexture);

		if (renderTargetWriter->writeColorFrameTexture(apiColorTexturePtr))
		{
			return MikanCoreResult_Success;
		}
	}

	return MikanCoreResult_RequestFailed;
}

MikanCoreResult MikanClient::writeCameraDepthRenderTargetTexture(MikanCameraID cameraId, void* apiDepthTexturePtr,
																 float zNear, float zFar)
{
	ISharedTextureWriteAccessorPtr renderTargetWriter= getSharedTextureWriteAccessor(cameraId);
	if (renderTargetWriter)
	{
		SharedDepthBufferType depthBufferType= renderTargetWriter->getRenderTargetDescriptor()->depth_buffer_type;

		if (depthBufferType != SharedDepthBufferType::NODEPTH)
		{
			SharedVulkanTexture vulkanTexture;
			apiDepthTexturePtr= resolveApiTexturePtr(renderTargetWriter, apiDepthTexturePtr, vulkanTexture);

			if (renderTargetWriter->writeDepthFrameTexture(apiDepthTexturePtr, zNear, zFar))
			{
				return MikanCoreResult_Success;
			}
		}
	}

	return MikanCoreResult_RequestFailed;
}

MikanCoreResult MikanClient::writeCameraShadowRenderTargetTexture(MikanCameraID cameraId, void* apiShadowTexturePtr)
{
	ISharedTextureWriteAccessorPtr renderTargetWriter= getSharedTextureWriteAccessor(cameraId);
	if (renderTargetWriter)
	{
		SharedShadowBufferType shadowBufferType= renderTargetWriter->getRenderTargetDescriptor()->shadow_buffer_type;

		if (shadowBufferType != SharedShadowBufferType::NOSHADOW)
		{
			SharedVulkanTexture vulkanTexture;
			apiShadowTexturePtr= resolveApiTexturePtr(renderTargetWriter, apiShadowTexturePtr, vulkanTexture);

			if (renderTargetWriter->writeShadowFrameTexture(apiShadowTexturePtr))
			{
				return MikanCoreResult_Success;
			}
		}
	}

	return MikanCoreResult_RequestFailed;
}

MikanCoreResult MikanClient::publishCameraRenderTargetTextures(MikanCameraID cameraId, int64_t frameIndex)
{
	ISharedTextureWriteAccessorPtr renderTargetWriter= getSharedTextureWriteAccessor(cameraId);
	if (renderTargetWriter)
	{
		renderTargetWriter->publishFrame(frameIndex);
		return MikanCoreResult_Success;
	}

	return MikanCoreResult_RequestFailed;
}

void* MikanClient::getCameraPackDepthTextureResourcePtr(MikanCameraID cameraId) const
{
	ISharedTextureWriteAccessorPtr renderTargetWriter= getSharedTextureWriteAccessor(cameraId);
	if (renderTargetWriter)
	{
		return renderTargetWriter->getPackDepthTextureResourcePtr();
	}

	return nullptr;
}

MikanCoreResult MikanClient::setGraphicsDeviceInterface(MikanClientGraphicsApi api, void* graphicsDeviceInterface)
{
	if (api < 0 || api >= MikanClientGraphicsApi_COUNT)
		return MikanCoreResult_InvalidParam;

	m_graphicsDeviceInterfaces[api]= graphicsDeviceInterface;

	return MikanCoreResult_Success;
}

MikanCoreResult MikanClient::getGraphicsDeviceInterface(MikanClientGraphicsApi api, void** outGraphicsDeviceInterface)
{
	if (api < 0 || api >= MikanClientGraphicsApi_COUNT)
		return MikanCoreResult_InvalidParam;
	if (outGraphicsDeviceInterface == nullptr)
		return MikanCoreResult_NullParam;

	*outGraphicsDeviceInterface= m_graphicsDeviceInterfaces[api];
	return MikanCoreResult_Success;
}

MikanCoreResult MikanClient::setGraphicsCommandQueueInterface(MikanClientGraphicsApi api,
															  void* graphicsCommandQueueInterface)
{
	if (api < 0 || api >= MikanClientGraphicsApi_COUNT)
		return MikanCoreResult_InvalidParam;

	m_graphicsCommandQueueInterfaces[api]= graphicsCommandQueueInterface;

	return MikanCoreResult_Success;
}

MikanCoreResult MikanClient::getGraphicsCommandQueueInterface(MikanClientGraphicsApi api,
															  void** outGraphicsCommandQueueInterface)
{
	if (api < 0 || api >= MikanClientGraphicsApi_COUNT)
		return MikanCoreResult_InvalidParam;
	if (outGraphicsCommandQueueInterface == nullptr)
		return MikanCoreResult_NullParam;

	*outGraphicsCommandQueueInterface= m_graphicsCommandQueueInterfaces[api];
	return MikanCoreResult_Success;
}

// -- Avatar Data Buffer -----
MikanCoreResult MikanClient::openAvatarDataBuffer(const std::string& recordingId, int32_t shotIndex)
{
	return m_avatarDataBuffer->open(recordingId, shotIndex, m_clientName);
}

MikanCoreResult MikanClient::closeAvatarDataBuffer() { return m_avatarDataBuffer->close(); }

MikanCoreResult MikanClient::registerAvatar(const MikanAvatarDescriptor& descriptor)
{
	return m_avatarDataBuffer->registerAvatar(descriptor);
}

MikanCoreResult MikanClient::unregisterAvatar(int32_t avatarId)
{
	return m_avatarDataBuffer->unregisterAvatar(avatarId);
}

MikanCoreResult MikanClient::writeAvatarPose(int32_t avatarId, int64_t clientFrameIndex,
											 const float* rootTransformRowMajor, const float* jointPoses,
											 uint32_t jointFloatCount, const float* morphWeights, uint32_t morphCount)
{
	return m_avatarDataBuffer->writePose(avatarId, clientFrameIndex, rootTransformRowMajor, jointPoses, jointFloatCount,
										 morphWeights, morphCount);
}

MikanCoreResult MikanClient::uploadAvatarDataBuffer(const std::string& httpBaseUrl, const std::string& recordingId,
													MikanUploadCallback callback, void* userdata)
{
	if (httpBaseUrl.empty() || recordingId.empty())
		return MikanCoreResult_InvalidParam;

	std::vector<MikanClosedAvatarDataBuffer> buffers;
	MikanCoreResult result= m_avatarDataBuffer->beginUpload(recordingId, buffers);
	if (result != MikanCoreResult_Success)
		return result;

	// One upload posts every shot in turn, so its callback reports them all at once
	MikanAvatarDataBuffer* avatarDataBuffer= m_avatarDataBuffer.get();
	auto task= [avatarDataBuffer, buffers, httpBaseUrl](const std::atomic<bool>& cancelFlag) -> MikanCoreResult
	{
		// A throw part way leaves no file held as uploading, the ones not reached included
		std::vector<std::filesystem::path> filePaths;
		for (const MikanClosedAvatarDataBuffer& buffer : buffers)
		{
			filePaths.push_back(buffer.filePath);
		}
		MikanAvatarUploadRelease release(std::move(filePaths),
										 [avatarDataBuffer](const std::filesystem::path& filePath, bool bSuccess)
										 { avatarDataBuffer->endUpload(filePath, bSuccess); });

		MikanCoreResult taskResult= MikanCoreResult_Success;
		for (const MikanClosedAvatarDataBuffer& buffer : buffers)
		{
			MikanCoreResult fileResult= MikanCoreResult_Canceled;
			if (!cancelFlag)
			{
				const std::string url=
					joinUrl(httpBaseUrl, "/recordings/avatars?recording=" + percentEncode(buffer.recordingId)
											 + "&shot=" + std::to_string(buffer.shotIndex)
											 + "&client=" + percentEncode(buffer.clientName));
				fileResult= getUploadResult(HttpDownloader::uploadFile(url, buffer.filePath, {}, &cancelFlag), url);
			}

			release.endNext(fileResult == MikanCoreResult_Success);

			if (taskResult == MikanCoreResult_Success)
			{
				taskResult= fileResult;
			}
		}

		return taskResult;
	};

	if (!m_uploadWorker->enqueue(std::move(task), callback, userdata))
	{
		for (const MikanClosedAvatarDataBuffer& buffer : buffers)
		{
			m_avatarDataBuffer->endUpload(buffer.filePath, false);
		}
		return MikanCoreResult_RequestFailed;
	}

	return MikanCoreResult_Success;
}

MikanCoreResult MikanClient::uploadAvatarModel(const std::string& httpBaseUrl, const std::string& recordingId,
											   const std::string& modelSha256, const std::string& filePath,
											   const void* data, uint64_t dataSize, MikanUploadCallback callback,
											   void* userdata)
{
	if (httpBaseUrl.empty() || recordingId.empty() || modelSha256.empty())
		return MikanCoreResult_InvalidParam;

	const std::string url= joinUrl(httpBaseUrl, "/recordings/models?recording=" + percentEncode(recordingId)
													+ "&sha256=" + percentEncode(modelSha256));

	MikanUploadWorker::UploadTask task;
	if (!filePath.empty())
	{
		const std::filesystem::path modelPath= PathUtils::utf8ToPath(filePath);
		std::error_code ec;
		if (!std::filesystem::is_regular_file(modelPath, ec))
		{
			MIKAN_MT_LOG_ERROR("MikanClient::uploadAvatarModel()") << "No model file at " << filePath;
			return MikanCoreResult_InvalidParam;
		}

		task= [modelPath, url](const std::atomic<bool>& cancelFlag) -> MikanCoreResult
		{ return getUploadResult(HttpDownloader::uploadFile(url, modelPath, {}, &cancelFlag), url); };
	}
	else
	{
		if (data == nullptr)
			return MikanCoreResult_NullParam;
		if (dataSize == 0)
			return MikanCoreResult_InvalidParam;

		// The caller's memory is only promised until this call returns
		const uint8_t* bytes= static_cast<const uint8_t*>(data);
		auto modelBytes= std::make_shared<std::vector<uint8_t>>(bytes, bytes + dataSize);

		task= [modelBytes, url](const std::atomic<bool>& cancelFlag) -> MikanCoreResult
		{
			return getUploadResult(
				HttpDownloader::uploadBytes(url, modelBytes->data(), modelBytes->size(), {}, &cancelFlag), url);
		};
	}

	if (!m_uploadWorker->enqueue(std::move(task), callback, userdata))
		return MikanCoreResult_RequestFailed;

	return MikanCoreResult_Success;
}
