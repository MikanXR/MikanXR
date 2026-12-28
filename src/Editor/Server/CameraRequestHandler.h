// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "MikanCoreTypes.h"
#include "MikanTypeFwd.h"
#include "MulticastDelegate.h"
#include "IServerRequestHandler.h"

#include <map>
#include <memory>
#include <string>

using SharedTextureReadAccessorPtr= std::shared_ptr<class SharedTextureReadAccessor>;
using SharedTextureReadAccessorCameraMap= std::map<MikanCameraID, SharedTextureReadAccessorPtr>;

class RenderTargetClientState
{
public:
	RenderTargetClientState()= default;
	RenderTargetClientState(class MikanClientConnectionState* owner);
	virtual ~RenderTargetClientState();

	MikanClientGraphicsApi getClientGraphicsAPI(MikanCameraID cameraId) const;

	void disposeAllRenderTargetAccessors();

	inline const SharedTextureReadAccessorCameraMap& getRenderTargetAccessorMap() const
	{
		return m_renderTargetReadAccessorCameraMap;
	}
	class SharedTextureReadAccessor* getRenderTargetReadAccessor(MikanCameraID cameraId) const;
	bool hasAllocatedRenderTarget(MikanCameraID cameraId) const;
	bool allocateRenderTargetTextures(MikanCameraID cameraId, const MikanRenderTargetDescriptor& desc);
	void disposeRenderTargetAccessor(MikanCameraID cameraId);
	bool readRenderTargetTextures(MikanCameraID cameraId, const int64_t newFrameIndex,
								  const int64_t newClientFrameIndex);

protected:
	class SharedTextureReadAccessor* getOrAllocateRenderTargetAccessor(MikanCameraID cameraId,
																	   const MikanRenderTargetDescriptor& desc);
	void notifyRenderTargetReleased(class SharedTextureReadAccessor* readAccessor);

private:
	class MikanClientConnectionState* m_owner= nullptr;
	SharedTextureReadAccessorCameraMap m_renderTargetReadAccessorCameraMap;
};

class CameraRequestHandler : public IServerRequestHandler
{
public:
	CameraRequestHandler(class MikanServer* owner)
		: IServerRequestHandler(owner)
	{
	}

	virtual bool startup(class MainWindow* mainWindow) override;
	virtual void shutdown() override {}

	/// Reads each published frame that was waiting for its buffers and has them now. Called
	/// once per tick, after the tick's requests.
	void readPendingRenderTargets();

	// Reads a publish request's params. A publish without a client frame index, as an older client
	// sends, or with one below 0, takes its frame index as its client frame index.
	static bool readPublishRequest(const std::string& utf8RequestString,
								   struct PublishCameraRenderTargetTextures& outRequest);

	void publishCameraNewFrameEvent(const struct MikanCameraNewFrameEvent& newFrameEvent);
	/// The index of the newest video frame a frame event was published for on the camera,
	/// which is the newest one queued for compositing. False when there has been none.
	bool getNewestFrameEventIndex(MikanCameraID cameraId, int64_t& outFrameIndex) const;
	void publishCameraNewPropertiesEvent(const struct MikanCameraNewPropertiesEvent& propertiesEvent);
	void publishCompositorStartedEvent(MikanCompositorID compositorId, MikanCameraID cameraId);
	void publishCompositorStoppedEvent(MikanCompositorID compositorId, MikanCameraID cameraId);

	MulticastDelegate<void(const char* clientId, const struct MikanClientInfo& clientInfo,
						   class SharedTextureReadAccessor* readAccessor)>
		OnClientRenderTargetAllocated;
	MulticastDelegate<void(const char* clientId, class SharedTextureReadAccessor* readAccessor)>
		OnClientRenderTargetReleased;
	// The frame index is the editor video frame the picture answers, -1 free running. The client
	// frame index is the client's own index for it, the frame index for a client that sends none.
	MulticastDelegate<void(const char* clientId, MikanCameraID cameraId, int64_t frameIndex, int64_t clientFrameIndex)>
		OnClientRenderTargetUpdated;

protected:
	void allocateRenderTargetTexturesHandler(const ClientRequest& request, ClientResponse& response);
	void freeRenderTargetTexturesHandler(const ClientRequest& request, ClientResponse& response);
	void frameRenderedHandler(const ClientRequest& request, ClientResponse& response);
	void getCameraPropertiesHandler(const ClientRequest& request, ClientResponse& response);

private:
	std::map<MikanCameraID, int64_t> m_newestFrameEventIndices;
};