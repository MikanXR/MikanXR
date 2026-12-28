// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#include "SharedTextureReader.h"
#include "SharedTextureReceiver.h"
#include "SharedTextureUtility.h"
#include "IMkTexture.h"
#include "Logger.h"
#include "MikanCoreCAPI.h"
#include "SpoutLibrary.h"

#include "MikanProfiler.h"

// Map the descriptor's color/shadow buffer type to the GL internal texture format used for
// the receiving texture. RGBA16F carries HDR half-float values; everything else stays 8-bit RGBA.
static GLint getReceiveColorTextureFormat(MikanColorBufferType colorBufferType)
{
	return (colorBufferType == MikanColorBuffer_RGBA16F) ? (GLint)MK_RGBA16F : GL_RGBA;
}

static GLint getReceiveShadowTextureFormat(MikanShadowBufferType shadowBufferType)
{
	return (shadowBufferType == MikanShadowBuffer_RGBA16F) ? (GLint)MK_RGBA16F : GL_RGBA;
}

class SpoutTextureReader
{
public:
	SpoutTextureReader(SharedTextureReadAccessor* parentAccessor)
		: m_parentAccessor(parentAccessor)
		, m_spoutColorFrame(nullptr)
		, m_spoutDepthFrame(nullptr)
		, m_spoutShadowFrame(nullptr)
	{
	}

	virtual ~SpoutTextureReader() { dispose(); }

	bool init(const MikanRenderTargetDescriptor* descriptor)
	{
		dispose();

		const std::string colorSenderName= m_parentAccessor->getColorSenderName();

		m_spoutColorFrame= GetSpout();
		if (m_spoutColorFrame != nullptr)
		{
			m_spoutColorFrame->SetReceiverName(colorSenderName.c_str());
		}
		else
		{
			MIKAN_LOG_ERROR("SpoutTextureReader") << "Failed to open spout for sender: " << colorSenderName;
			return false;
		}

		if (descriptor->depth_buffer_type != MikanDepthBuffer_NODEPTH)
		{
			const std::string depthSenderName= m_parentAccessor->getDepthSenderName();

			m_spoutDepthFrame= GetSpout();
			if (m_spoutDepthFrame != nullptr)
			{
				m_spoutDepthFrame->SetReceiverName(depthSenderName.c_str());
			}
			else
			{
				MIKAN_LOG_ERROR("SpoutTextureReader") << "Failed to open spout for sender: " << depthSenderName;
				return false;
			}
		}

		if (descriptor->shadow_buffer_type != MikanShadowBuffer_NOSHADOW)
		{
			const std::string shadowSenderName= m_parentAccessor->getShadowSenderName();

			m_spoutShadowFrame= GetSpout();
			if (m_spoutShadowFrame != nullptr)
			{
				m_spoutShadowFrame->SetReceiverName(shadowSenderName.c_str());
			}
			else
			{
				MIKAN_LOG_ERROR("SpoutTextureReader") << "Failed to open spout for sender: " << shadowSenderName;
				return false;
			}
		}

		return true;
	}

	void dispose()
	{
		if (m_spoutColorFrame != nullptr)
		{
			m_spoutColorFrame->Release();
			m_spoutColorFrame= nullptr;
		}

		if (m_spoutDepthFrame != nullptr)
		{
			m_spoutDepthFrame->Release();
			m_spoutDepthFrame= nullptr;
		}

		if (m_spoutShadowFrame != nullptr)
		{
			m_spoutShadowFrame->Release();
			m_spoutShadowFrame= nullptr;
		}
	}

	// Whether a receiving texture has to be rebuilt before the next receive.
	//
	// IsUpdated() reports a sender change exactly once and is cleared by reading it, so on
	// its own it only ever fixes up whichever ring slot happened to be the pending write
	// that frame. Every other slot keeps whatever size it was allocated with, and Spout
	// writes the sender's image into the corner of an oversized texture rather than
	// failing, which surfaces as a composite artifact on the frames those slots serve.
	// Comparing the sizes as well lets every slot converge within one cycle of the ring.
	bool needsTextureRebuild(const std::string& senderName, SPOUTLIBRARY* spoutFrame, IMkTexturePtr texture,
							 int& inout_resizeCount)
	{
		const bool bSenderUpdated= spoutFrame->IsUpdated();

		const int senderWidth= (int)spoutFrame->GetSenderWidth();
		const int senderHeight= (int)spoutFrame->GetSenderHeight();
		if (senderWidth <= 0 || senderHeight <= 0)
			return bSenderUpdated;

		const int textureWidth= (int)texture->getTextureWidth();
		const int textureHeight= (int)texture->getTextureHeight();
		const bool bSizeDiffers= textureWidth != senderWidth || textureHeight != senderHeight;

		if (bSizeDiffers)
		{
			inout_resizeCount++;
			if (inout_resizeCount == 1 || (inout_resizeCount % 100) == 0)
			{
				MIKAN_LOG_INFO("SpoutTextureReader::readRenderTargetTexture")
					<< senderName << " receiving texture was " << textureWidth << "x" << textureHeight
					<< ", resizing to the sender's " << senderWidth << "x" << senderHeight << " (" << inout_resizeCount
					<< " so far)";
			}
		}

		return bSenderUpdated || bSizeDiffers;
	}

	bool readRenderTargetTexture()
	{
		bool bSuccess= false;

		IMkTexturePtr colorTexture= m_parentAccessor->getColorTexture();
		if (colorTexture != nullptr)
		{
			MIKAN_PROFILE_SCOPE("receive color texture");

			if (needsTextureRebuild(m_parentAccessor->getColorSenderName(), m_spoutColorFrame, colorTexture,
									m_colorResizeCount))
			{
				const GLint colorTexFormat=
					getReceiveColorTextureFormat(m_parentAccessor->getRenderTargetDescriptor().color_buffer_type);

				colorTexture->disposeTexture();
				colorTexture->setSize(m_spoutColorFrame->GetSenderWidth(), m_spoutColorFrame->GetSenderHeight());
				colorTexture->setTextureFormat(colorTexFormat);
				colorTexture->setBufferFormat(GL_RGBA);
				colorTexture->createTexture();
			}

			bSuccess= m_spoutColorFrame->ReceiveTexture(colorTexture->getGlTextureId(), GL_TEXTURE_2D);
		}

		IMkTexturePtr depthTexture= m_parentAccessor->getDepthTexture();
		if (depthTexture != nullptr)
		{
			MIKAN_PROFILE_SCOPE("receive depth texture");

			if (needsTextureRebuild(m_parentAccessor->getDepthSenderName(), m_spoutDepthFrame, depthTexture,
									m_depthResizeCount))
			{
				depthTexture->disposeTexture();
				depthTexture->setSize(m_spoutDepthFrame->GetSenderWidth(), m_spoutDepthFrame->GetSenderHeight());
				depthTexture->setTextureFormat(GL_RGBA);
				depthTexture->setBufferFormat(GL_RGBA);
				depthTexture->createTexture();
			}

			bSuccess&= m_spoutDepthFrame->ReceiveTexture(depthTexture->getGlTextureId(), GL_TEXTURE_2D);
		}

		IMkTexturePtr shadowTexture= m_parentAccessor->getShadowTexture();
		if (shadowTexture != nullptr && m_spoutShadowFrame != nullptr)
		{
			MIKAN_PROFILE_SCOPE("receive shadow texture");

			if (needsTextureRebuild(m_parentAccessor->getShadowSenderName(), m_spoutShadowFrame, shadowTexture,
									m_shadowResizeCount))
			{
				const GLint shadowTexFormat=
					getReceiveShadowTextureFormat(m_parentAccessor->getRenderTargetDescriptor().shadow_buffer_type);

				shadowTexture->disposeTexture();
				shadowTexture->setSize(m_spoutShadowFrame->GetSenderWidth(), m_spoutShadowFrame->GetSenderHeight());
				shadowTexture->setTextureFormat(shadowTexFormat);
				shadowTexture->setBufferFormat(GL_RGBA);
				shadowTexture->createTexture();
			}

			bSuccess&= m_spoutShadowFrame->ReceiveTexture(shadowTexture->getGlTextureId(), GL_TEXTURE_2D);
		}

		return bSuccess;
	}

private:
	int m_colorResizeCount= 0;
	int m_depthResizeCount= 0;
	int m_shadowResizeCount= 0;

	SharedTextureReadAccessor* m_parentAccessor;
	SPOUTLIBRARY* m_spoutColorFrame;
	SPOUTLIBRARY* m_spoutDepthFrame;
	SPOUTLIBRARY* m_spoutShadowFrame;
};

// The wire's buffer types as the shared texture library names them. A shadow buffer mirrors
// the color types, so its receiver is asked for by the matching color type.
static SharedColorBufferType toSharedColorBufferType(MikanColorBufferType colorBufferType)
{
	switch (colorBufferType)
	{
	case MikanColorBuffer_RGBA32:
		return SharedColorBufferType::RGBA32;
	case MikanColorBuffer_BGRA32:
		return SharedColorBufferType::BGRA32;
	case MikanColorBuffer_RGBA16F:
		return SharedColorBufferType::RGBA16F;
	default:
		return SharedColorBufferType::NOCOLOR;
	}
}

static SharedColorBufferType toSharedShadowAsColorBufferType(MikanShadowBufferType shadowBufferType)
{
	switch (shadowBufferType)
	{
	case MikanShadowBuffer_RGBA32:
		return SharedColorBufferType::RGBA32;
	case MikanShadowBuffer_BGRA32:
		return SharedColorBufferType::BGRA32;
	case MikanShadowBuffer_RGBA16F:
		return SharedColorBufferType::RGBA16F;
	default:
		return SharedColorBufferType::NOCOLOR;
	}
}

// Reads a client's buffers through the shared texture library's receivers, whether the
// transport queues frames stamped with their frame index or holds the latest one. A frame is read only when
// every buffer the client allocated has arrived for it, so its color, depth, and shadow
// never come from different frames.
class ReceiverTextureReader
{
public:
	ReceiverTextureReader(SharedTextureReadAccessor* parentAccessor)
		: m_parentAccessor(parentAccessor)
	{
	}

	bool init(const MikanRenderTargetDescriptor* descriptor, const SharedTextureReceiverFactory& receiverFactory)
	{
		m_colorReceiver= receiverFactory(m_parentAccessor->getColorSenderName(),
										 toSharedColorBufferType(descriptor->color_buffer_type));
		if (m_colorReceiver == nullptr)
			return false;

		if (descriptor->depth_buffer_type != MikanDepthBuffer_NODEPTH)
		{
			// Depth is packed into 8-bit RGBA whatever type the client rendered it as
			m_depthReceiver= receiverFactory(m_parentAccessor->getDepthSenderName(), SharedColorBufferType::RGBA32);
			if (m_depthReceiver == nullptr)
				return false;
		}

		if (descriptor->shadow_buffer_type != MikanShadowBuffer_NOSHADOW)
		{
			m_shadowReceiver= receiverFactory(m_parentAccessor->getShadowSenderName(),
											  toSharedShadowAsColorBufferType(descriptor->shadow_buffer_type));
			if (m_shadowReceiver == nullptr)
				return false;
		}

		return true;
	}

	// Whether the frames say their own index when they arrive, which the color buffer's
	// receiver answers for all three
	bool announcesFrames() const { return m_colorReceiver->announcesFrames(); }
	bool peekArrivedFrame(int64_t& outFrameIndex) const { return m_colorReceiver->peekArrivedFrame(outFrameIndex); }

	// Whether every buffer of the frame has arrived
	bool hasFrame(int64_t frameIndex) const
	{
		return m_colorReceiver->hasFrame(frameIndex)
			   && (m_depthReceiver == nullptr || m_depthReceiver->hasFrame(frameIndex))
			   && (m_shadowReceiver == nullptr || m_shadowReceiver->hasFrame(frameIndex));
	}

	void discardFrame(int64_t frameIndex)
	{
		m_colorReceiver->discardFrame(frameIndex);
		if (m_depthReceiver != nullptr)
			m_depthReceiver->discardFrame(frameIndex);
		if (m_shadowReceiver != nullptr)
			m_shadowReceiver->discardFrame(frameIndex);
	}

	bool readRenderTargetTexture(int64_t frameIndex)
	{
		const MikanRenderTargetDescriptor& descriptor= m_parentAccessor->getRenderTargetDescriptor();
		bool bSuccess= false;

		IMkTexturePtr colorTexture= m_parentAccessor->getColorTexture();
		if (colorTexture != nullptr)
		{
			MIKAN_PROFILE_SCOPE("receive color texture");

			bSuccess= receiveTexture(m_colorReceiver, frameIndex, colorTexture,
									 getReceiveColorTextureFormat(descriptor.color_buffer_type));
		}

		IMkTexturePtr depthTexture= m_parentAccessor->getDepthTexture();
		if (depthTexture != nullptr && m_depthReceiver != nullptr)
		{
			MIKAN_PROFILE_SCOPE("receive depth texture");

			bSuccess&= receiveTexture(m_depthReceiver, frameIndex, depthTexture, GL_RGBA);
		}

		IMkTexturePtr shadowTexture= m_parentAccessor->getShadowTexture();
		if (shadowTexture != nullptr && m_shadowReceiver != nullptr)
		{
			MIKAN_PROFILE_SCOPE("receive shadow texture");

			bSuccess&= receiveTexture(m_shadowReceiver, frameIndex, shadowTexture,
									  getReceiveShadowTextureFormat(descriptor.shadow_buffer_type));
		}

		return bSuccess;
	}

private:
	bool receiveTexture(const ISharedTextureReceiverPtr& receiver, int64_t frameIndex, IMkTexturePtr texture,
						GLint textureFormat)
	{
		uint32_t frameWidth= 0;
		uint32_t frameHeight= 0;
		if (!receiver->getFrameSize(frameWidth, frameHeight))
			return false;

		// Every ring slot is rebuilt to the sender's size the first time it receives
		if (texture->getTextureWidth() != frameWidth || texture->getTextureHeight() != frameHeight
			|| texture->getGlTextureId() == 0)
		{
			texture->disposeTexture();
			texture->setSize((uint16_t)frameWidth, (uint16_t)frameHeight);
			texture->setTextureFormat(textureFormat);
			texture->setBufferFormat(GL_RGBA);
			texture->createTexture();
		}

		return receiver->receiveFrame(frameIndex, texture->getGlTextureId());
	}

	SharedTextureReadAccessor* m_parentAccessor;
	ISharedTextureReceiverPtr m_colorReceiver;
	ISharedTextureReceiverPtr m_depthReceiver;
	ISharedTextureReceiverPtr m_shadowReceiver;
};

//-- SharedTextureReadAccessor -----
// How long a published frame waits for the last of its buffers before it is dropped
static const std::chrono::milliseconds k_pendingFrameDeadline(100);

// The one reader initialize created, if any. The other stays null.
struct RenderTargetReaderImpl
{
	SpoutTextureReader* spoutTextureReader= nullptr;
	ReceiverTextureReader* receiverTextureReader= nullptr;
};

SharedTextureReadAccessor::SharedTextureReadAccessor(const std::string& senderPrefix, MikanCameraID cameraId)
	: m_senderPrefix(senderPrefix)
	, m_cameraId(cameraId)
	, m_lastFrameRenderedIndex(0)
	, m_colorTexture(nullptr)
	, m_depthTexture(nullptr)
	, m_shadowTexture(nullptr)
	, m_readerImpl(new RenderTargetReaderImpl)
{
	m_descriptor= MikanRenderTargetDescriptor();
}

SharedTextureReadAccessor::~SharedTextureReadAccessor()
{
	dispose();
	delete m_readerImpl;
	m_readerImpl= nullptr;
}

// The receivers of the transport this build ships for local clients
static ISharedTextureReceiverPtr createLocalSharedTextureReceiver(const std::string& senderName,
																  SharedColorBufferType bufferType)
{
	const SharedTextureLogCallback logCallback= [](SharedTextureLogLevel level, const std::string& message)
	{
		if (level == SharedTextureLogLevel::error)
		{
			MIKAN_LOG_ERROR("ReceiverTextureReader") << message;
		}
		else
		{
			MIKAN_LOG_INFO("ReceiverTextureReader") << message;
		}
	};

	return createSharedTextureReceiver(senderName, bufferType, logCallback);
}

// Every client API whose frames arrive as senders of the platform's transport. The reader opens
// a sender by name, so what the client rendered with only decides whether its writer could
// produce one.
static bool isSpoutBackedGraphicsApi(MikanClientGraphicsApi graphicsAPI)
{
	return graphicsAPI == MikanClientGraphicsApi_Direct3D9 || graphicsAPI == MikanClientGraphicsApi_Direct3D11
		   || graphicsAPI == MikanClientGraphicsApi_Direct3D12 || graphicsAPI == MikanClientGraphicsApi_OpenGL
		   || graphicsAPI == MikanClientGraphicsApi_Metal || graphicsAPI == MikanClientGraphicsApi_Vulkan;
}

bool SharedTextureReadAccessor::initialize(const MikanRenderTargetDescriptor* descriptor)
{
	bool bSuccess= false;

	dispose();

	m_descriptor= *descriptor;
	m_lastFrameRenderedIndex= 0;

	// Make a spout sender name for the color buffer
	if (!makeSpoutSenderName(m_senderPrefix, m_cameraId, SharedTextureType::COLOR, m_colorSenderName))
	{
		MIKAN_LOG_ERROR("SharedTextureReadAccessor") << "Failed to create spout color texture sender name.";
		return false;
	}

	// Make a spout sender name for the depth buffer
	if (descriptor->depth_buffer_type != MikanDepthBuffer_NODEPTH)
	{
		if (!makeSpoutSenderName(m_senderPrefix, m_cameraId, SharedTextureType::DEPTH, m_depthSenderName))
		{
			MIKAN_LOG_ERROR("SharedTextureReadAccessor") << "Failed to create spout depth texture sender name.";
			return false;
		}
	}
	else
	{
		m_depthSenderName= "";
	}

	// Make a spout sender name for the (optional) shadow buffer
	if (descriptor->shadow_buffer_type != MikanShadowBuffer_NOSHADOW)
	{
		if (!makeSpoutSenderName(m_senderPrefix, m_cameraId, SharedTextureType::SHADOW, m_shadowSenderName))
		{
			MIKAN_LOG_ERROR("SharedTextureReadAccessor") << "Failed to create spout shadow texture sender name.";
			return false;
		}
	}
	else
	{
		m_shadowSenderName= "";
	}

	// A connection that brings its own receivers has no local sender to fall back to
	if (m_receiverFactory)
	{
		ReceiverTextureReader* receiverTextureReader= new ReceiverTextureReader(this);
		if (!receiverTextureReader->init(descriptor, m_receiverFactory))
		{
			MIKAN_LOG_ERROR("SharedTextureReadAccessor")
				<< "The connection's receiver factory gave no receiver for a buffer of: " << m_colorSenderName;
			delete receiverTextureReader;
			return false;
		}

		m_readerImpl->receiverTextureReader= receiverTextureReader;
		return true;
	}

	// Allocate a reader implementation. The library's receivers are tried first: where they
	// exist, there is no Spout to open the senders through.
	if (isSpoutBackedGraphicsApi(descriptor->graphicsAPI))
	{
		ReceiverTextureReader* receiverTextureReader= new ReceiverTextureReader(this);
		if (receiverTextureReader->init(descriptor, createLocalSharedTextureReceiver))
		{
			m_readerImpl->receiverTextureReader= receiverTextureReader;
			return true;
		}
		delete receiverTextureReader;
	}

	if (isSpoutBackedGraphicsApi(descriptor->graphicsAPI))
	{
		m_readerImpl->spoutTextureReader= new SpoutTextureReader(this);

		bSuccess= m_readerImpl->spoutTextureReader->init(descriptor);
	}

	return bSuccess;
}

void SharedTextureReadAccessor::dispose()
{
	assert(m_readerImpl != nullptr);
	delete m_readerImpl->receiverTextureReader;
	m_readerImpl->receiverTextureReader= nullptr;
	m_bHasPendingFrame= false;

	if (m_readerImpl->spoutTextureReader != nullptr)
	{
		m_readerImpl->spoutTextureReader->dispose();
		delete m_readerImpl->spoutTextureReader;
		m_readerImpl->spoutTextureReader= nullptr;
	}

	m_descriptor= {};
}

bool SharedTextureReadAccessor::readRenderTargetTextures(const int64_t newFrameIndex, const int64_t newClientFrameIndex)
{
	bool bSuccess= false;

	if (ReceiverTextureReader* receiverTextureReader= m_readerImpl->receiverTextureReader)
	{
		// The publish crossed ahead of its frame, which is read when it arrives
		if (receiverTextureReader->announcesFrames())
		{
			m_bHasPendingFrame= false;
			return false;
		}

		// A newer publish replaces one whose buffers never all arrived
		if (m_bHasPendingFrame && m_pendingFrameIndex != newFrameIndex)
		{
			receiverTextureReader->discardFrame(m_pendingFrameIndex);
			logDroppedFrame();
		}
		m_bHasPendingFrame= false;

		if (receiverTextureReader->hasFrame(newFrameIndex))
		{
			m_lastFrameRenderedIndex= newFrameIndex;
			return receiverTextureReader->readRenderTargetTexture(newFrameIndex);
		}

		// The buffers follow the publish. The frame is read when the last one arrives.
		m_bHasPendingFrame= true;
		m_pendingFrameIndex= newFrameIndex;
		m_pendingClientFrameIndex= newClientFrameIndex;
		m_pendingFrameTime= std::chrono::steady_clock::now();
		return false;
	}

	if (SpoutTextureReader* spoutTextureReader= m_readerImpl->spoutTextureReader)
	{
		m_lastFrameRenderedIndex= newFrameIndex;

		bSuccess= spoutTextureReader->readRenderTargetTexture();
	}

	return bSuccess;
}

bool SharedTextureReadAccessor::readPendingRenderTargetTextures(int64_t& outFrameIndex, int64_t& outClientFrameIndex)
{
	ReceiverTextureReader* receiverTextureReader= m_readerImpl->receiverTextureReader;
	if (receiverTextureReader == nullptr)
		return false;

	if (receiverTextureReader->announcesFrames())
	{
		// A publish held from before the frames began to announce themselves is theirs now
		m_bHasPendingFrame= false;

		int64_t arrivedFrameIndex= 0;
		if (!receiverTextureReader->peekArrivedFrame(arrivedFrameIndex)
			|| !receiverTextureReader->hasFrame(arrivedFrameIndex))
		{
			return false;
		}

		if (!receiverTextureReader->readRenderTargetTexture(arrivedFrameIndex))
		{
			// What could not be read whole is let go, so the frames behind it are not held up
			receiverTextureReader->discardFrame(arrivedFrameIndex);
			return false;
		}

		// The publish that would carry a client frame index was let go, so the frame's own
		// index stands in for it
		m_lastFrameRenderedIndex= arrivedFrameIndex;
		outFrameIndex= arrivedFrameIndex;
		outClientFrameIndex= arrivedFrameIndex;
		return true;
	}

	if (!m_bHasPendingFrame)
		return false;

	if (receiverTextureReader->hasFrame(m_pendingFrameIndex))
	{
		m_bHasPendingFrame= false;
		m_lastFrameRenderedIndex= m_pendingFrameIndex;
		outFrameIndex= m_pendingFrameIndex;
		outClientFrameIndex= m_pendingClientFrameIndex;
		return receiverTextureReader->readRenderTargetTexture(m_pendingFrameIndex);
	}

	if (std::chrono::steady_clock::now() - m_pendingFrameTime > k_pendingFrameDeadline)
	{
		// One buffer type never delivered this frame. What did arrive is let go, so a
		// frame's color is never shown against another frame's depth.
		receiverTextureReader->discardFrame(m_pendingFrameIndex);
		m_bHasPendingFrame= false;

		logDroppedFrame();
	}

	return false;
}

void SharedTextureReadAccessor::logDroppedFrame()
{
	++m_droppedFrameCount;
	if (m_droppedFrameCount == 1 || (m_droppedFrameCount % 100) == 0)
	{
		MIKAN_LOG_WARNING("SharedTextureReadAccessor")
			<< m_colorSenderName << " frame " << m_pendingFrameIndex << " dropped: its buffers did not all arrive ("
			<< m_droppedFrameCount << " so far)";
	}
}
