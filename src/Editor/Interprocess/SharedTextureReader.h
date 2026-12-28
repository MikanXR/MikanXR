// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include <chrono>
#include <functional>
#include <stdint.h>
#include <memory>
#include <string>

#include "MikanCoreTypes.h"

class IMkTexture;
typedef std::shared_ptr<IMkTexture> IMkTexturePtr;

class ISharedTextureReceiver;
using ISharedTextureReceiverPtr= std::shared_ptr<ISharedTextureReceiver>;
enum class SharedColorBufferType : int;

/// Makes the receiver for one of a client's buffers, given the sender name the accessor
/// derived for that buffer and the buffer type its frames arrive as. Empty when none can be made.
using SharedTextureReceiverFactory=
	std::function<ISharedTextureReceiverPtr(const std::string& senderName, SharedColorBufferType bufferType)>;

class SharedTextureReadAccessor
{
public:
	SharedTextureReadAccessor(const std::string& senderPrefix, MikanCameraID cameraId);
	~SharedTextureReadAccessor();

	/// Where the next initialize gets its receivers. When set, the client's buffers are read
	/// only through it, whatever graphics API the client names, with no Spout fallback.
	void setReceiverFactory(const SharedTextureReceiverFactory& factory) { m_receiverFactory= factory; }
	bool initialize(const MikanRenderTargetDescriptor* descriptor);
	void dispose();
	void setColorTexture(IMkTexturePtr texture) { m_colorTexture= texture; }
	void setDepthTexture(IMkTexturePtr texture) { m_depthTexture= texture; }
	void setShadowTexture(IMkTexturePtr texture) { m_shadowTexture= texture; }
	inline MikanCameraID getCameraId() const { return m_cameraId; }
	inline IMkTexturePtr getColorTexture() const { return m_colorTexture; }
	inline IMkTexturePtr getDepthTexture() const { return m_depthTexture; }
	inline IMkTexturePtr getShadowTexture() const { return m_shadowTexture; }
	inline int64_t getLastFrameRenderedIndex() const { return m_lastFrameRenderedIndex; }
	/// Reads the client's buffers for a published frame into the textures set above. False
	/// when the read failed, and also when the transport delivers a frame's buffers after
	/// its publish and they have not all arrived, in which case the frame is held pending.
	/// False too for a transport whose frames announce themselves: those are read when they
	/// arrive, under the index they carry, and the publish reads nothing. A frame held
	/// pending keeps the publish's client frame index.
	bool readRenderTargetTextures(const int64_t newFrameIndex, const int64_t newClientFrameIndex);
	/// Reads the pending frame once its buffers have all arrived, giving its frame index and
	/// its publish's client frame index, which are given even when the read into the textures
	/// fails. A frame still incomplete past its deadline is dropped. For a transport whose
	/// frames announce themselves, reads the oldest frame that has arrived, one frame a call,
	/// and gives the index it carries as both.
	bool readPendingRenderTargetTextures(int64_t& outFrameIndex, int64_t& outClientFrameIndex);

	MikanClientGraphicsApi getClientGraphicsAPI() const { return m_descriptor.graphicsAPI; }
	inline const std::string& getColorSenderName() const { return m_colorSenderName; }
	inline const std::string& getDepthSenderName() const { return m_depthSenderName; }
	inline const std::string& getShadowSenderName() const { return m_shadowSenderName; }
	inline const MikanRenderTargetDescriptor& getRenderTargetDescriptor() const { return m_descriptor; }

private:
	void logDroppedFrame();

	std::string m_senderPrefix;
	MikanCameraID m_cameraId;
	MikanRenderTargetDescriptor m_descriptor;
	int64_t m_lastFrameRenderedIndex;
	std::string m_colorSenderName;
	std::string m_depthSenderName;
	std::string m_shadowSenderName;
	IMkTexturePtr m_colorTexture;
	IMkTexturePtr m_depthTexture;
	IMkTexturePtr m_shadowTexture;
	SharedTextureReceiverFactory m_receiverFactory;
	struct RenderTargetReaderImpl* m_readerImpl;

	// The published frame whose buffers have not all arrived yet
	bool m_bHasPendingFrame= false;
	int64_t m_pendingFrameIndex= 0;
	int64_t m_pendingClientFrameIndex= 0;
	std::chrono::steady_clock::time_point m_pendingFrameTime;
	int m_droppedFrameCount= 0;
};
using SharedTextureReadAccessorPtr= std::shared_ptr<SharedTextureReadAccessor>;