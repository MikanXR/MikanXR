// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "SharedTextureLogger.h"
#include "SharedTextureWriterBackend.h"
#include "Syphon/SyphonHeaders.h"
#include "Syphon/SyphonMetalColorEncoder.h"
#include "Syphon/SyphonMetalDepthPacker.h"

#import <Metal/Metal.h>

#include <memory>
#include <string>

// The Metal writer of a platform whose shared texture transport is Syphon. Each buffer type
// is one Syphon server, named as a Spout sender is. The device a client sets is its
// id<MTLDevice>, the command queue it may set is its id<MTLCommandQueue>, and a texture
// pointer is an id<MTLTexture> the writer can sample.
//
// A write encodes the copy into the server's surface onto one command buffer per frame.
// Publishing commits that buffer and waits for it, so the surfaces hold the frame by the
// time the publish request says they do.
//
// A client calls in from a render thread that may drain no autorelease pool, so each entry
// point drains its own.
//
// A Metal texture's first row is the top of the picture and a surface's is the bottom, as
// any OpenGL application publishes to Syphon, so every texture is published as flipped.
class SyphonMetalTextureWriter : public ISharedTextureWriterBackend
{
public:
	SyphonMetalTextureWriter(const SharedTextureWriterContext& context)
		: m_context(context)
		, m_logger(*context.logger)
	{
	}

	~SyphonMetalTextureWriter() override { dispose(); }

	bool init() override
	{
		@autoreleasepool
		{
			const SharedTextureDescriptor* descriptor= m_context.descriptor;

			dispose();

			m_device= (__bridge id<MTLDevice>)m_context.apiDeviceInterface;
			if (m_device == nil)
			{
				m_logger.log(SharedTextureLogLevel::error,
							 "SyphonMetalTextureWriter: no Metal device was set as the graphics device interface");
				return false;
			}

			// On the client's own queue the copies run after the rendering they read, in the
			// order the client committed it. A queue made here gives no such order.
			m_commandQueue= (__bridge id<MTLCommandQueue>)m_context.apiCommandQueueInterface;
			if (m_commandQueue == nil)
			{
				m_logger.log(SharedTextureLogLevel::info,
							 "SyphonMetalTextureWriter: no command queue was set, copying on a queue of the writer's "
							 "own. The client has to finish its rendering before it writes.");
				m_commandQueue= [m_device newCommandQueue];
			}

			m_colorServer= openServer(m_context.colorSenderName);
			if (m_colorServer == nil)
				return false;

			// A half float shadow buffer needs no pass: it is linear at either depth, and the
			// copy into the surface clamps it
			if (descriptor->color_buffer_type == SharedColorBufferType::RGBA16F)
			{
				m_colorEncoder= std::make_unique<SyphonMetalColorEncoder>(m_logger);
				if (!m_colorEncoder->init(m_device))
					return false;
			}

			if (descriptor->depth_buffer_type != SharedDepthBufferType::NODEPTH)
			{
				m_depthServer= openServer(m_context.depthSenderName);
				if (m_depthServer == nil)
					return false;

				if (descriptor->depth_buffer_type != SharedDepthBufferType::PACK_DEPTH_RGBA)
				{
					m_depthPacker= std::make_unique<SyphonMetalDepthPacker>(m_logger, descriptor->depth_buffer_type);
					if (!m_depthPacker->init(m_device))
						return false;
				}
			}

			if (descriptor->shadow_buffer_type != SharedShadowBufferType::NOSHADOW)
			{
				m_shadowServer= openServer(m_context.shadowSenderName);
				if (m_shadowServer == nil)
					return false;
			}

			return true;
		}
	}

	bool writeColorFrameTexture(void* apiTexturePtr) override
	{
		@autoreleasepool
		{
			id<MTLTexture> texture= (__bridge id<MTLTexture>)apiTexturePtr;
			if (texture == nil)
				return false;

			if (m_colorEncoder != nullptr)
			{
				texture= m_colorEncoder->encodeTexture(texture, getFrameCommandBuffer());
				if (texture == nil)
					return false;
			}

			return writeTexture(m_colorServer, texture);
		}
	}

	bool writeDepthFrameTexture(void* apiTexturePtr, float zNear, float zFar) override
	{
		@autoreleasepool
		{
			id<MTLTexture> texture= (__bridge id<MTLTexture>)apiTexturePtr;
			if (texture == nil)
				return false;

			if (m_depthPacker != nullptr)
			{
				texture= m_depthPacker->packDepthTexture(texture, getFrameCommandBuffer(), zNear, zFar);
				if (texture == nil)
					return false;
			}

			return writeTexture(m_depthServer, texture);
		}
	}

	bool writeShadowFrameTexture(void* apiTexturePtr) override
	{
		@autoreleasepool
		{
			return writeTexture(m_shadowServer, (__bridge id<MTLTexture>)apiTexturePtr);
		}
	}

	void publishFrame(int64_t /*frameIndex*/) override
	{
		@autoreleasepool
		{
			if (m_frameCommandBuffer == nil)
				return;

			// Syphon tells a server's clients of the frame when the buffer completes
			[m_frameCommandBuffer commit];
			[m_frameCommandBuffer waitUntilCompleted];
			m_frameCommandBuffer= nil;
		}
	}

	void* getPackDepthTextureResourcePtr() const override
	{
		return m_depthPacker != nullptr ? (__bridge void*)m_depthPacker->getPackedDepthTexture() : nullptr;
	}

private:
	void dispose()
	{
		m_frameCommandBuffer= nil;
		m_depthPacker.reset();
		m_colorEncoder.reset();

		closeServer(m_colorServer);
		closeServer(m_depthServer);
		closeServer(m_shadowServer);

		m_commandQueue= nil;
		m_device= nil;
	}

	SyphonMetalServer* openServer(const std::string& serverName)
	{
		SyphonMetalServer* server= [[SyphonMetalServer alloc] initWithName:@(serverName.c_str())
																	 device:m_device
																	options:nil];
		if (server == nil)
		{
			m_logger.log(SharedTextureLogLevel::error,
						 "SyphonMetalTextureWriter: failed to start the Syphon server " + serverName);
		}

		return server;
	}

	void closeServer(SyphonMetalServer* __strong& server)
	{
		if (server != nil)
		{
			[server stop];
			server= nil;
		}
	}

	// The buffer every write of a frame is encoded onto, made by the first of them
	id<MTLCommandBuffer> getFrameCommandBuffer()
	{
		if (m_frameCommandBuffer == nil)
		{
			m_frameCommandBuffer= [m_commandQueue commandBuffer];
			m_frameCommandBuffer.label= @"Mikan shared texture frame";
		}

		return m_frameCommandBuffer;
	}

	bool writeTexture(SyphonMetalServer* server, id<MTLTexture> texture)
	{
		if (server == nil || texture == nil)
			return false;

		// A surface carries the texels as they are stored. Sampled through its own format, an
		// sRGB texture would be decoded on the way, so it is read through the linear twin.
		id<MTLTexture> sourceTexture= texture;
		const MTLPixelFormat storedFormat= getStoredPixelFormat(texture.pixelFormat);
		if (storedFormat != texture.pixelFormat)
		{
			sourceTexture= [texture newTextureViewWithPixelFormat:storedFormat];
			if (sourceTexture == nil)
				return false;
		}

		[server publishFrameTexture:sourceTexture
					onCommandBuffer:getFrameCommandBuffer()
						imageRegion:NSMakeRect(0, 0, sourceTexture.width, sourceTexture.height)
							flipped:YES];

		return true;
	}

	static MTLPixelFormat getStoredPixelFormat(MTLPixelFormat pixelFormat)
	{
		switch (pixelFormat)
		{
		case MTLPixelFormatBGRA8Unorm_sRGB:
			return MTLPixelFormatBGRA8Unorm;
		case MTLPixelFormatRGBA8Unorm_sRGB:
			return MTLPixelFormatRGBA8Unorm;
		default:
			return pixelFormat;
		}
	}

	const SharedTextureWriterContext& m_context;
	SharedTextureLogger& m_logger;

	id<MTLDevice> m_device= nil;
	id<MTLCommandQueue> m_commandQueue= nil;
	id<MTLCommandBuffer> m_frameCommandBuffer= nil;

	SyphonMetalServer* m_colorServer= nil;
	SyphonMetalServer* m_depthServer= nil;
	SyphonMetalServer* m_shadowServer= nil;

	std::unique_ptr<SyphonMetalDepthPacker> m_depthPacker;
	std::unique_ptr<SyphonMetalColorEncoder> m_colorEncoder;
};

ISharedTextureWriterBackendPtr createMetalTextureWriter(const SharedTextureWriterContext& context)
{
	return std::make_unique<SyphonMetalTextureWriter>(context);
}
