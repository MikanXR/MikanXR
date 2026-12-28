// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include "ClientFrameLagTracker.h"
#include "ClientFrameStamp.h"
#include "ClientTextureFrameQueue.h"
#include "CompositorConstants.h"
#include "MikanAPITypes.h"
#include "MikanClientTypes.h"
#include "MulticastDelegate.h"
#include "MikanRendererFwd.h"
#include "NamedValueTable.h"

#include <chrono>
#include <functional>
#include <string>

class ClientSourceManager
{
public:
	struct ClientSource
	{
		std::string clientId;
		MikanClientInfo clientInfo;
		MikanRenderTargetDescriptor desc;
		class SharedTextureReadAccessor* readAccessor= nullptr;
		ClientTextureFrameQueue* textureQueue= nullptr;
		int64_t frameIndex= 0;

		// Publish statistics, so the rate a client actually delivers frames at can be
		// read rather than guessed from the composite
		uint64_t publishCount= 0;
		float publishRateHz= 0.f; // publishes per second over the last completed window
		std::chrono::steady_clock::time_point rateWindowStart;
		int rateWindowCount= 0;

		// How late the client's frames land behind the video, for a client whose frames say
		// which video frame they are for. It holds no frame for a client that runs free.
		ClientFrameLagTracker frameLag;
	};

	explicit ClientSourceManager(int textureQueueSize= 3);
	virtual ~ClientSourceManager()= default;

	// Answers the frame queue depth the camera's video source runs the compositor
	// at, or 0 when unknown. A client's texture ring must hold at least that many
	// frames or the compositor can never find the frame it is about to composite.
	using TextureQueueSizeResolver= std::function<int(MikanCameraID cameraId)>;
	void setTextureQueueSizeResolver(TextureQueueSizeResolver resolver) { m_queueSizeResolver= resolver; }

	bool startup();
	void shutdown();

	inline const NamedValueTable<ClientSource*>& getClientSources() const { return m_clientSources; }
	bool hasClientSource(const std::string& clientId, MikanCameraID cameraId) const;
	bool getClientSourceDimensions(const std::string& clientId, MikanCameraID cameraId, int& outWidth,
								   int& outHeight) const;
	// The first client, in client id order, with a source for the camera, for a graph that takes
	// whichever client is rendering rather than naming one
	bool getFirstClientIdForCamera(MikanCameraID cameraId, std::string& outClientId) const;
	// The client's source for the first camera it renders, null when it has none
	ClientSource* getFirstClientSourceForClient(const std::string& clientId) const;
	// The video frame queue depth the camera's video source runs the compositor at, 0 when unknown
	int getCameraQueueSize(MikanCameraID cameraId) const;
	IMkTexturePtr getClientColorSourceTexture(const std::string& clientId, MikanCameraID cameraId,
											  eTextureSourceColorType textureSourceColorType,
											  int64_t frameIndex= -1) const;
	IMkTexturePtr getClientDepthSourceTexture(const std::string& clientId, MikanCameraID cameraId,
											  eTextureSourceDepthType textureSourceDepthType,
											  int64_t frameIndex= -1) const;
	// Appends, for every client source of the camera, the client frame index of the picture its
	// ring serves for the frame index, -1 for a source with no picture yet
	void appendServedClientFrames(MikanCameraID cameraId, int64_t frameIndex,
								  ClientFrameStampList& outClientFrames) const;

	MulticastDelegate<void(const std::string& clientId, MikanCameraID cameraId)> OnClientSourceConnected;
	MulticastDelegate<void(const std::string& clientId, MikanCameraID cameraId)> OnClientSourceDisconnected;

protected:
	static std::string makeClientSourceTableKey(const char* clientId, MikanCameraID cameraId);
	ClientSource* getClientSource(const char* clientId, MikanCameraID cameraId) const;
	bool addClientSource(const char* clientId, const MikanClientInfo& clientInfo,
						 class SharedTextureReadAccessor* readAccessor);
	bool removeClientSource(const char* clientId, class SharedTextureReadAccessor* readAccessor);
	void destroyClientSource(const std::string& tableKey, ClientSource* clientSource);

	// MikanServer Events
	void onClientRenderTargetAllocated(const char* clientId, const MikanClientInfo& clientInfo,
									   class SharedTextureReadAccessor* readAccessor);
	void onClientRenderTargetReleased(const char* clientId, class SharedTextureReadAccessor* readAccessor);
	void onClientRenderTargetUpdated(const char* clientId, MikanCameraID cameraId, int64_t frameIndex,
									 int64_t clientFrameIndex);

private:
	int m_textureQueueSize= 3;
	TextureQueueSizeResolver m_queueSizeResolver;

	// Data sources used by the compositor layers
	NamedValueTable<ClientSource*> m_clientSources;
};