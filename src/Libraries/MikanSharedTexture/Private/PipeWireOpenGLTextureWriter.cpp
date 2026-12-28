// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "MkGL.h"

#include "PipeWire/PipeWireContext.h"
#include "PipeWire/PipeWireFormat.h"
#include "PipeWire/PipeWireGlSupport.h"
#include "PipeWire/PipeWireSenderStream.h"
#include "SharedTextureLogger.h"
#include "SharedTextureWriterBackend.h"
#include "SpoutGLDepthTexturePacker.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <gbm.h>

#include <fcntl.h>
#include <unistd.h>

#include <cstring>
#include <memory>
#include <string>
#include <vector>

// The OpenGL writer of a platform whose shared texture transport is PipeWire. Each buffer
// type is one video node. A write copies the client's texture into a buffer of the node's
// pool, and publishing a frame sends the buffers written since the last one, stamped with
// the frame index.
//
// A client whose context was made through EGL sends DMA-BUFs, which a receiver on the same
// GPU imports with no copy. A context made any other way has no route to a DMA-BUF, so its
// frames are read back into memory buffers.

namespace
{
// How long publishing waits for one buffer's copy to finish on the GPU, where the display
// gives no fence the PipeWire loop can watch in its place
constexpr GLuint64 k_copyFenceTimeoutNanoseconds= 100ull * 1000ull * 1000ull;

// -- GbmDmaBufAllocator -----
// Allocates the pool's buffers on the GPU the client's context renders on
class GbmDmaBufAllocator : public IPipeWireDmaBufAllocator
{
public:
	~GbmDmaBufAllocator() override
	{
		if (m_gbmDevice != nullptr)
			gbm_device_destroy(m_gbmDevice);
		if (m_renderNodeFd >= 0)
			close(m_renderNodeFd);
	}

	bool open(const std::string& renderNodePath)
	{
		m_renderNodeFd= ::open(renderNodePath.c_str(), O_RDWR | O_CLOEXEC);
		if (m_renderNodeFd < 0)
			return false;

		m_gbmDevice= gbm_create_device(m_renderNodeFd);
		return m_gbmDevice != nullptr;
	}

	bool allocateDmaBuf(uint32_t width, uint32_t height, uint32_t drmFourcc, uint64_t modifier,
						PipeWireDmaBuf& outDmaBuf) override
	{
		gbm_bo* bufferObject=
			gbm_bo_create_with_modifiers2(m_gbmDevice, width, height, drmFourcc, &modifier, 1, GBM_BO_USE_RENDERING);
		if (bufferObject == nullptr)
			return false;

		// The transport carries one plane per buffer
		if (gbm_bo_get_plane_count(bufferObject) != 1)
		{
			gbm_bo_destroy(bufferObject);
			return false;
		}

		outDmaBuf.fd= gbm_bo_get_fd(bufferObject);
		if (outDmaBuf.fd < 0)
		{
			gbm_bo_destroy(bufferObject);
			return false;
		}

		outDmaBuf.allocatorHandle= bufferObject;
		outDmaBuf.modifier= modifier;
		outDmaBuf.stride= gbm_bo_get_stride_for_plane(bufferObject, 0);
		outDmaBuf.offset= gbm_bo_get_offset(bufferObject, 0);
		return true;
	}

	void releaseDmaBuf(PipeWireDmaBuf& dmaBuf) override
	{
		if (dmaBuf.fd >= 0)
			close(dmaBuf.fd);
		if (dmaBuf.allocatorHandle != nullptr)
			gbm_bo_destroy((gbm_bo*)dmaBuf.allocatorHandle);

		dmaBuf= PipeWireDmaBuf();
	}

private:
	int m_renderNodeFd= -1;
	gbm_device* m_gbmDevice= nullptr;
};

// What the writer made in the client's context for one buffer of a pool
struct GlBufferTarget
{
	PipeWireSenderBufferPtr buffer;
	PipeWireDmaBufTexture texture;
};

// One buffer type's node, with the GL objects its pool is written through
struct GlSenderChannel
{
	std::string nodeName;
	PipeWireVideoFormat format;
	std::unique_ptr<PipeWireSenderStream> stream;
	std::vector<GlBufferTarget> targets;

	// Where a memory buffer's frame is turned upright before it is read back
	GLuint stagingTexture= 0;
	GLuint stagingFramebuffer= 0;

	// The buffer written since the last publish, and the fence its copy finishes behind.
	// The fence is a descriptor the PipeWire loop can watch where the display exports
	// one, and a GL sync object the writer has to wait on where it does not.
	PipeWireSenderBufferPtr pendingBuffer;
	int pendingFenceFd= -1;
	// Writes a linked receiver left no buffer for
	int refusedWriteCount= 0;
	GLsync pendingFence= nullptr;
};
} // namespace

// -- PipeWireOpenGLTextureWriter -----
class PipeWireOpenGLTextureWriter : public ISharedTextureWriterBackend
{
public:
	PipeWireOpenGLTextureWriter(const SharedTextureWriterContext& context)
		: m_context(context)
		, m_logger(*context.logger)
	{
	}

	~PipeWireOpenGLTextureWriter() override { dispose(); }

	bool init() override
	{
		const SharedTextureDescriptor* descriptor= m_context.descriptor;

		dispose();

		PipeWireVideoFormat colorFormat;
		if (!PipeWireFormatUtils::getColorFormat(descriptor->color_buffer_type, colorFormat))
		{
			m_logger.log(SharedTextureLogLevel::error, "PipeWireOpenGLTextureWriter: unsupported color buffer type");
			return false;
		}

		const bool bIsEglContext= eglGetCurrentContext() != EGL_NO_CONTEXT;

		std::string error;
		if (!PipeWireGlSupport::ensureGlLoaded(error))
		{
			m_logger.log(SharedTextureLogLevel::error, "PipeWireOpenGLTextureWriter: " + error);
			return false;
		}

		m_pipeWire= PipeWireContext::acquire(error);
		if (m_pipeWire == nullptr)
		{
			m_logger.log(SharedTextureLogLevel::error, "PipeWireOpenGLTextureWriter: " + error);
			return false;
		}

		if (bIsEglContext)
		{
			initDmaBufSupport();
		}
		else
		{
			m_logger.log(SharedTextureLogLevel::info,
						 "PipeWireOpenGLTextureWriter: the OpenGL context was not made through EGL, sending "
						 "memory buffers");
		}

		glGenFramebuffers(1, &m_sourceFramebuffer);

		if (!openChannel(m_colorChannel, m_context.colorSenderName, colorFormat, descriptor->width, descriptor->height))
			return false;

		const uint32_t auxWidth= descriptor->aux_width != 0 ? descriptor->aux_width : descriptor->width;
		const uint32_t auxHeight= descriptor->aux_height != 0 ? descriptor->aux_height : descriptor->height;

		if (descriptor->depth_buffer_type != SharedDepthBufferType::NODEPTH)
		{
			PipeWireVideoFormat depthFormat;
			PipeWireFormatUtils::getDepthFormat(descriptor->depth_buffer_type, depthFormat);
			if (!openChannel(m_depthChannel, m_context.depthSenderName, depthFormat, auxWidth, auxHeight))
				return false;

			if (descriptor->depth_buffer_type != SharedDepthBufferType::PACK_DEPTH_RGBA)
			{
				m_depthTexturePacker= std::make_unique<SpoutGLDepthTexturePacker>(m_logger, nullptr, descriptor);
				if (!m_depthTexturePacker->init())
				{
					m_logger.log(SharedTextureLogLevel::error,
								 "PipeWireOpenGLTextureWriter: failed to init the depth texture packer");
					return false;
				}
			}
		}

		if (descriptor->shadow_buffer_type != SharedShadowBufferType::NOSHADOW)
		{
			PipeWireVideoFormat shadowFormat;
			if (!PipeWireFormatUtils::getShadowFormat(descriptor->shadow_buffer_type, shadowFormat))
			{
				m_logger.log(SharedTextureLogLevel::error,
							 "PipeWireOpenGLTextureWriter: unsupported shadow buffer type");
				return false;
			}
			if (!openChannel(m_shadowChannel, m_context.shadowSenderName, shadowFormat, auxWidth, auxHeight))
				return false;
		}

		return true;
	}

	bool writeColorFrameTexture(void* apiTexturePtr) override
	{
		return writeTexture(m_colorChannel, *(GLuint*)apiTexturePtr);
	}

	bool writeDepthFrameTexture(void* apiTexturePtr, float zNear, float zFar) override
	{
		GLuint textureId= *(GLuint*)apiTexturePtr;

		if (m_depthTexturePacker != nullptr)
		{
			textureId= m_depthTexturePacker->packDepthTexture(textureId, zNear, zFar);
			if (textureId == 0)
				return false;
		}

		return writeTexture(m_depthChannel, textureId);
	}

	bool writeShadowFrameTexture(void* apiTexturePtr) override
	{
		return writeTexture(m_shadowChannel, *(GLuint*)apiTexturePtr);
	}

	void publishFrame(int64_t frameIndex) override
	{
		publishChannel(m_colorChannel, frameIndex);
		publishChannel(m_depthChannel, frameIndex);
		publishChannel(m_shadowChannel, frameIndex);
	}

	void* getPackDepthTextureResourcePtr() const override
	{
		return m_depthTexturePacker != nullptr ? (void*)m_depthTexturePacker->getPackedDepthTextureResourcePtr()
											   : nullptr;
	}

private:
	void dispose()
	{
		m_depthTexturePacker.reset();

		closeChannel(m_colorChannel);
		closeChannel(m_depthChannel);
		closeChannel(m_shadowChannel);

		if (m_sourceFramebuffer != 0)
		{
			glDeleteFramebuffers(1, &m_sourceFramebuffer);
			m_sourceFramebuffer= 0;
		}

		// After the channels, whose buffers hand their memory back to it
		m_allocator.reset();
		m_pipeWire.reset();

		m_eglDisplay= EGL_NO_DISPLAY;
		m_eglDupNativeFenceFd= nullptr;
		m_bHasNativeFenceSync= false;
	}

	// Finds what a DMA-BUF pool needs: the entry point that turns an image into a texture,
	// and an allocator on the GPU the context renders on. Without either the writer sends
	// memory buffers.
	void initDmaBufSupport()
	{
		m_eglDisplay= eglGetCurrentDisplay();
		const auto queryDisplayAttrib= (PFNEGLQUERYDISPLAYATTRIBEXTPROC)eglGetProcAddress("eglQueryDisplayAttribEXT");
		const auto queryDeviceString= (PFNEGLQUERYDEVICESTRINGEXTPROC)eglGetProcAddress("eglQueryDeviceStringEXT");

		const char* renderNodePath= nullptr;
		if (m_eglDisplay != EGL_NO_DISPLAY && queryDisplayAttrib != nullptr && queryDeviceString != nullptr)
		{
			EGLAttrib device= 0;
			if (queryDisplayAttrib(m_eglDisplay, EGL_DEVICE_EXT, &device) && device != 0)
			{
				renderNodePath= queryDeviceString((EGLDeviceEXT)device, EGL_DRM_RENDER_NODE_FILE_EXT);
			}
		}
		// Reading a missing device string raises an EGL error that is not the client's to see
		eglGetError();

		if (renderNodePath == nullptr)
		{
			m_logger.log(SharedTextureLogLevel::info,
						 "PipeWireOpenGLTextureWriter: the EGL display does not name its render node, sending "
						 "memory buffers");
			return;
		}

		auto allocator= std::make_unique<GbmDmaBufAllocator>();
		if (!allocator->open(renderNodePath))
		{
			m_logger.log(SharedTextureLogLevel::info, std::string("PipeWireOpenGLTextureWriter: unable to open ")
														  + renderNodePath + ", sending memory buffers");
			return;
		}

		m_allocator= std::move(allocator);

		const char* displayExtensions= eglQueryString(m_eglDisplay, EGL_EXTENSIONS);
		m_eglDupNativeFenceFd= (PFNEGLDUPNATIVEFENCEFDANDROIDPROC)eglGetProcAddress("eglDupNativeFenceFDANDROID");
		m_bHasNativeFenceSync= m_eglDupNativeFenceFd != nullptr && displayExtensions != nullptr
							   && strstr(displayExtensions, "EGL_ANDROID_native_fence_sync") != nullptr;
	}

	// The modifiers a buffer of the format can have and still be a texture this context
	// renders into
	std::vector<uint64_t> queryRenderableModifiers(uint32_t drmFourcc) const
	{
		if (m_allocator == nullptr)
			return {};

		return PipeWireGlSupport::queryTexture2dModifiers(m_eglDisplay, drmFourcc);
	}

	bool openChannel(GlSenderChannel& channel, const std::string& nodeName, const PipeWireVideoFormat& format,
					 uint32_t width, uint32_t height)
	{
		closeChannel(channel);

		PipeWireSenderStreamConfig config;
		config.nodeName= nodeName;
		config.format= format;
		config.width= width;
		config.height= height;
		config.modifiers= queryRenderableModifiers(format.drmFourcc);
		config.allocator= m_allocator.get();
		config.bListedAsSource= m_context.descriptor->bListedAsSource;

		channel.nodeName= nodeName;
		channel.format= format;
		channel.stream= std::make_unique<PipeWireSenderStream>(m_pipeWire, config);

		std::string error;
		if (!channel.stream->connect(error))
		{
			m_logger.log(SharedTextureLogLevel::error, "PipeWireOpenGLTextureWriter: " + error);
			channel.stream.reset();
			return false;
		}

		return true;
	}

	void closeChannel(GlSenderChannel& channel)
	{
		discardPendingFence(channel);
		channel.pendingBuffer.reset();

		for (GlBufferTarget& target : channel.targets)
		{
			releaseTarget(target);
		}
		channel.targets.clear();

		if (channel.stagingFramebuffer != 0)
			glDeleteFramebuffers(1, &channel.stagingFramebuffer);
		if (channel.stagingTexture != 0)
			glDeleteTextures(1, &channel.stagingTexture);
		channel.stagingFramebuffer= 0;
		channel.stagingTexture= 0;

		channel.stream.reset();
	}

	void releaseTarget(GlBufferTarget& target)
	{
		PipeWireGlSupport::releaseDmaBufTexture(m_eglDisplay, target.texture);
		target= GlBufferTarget();
	}

	// The framebuffer a buffer's frame is drawn into, made the first time the buffer is
	// written. Zero when the buffer cannot be made a render target.
	GLuint getOrCreateTargetFramebuffer(GlSenderChannel& channel, const PipeWireSenderBufferPtr& buffer)
	{
		// PipeWire replaces the pool when a receiver renegotiates
		for (auto it= channel.targets.begin(); it != channel.targets.end();)
		{
			if (it->buffer->bRetired)
			{
				releaseTarget(*it);
				it= channel.targets.erase(it);
			}
			else
			{
				++it;
			}
		}

		for (const GlBufferTarget& target : channel.targets)
		{
			if (target.buffer == buffer)
				return target.texture.framebuffer;
		}

		PipeWireDmaBufLayout layout;
		layout.drmFourcc= channel.format.drmFourcc;
		layout.width= buffer->width;
		layout.height= buffer->height;
		layout.fd= buffer->dmaBuf.fd;
		layout.stride= buffer->dmaBuf.stride;
		layout.offset= buffer->dmaBuf.offset;
		layout.modifier= buffer->dmaBuf.modifier;

		GlBufferTarget target;
		target.buffer= buffer;
		std::string error;
		if (!PipeWireGlSupport::importDmaBufTexture(m_eglDisplay, layout, target.texture, error))
		{
			m_logger.log(SharedTextureLogLevel::error,
						 "PipeWireOpenGLTextureWriter: a buffer of " + channel.nodeName + ": " + error);
			return 0;
		}

		channel.targets.push_back(target);
		return target.texture.framebuffer;
	}

	GLuint getOrCreateStagingFramebuffer(GlSenderChannel& channel, uint32_t width, uint32_t height)
	{
		if (channel.stagingFramebuffer == 0)
		{
			glGenTextures(1, &channel.stagingTexture);
			glBindTexture(GL_TEXTURE_2D, channel.stagingTexture);
			const bool bIsHalfFloat= channel.format.bytesPerPixel == 8;
			glTexImage2D(GL_TEXTURE_2D, 0, bIsHalfFloat ? GL_RGBA16F : GL_RGBA8, (GLsizei)width, (GLsizei)height, 0,
						 GL_RGBA, bIsHalfFloat ? GL_HALF_FLOAT : GL_UNSIGNED_BYTE, nullptr);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

			glGenFramebuffers(1, &channel.stagingFramebuffer);
			glBindFramebuffer(GL_DRAW_FRAMEBUFFER, channel.stagingFramebuffer);
			glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, channel.stagingTexture, 0);
		}

		return channel.stagingFramebuffer;
	}

	bool writeTexture(GlSenderChannel& channel, GLuint textureId)
	{
		if (channel.stream == nullptr || textureId == 0)
			return false;

		for (const std::string& message : channel.stream->takePendingLogMessages())
		{
			m_logger.log(SharedTextureLogLevel::info, message);
		}

		PipeWireGlCopyStateGuard stateGuard;

		GLint textureWidth= 0;
		GLint textureHeight= 0;
		glBindTexture(GL_TEXTURE_2D, textureId);
		glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &textureWidth);
		glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &textureHeight);
		if (textureWidth <= 0 || textureHeight <= 0)
			return false;

		// The node is sized by the texture it is handed, so a client that resizes its render
		// target gets a new node of the same name, which the receiver links again
		const PipeWireSenderStreamConfig& config= channel.stream->getConfig();
		if ((uint32_t)textureWidth != config.width || (uint32_t)textureHeight != config.height)
		{
			const std::string nodeName= channel.nodeName;
			const PipeWireVideoFormat format= channel.format;
			if (!openChannel(channel, nodeName, format, (uint32_t)textureWidth, (uint32_t)textureHeight))
				return false;
		}

		// A second write before a publish replaces the first one's frame
		PipeWireSenderBufferPtr buffer= channel.pendingBuffer;
		if (buffer != nullptr && buffer->bRetired)
		{
			buffer.reset();
		}
		if (buffer == nullptr)
		{
			buffer= channel.stream->acquireBuffer();
		}
		discardPendingFence(channel);
		channel.pendingBuffer= buffer;

		// No receiver is linked, or the receiver holds every buffer of the pool
		if (buffer == nullptr)
		{
			if (channel.stream->isStreaming())
			{
				++channel.refusedWriteCount;
				if (channel.refusedWriteCount == 1 || (channel.refusedWriteCount % 100) == 0)
				{
					m_logger.log(SharedTextureLogLevel::error,
								 "PipeWireOpenGLTextureWriter: no free buffer in " + channel.nodeName + " ("
									 + std::to_string(channel.refusedWriteCount) + " frames not sent so far)");
				}
			}
			return false;
		}

		const GLuint targetFramebuffer= buffer->bIsDmaBuf
											? getOrCreateTargetFramebuffer(channel, buffer)
											: getOrCreateStagingFramebuffer(channel, buffer->width, buffer->height);
		if (targetFramebuffer == 0)
		{
			channel.pendingBuffer.reset();
			return false;
		}

		glBindFramebuffer(GL_READ_FRAMEBUFFER, m_sourceFramebuffer);
		glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textureId, 0);
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, targetFramebuffer);

		// A stream's first row is the top of the picture, and a GL texture's is normally the bottom
		const bool bTurnOver= !m_context.descriptor->bTopRowFirst;
		glBlitFramebuffer(0, 0, textureWidth, textureHeight, 0, bTurnOver ? textureHeight : 0, textureWidth,
						  bTurnOver ? 0 : textureHeight, GL_COLOR_BUFFER_BIT, GL_NEAREST);

		glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);

		if (buffer->bIsDmaBuf)
		{
			createPendingFence(channel);
		}
		else
		{
			glBindFramebuffer(GL_READ_FRAMEBUFFER, targetFramebuffer);
			glReadPixels(0, 0, textureWidth, textureHeight, channel.format.bIsBgra ? GL_BGRA : GL_RGBA,
						 channel.format.bytesPerPixel == 8 ? GL_HALF_FLOAT : GL_UNSIGNED_BYTE, buffer->memoryData);
		}

		return true;
	}

	// Leaves a fence behind the copy just issued. A native fence is a descriptor that
	// signals with no GL context, which is what lets publishing return without waiting.
	void createPendingFence(GlSenderChannel& channel)
	{
		if (m_bHasNativeFenceSync)
		{
			const EGLSync sync= eglCreateSync(m_eglDisplay, EGL_SYNC_NATIVE_FENCE_ANDROID, nullptr);
			// The fence has no descriptor until its commands are flushed
			glFlush();
			if (sync != EGL_NO_SYNC)
			{
				channel.pendingFenceFd= m_eglDupNativeFenceFd(m_eglDisplay, sync);
				eglDestroySync(m_eglDisplay, sync);
			}
			if (channel.pendingFenceFd >= 0)
				return;

			eglGetError();
		}

		channel.pendingFence= glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
		glFlush();
	}

	void discardPendingFence(GlSenderChannel& channel)
	{
		if (channel.pendingFenceFd >= 0)
		{
			close(channel.pendingFenceFd);
			channel.pendingFenceFd= -1;
		}
		if (channel.pendingFence != nullptr)
		{
			glDeleteSync(channel.pendingFence);
			channel.pendingFence= nullptr;
		}
	}

	void publishChannel(GlSenderChannel& channel, int64_t frameIndex)
	{
		if (channel.stream == nullptr || channel.pendingBuffer == nullptr)
			return;

		// The receiver reads the buffer as soon as it arrives, so the copy has to have landed
		// before the buffer is sent
		if (channel.pendingFenceFd >= 0)
		{
			channel.stream->submitBufferAfterFence(channel.pendingBuffer, frameIndex, channel.pendingFenceFd);
			channel.pendingFenceFd= -1;
			channel.pendingBuffer.reset();
			return;
		}

		if (channel.pendingFence != nullptr)
		{
			const GLenum waitResult=
				glClientWaitSync(channel.pendingFence, GL_SYNC_FLUSH_COMMANDS_BIT, k_copyFenceTimeoutNanoseconds);
			if (waitResult == GL_TIMEOUT_EXPIRED || waitResult == GL_WAIT_FAILED)
			{
				m_logger.log(SharedTextureLogLevel::error, "PipeWireOpenGLTextureWriter: the copy into "
															   + channel.nodeName + " did not finish in time");
			}

			glDeleteSync(channel.pendingFence);
			channel.pendingFence= nullptr;
		}

		channel.stream->submitBuffer(channel.pendingBuffer, frameIndex);
		channel.pendingBuffer.reset();
	}

	const SharedTextureWriterContext& m_context;
	SharedTextureLogger& m_logger;

	PipeWireContextPtr m_pipeWire;
	std::unique_ptr<GbmDmaBufAllocator> m_allocator;

	EGLDisplay m_eglDisplay= EGL_NO_DISPLAY;
	PFNEGLDUPNATIVEFENCEFDANDROIDPROC m_eglDupNativeFenceFd= nullptr;
	bool m_bHasNativeFenceSync= false;

	// The read framebuffer a client's texture is attached to for the copy
	GLuint m_sourceFramebuffer= 0;

	GlSenderChannel m_colorChannel;
	GlSenderChannel m_depthChannel;
	GlSenderChannel m_shadowChannel;

	std::unique_ptr<SpoutGLDepthTexturePacker> m_depthTexturePacker;
};

ISharedTextureWriterBackendPtr createOpenGLTextureWriter(const SharedTextureWriterContext& context)
{
	return std::make_unique<PipeWireOpenGLTextureWriter>(context);
}
