// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "MkGL.h"

#include "SharedTextureLogger.h"
#include "SharedTextureWriterBackend.h"
#include "SpoutGLDepthTexturePacker.h"
#include "Syphon/SyphonGlColorEncoder.h"
#include "Syphon/SyphonGlSupport.h"
#include "Syphon/SyphonHeaders.h"

#import <OpenGL/OpenGL.h>

#include <memory>
#include <string>

// The OpenGL writer of a platform whose shared texture transport is Syphon. Each buffer
// type is one Syphon server, named as a Spout sender is. A write copies the client's
// texture into the server's surface, which then holds the latest write, so publishing a
// frame has nothing to send.
//
// A surface's first row is the bottom of the picture, as any OpenGL application publishes
// to Syphon, so the buffers read upright in every Syphon client.
class SyphonOpenGLTextureWriter : public ISharedTextureWriterBackend
{
public:
	SyphonOpenGLTextureWriter(const SharedTextureWriterContext& context)
		: m_context(context)
		, m_logger(*context.logger)
	{
	}

	~SyphonOpenGLTextureWriter() override { dispose(); }

	bool init() override
	{
		@autoreleasepool
		{
			const SharedTextureDescriptor* descriptor= m_context.descriptor;

			dispose();

			// The device a client passes is its window library's context object, whose type this
			// library does not know. The context the write calls are made on is the one current.
			CGLContextObj cglContext= CGLGetCurrentContext();
			if (cglContext == nullptr)
			{
				m_logger.log(SharedTextureLogLevel::error,
							 "SyphonOpenGLTextureWriter: no OpenGL context is current on the calling thread");
				return false;
			}

			std::string error;
			if (!SyphonGlSupport::ensureGlLoaded(error))
			{
				m_logger.log(SharedTextureLogLevel::error, "SyphonOpenGLTextureWriter: " + error);
				return false;
			}

			m_colorServer= openServer(m_context.colorSenderName, cglContext);
			if (m_colorServer == nil)
				return false;

			// A half float shadow buffer needs no pass: it is linear at either depth, and the
			// copy into the surface clamps it
			if (descriptor->color_buffer_type == SharedColorBufferType::RGBA16F)
			{
				m_colorEncoder= std::make_unique<SyphonGlColorEncoder>(m_logger);
				if (!m_colorEncoder->init())
					return false;
			}

			if (descriptor->depth_buffer_type != SharedDepthBufferType::NODEPTH)
			{
				m_depthServer= openServer(m_context.depthSenderName, cglContext);
				if (m_depthServer == nil)
					return false;

				if (descriptor->depth_buffer_type != SharedDepthBufferType::PACK_DEPTH_RGBA)
				{
					m_depthTexturePacker= std::make_unique<SpoutGLDepthTexturePacker>(m_logger, nullptr, descriptor);
					if (!m_depthTexturePacker->init())
					{
						m_logger.log(SharedTextureLogLevel::error,
									 "SyphonOpenGLTextureWriter: failed to init the depth texture packer");
						return false;
					}
				}
			}

			if (descriptor->shadow_buffer_type != SharedShadowBufferType::NOSHADOW)
			{
				m_shadowServer= openServer(m_context.shadowSenderName, cglContext);
				if (m_shadowServer == nil)
					return false;
			}

			return true;
		}
	}

	bool writeColorFrameTexture(void* apiTexturePtr) override
	{
		GLuint textureId= *(GLuint*)apiTexturePtr;

		if (m_colorEncoder != nullptr)
		{
			textureId= m_colorEncoder->encodeTexture(textureId);
			if (textureId == 0)
				return false;
		}

		return writeTexture(m_colorServer, textureId);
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

		return writeTexture(m_depthServer, textureId);
	}

	bool writeShadowFrameTexture(void* apiTexturePtr) override
	{
		return writeTexture(m_shadowServer, *(GLuint*)apiTexturePtr);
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
		m_colorEncoder.reset();

		closeServer(m_colorServer);
		closeServer(m_depthServer);
		closeServer(m_shadowServer);
	}

	SyphonOpenGLServer* openServer(const std::string& serverName, CGLContextObj cglContext)
	{
		SyphonOpenGLServer* server= [[SyphonOpenGLServer alloc] initWithName:@(serverName.c_str())
																	  context:cglContext
																	  options:nil];
		if (server == nil)
		{
			m_logger.log(SharedTextureLogLevel::error,
						 "SyphonOpenGLTextureWriter: failed to start the Syphon server " + serverName);
		}

		return server;
	}

	void closeServer(SyphonOpenGLServer* __strong& server)
	{
		if (server != nil)
		{
			[server stop];
			server= nil;
		}
	}

	bool writeTexture(SyphonOpenGLServer* server, GLuint textureId)
	{
		@autoreleasepool
		{
			if (server == nil || textureId == 0)
				return false;

			GLint textureWidth= 0;
			GLint textureHeight= 0;
			{
				SyphonGlCopyStateGuard stateGuard;

				glBindTexture(GL_TEXTURE_2D, textureId);
				glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &textureWidth);
				glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &textureHeight);
			}
			if (textureWidth <= 0 || textureHeight <= 0)
				return false;

			// The server draws from a context of its own that shares this one's objects, and sees
			// what the client rendered only once those commands have been flushed
			glFlush();

			// The surface is sized by the texture it is handed, so a client that resizes its render
			// target keeps its server. A texture whose first row is the top of the picture is,
			// to Syphon, a flipped one.
			[server publishFrameTexture:textureId
						  textureTarget:GL_TEXTURE_2D
							imageRegion:NSMakeRect(0, 0, textureWidth, textureHeight)
					  textureDimensions:NSMakeSize(textureWidth, textureHeight)
								flipped:(m_context.descriptor->bTopRowFirst ? YES : NO)];

			return true;
		}
	}

	const SharedTextureWriterContext& m_context;
	SharedTextureLogger& m_logger;

	SyphonOpenGLServer* m_colorServer= nil;
	SyphonOpenGLServer* m_depthServer= nil;
	SyphonOpenGLServer* m_shadowServer= nil;

	std::unique_ptr<SpoutGLDepthTexturePacker> m_depthTexturePacker;
	std::unique_ptr<SyphonGlColorEncoder> m_colorEncoder;
};

ISharedTextureWriterBackendPtr createOpenGLTextureWriter(const SharedTextureWriterContext& context)
{
	return std::make_unique<SyphonOpenGLTextureWriter>(context);
}
