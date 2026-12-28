// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "MkGL.h"

#include "SharedTextureLogger.h"
#include "SharedTextureReceiver.h"
#include "Syphon/SyphonGlSupport.h"
#include "Syphon/SyphonHeaders.h"

#import <OpenGL/OpenGL.h>

#include <string>

// The receiver of a platform whose shared texture transport is Syphon. A Syphon server
// holds the latest frame written to it and says nothing of which frame that is, so a
// frame is read on its sender's word that it was published, as a Spout sender's is.
//
// Servers are found through Syphon's directory, which hears of them on the main run loop
// of this process and of the sender's. Both have to be running theirs.
class SyphonTextureReceiver : public ISharedTextureReceiver
{
public:
	SyphonTextureReceiver(const std::string& senderName, SharedTextureLogCallback logCallback)
		: m_senderName(senderName)
	{
		m_logger.setLogCallback(logCallback);
	}

	~SyphonTextureReceiver() override
	{
		closeClient();

		if (m_sourceFramebuffer != 0)
			glDeleteFramebuffers(1, &m_sourceFramebuffer);
		if (m_targetFramebuffer != 0)
			glDeleteFramebuffers(1, &m_targetFramebuffer);
	}

	bool getFrameSize(uint32_t& outWidth, uint32_t& outHeight) override
	{
		@autoreleasepool
		{
			if (!hasPublishedFrame())
				return false;

			outWidth= m_frameWidth;
			outHeight= m_frameHeight;
			return true;
		}
	}

	bool hasFrame(int64_t /*frameIndex*/) override
	{
		@autoreleasepool
		{
			return hasPublishedFrame();
		}
	}

	bool receiveFrame(int64_t /*frameIndex*/, uint32_t glTextureId) override
	{
		@autoreleasepool
		{
			// The size the caller made its texture for is the one last reported. A sender that
			// resized since is read on the next call, into a texture of the new size.
			const uint32_t expectedWidth= m_frameWidth;
			const uint32_t expectedHeight= m_frameHeight;

			SyphonOpenGLImage* image= fetchFrameImage();
			if (image == nil || glTextureId == 0)
				return false;
			if (m_frameWidth != expectedWidth || m_frameHeight != expectedHeight)
				return false;

			SyphonGlCopyStateGuard stateGuard;

			if (m_sourceFramebuffer == 0)
			{
				glGenFramebuffers(1, &m_sourceFramebuffer);
				glGenFramebuffers(1, &m_targetFramebuffer);
			}

			// A surface is a rectangle texture in this context, which nothing in the editor
			// samples, so the frame is copied into the 2D texture it is read from
			glBindFramebuffer(GL_READ_FRAMEBUFFER, m_sourceFramebuffer);
			glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_RECTANGLE, image.textureName, 0);
			glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_targetFramebuffer);
			glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, glTextureId, 0);

			const bool bIsComplete= glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE
									&& glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
			if (bIsComplete)
			{
				// A surface's first row is the bottom of the picture, and the texture's is the top
				const GLint width= (GLint)m_frameWidth;
				const GLint height= (GLint)m_frameHeight;
				glBlitFramebuffer(0, 0, width, height, 0, height, width, 0, GL_COLOR_BUFFER_BIT, GL_NEAREST);
			}

			glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_RECTANGLE, 0, 0);
			glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);

			return bIsComplete;
		}
	}

	void discardFrame(int64_t /*frameIndex*/) override {}

private:
	// Whether the server has been found and has published. The size is the one its last
	// fetched frame had, which a frame is fetched for only while none is known, since
	// wrapping a surface in a texture is not free and this is asked several times a frame.
	bool hasPublishedFrame()
	{
		if (m_client != nil && m_client.isValid && m_frameWidth > 0)
			return true;

		return fetchFrameImage() != nil;
	}

	// The server's current frame as a texture of this context, with the size it has. Nil
	// until the server has been found and has published.
	SyphonOpenGLImage* fetchFrameImage()
	{
		if (m_client != nil && !m_client.isValid)
		{
			m_logger.log(SharedTextureLogLevel::info, "SyphonTextureReceiver: the server " + m_senderName + " is gone");
			closeClient();
		}

		if (m_client == nil && !openClient())
			return nil;

		SyphonOpenGLImage* image= [m_client newFrameImage];
		if (image == nil)
			return nil;

		m_frameWidth= (uint32_t)image.textureSize.width;
		m_frameHeight= (uint32_t)image.textureSize.height;
		return (m_frameWidth > 0 && m_frameHeight > 0) ? image : nil;
	}

	bool openClient()
	{
		CGLContextObj cglContext= CGLGetCurrentContext();
		if (cglContext == nullptr)
			return false;

		if (!m_bIsGlLoaded)
		{
			std::string error;
			if (!SyphonGlSupport::ensureGlLoaded(error))
			{
				m_logger.log(SharedTextureLogLevel::error, "SyphonTextureReceiver: " + error);
				return false;
			}
			m_bIsGlLoaded= true;
		}

		// A server's name is not its identity, and a sender that was restarted can leave its
		// old server listed beside the new one for a moment. The last listed is taken.
		NSArray<NSDictionary*>* servers= [[SyphonServerDirectory sharedDirectory]
			serversMatchingName:@(m_senderName.c_str())
						appName:nil];
		NSDictionary* serverDescription= servers.lastObject;
		if (serverDescription == nil)
			return false;

		m_client= [[SyphonOpenGLClient alloc] initWithServerDescription:serverDescription
																 context:cglContext
																 options:nil
														 newFrameHandler:nil];
		if (m_client == nil)
			return false;

		m_logger.log(SharedTextureLogLevel::info, "SyphonTextureReceiver: linked to the server " + m_senderName);
		return true;
	}

	void closeClient()
	{
		if (m_client != nil)
		{
			[m_client stop];
			m_client= nil;
		}
		m_frameWidth= 0;
		m_frameHeight= 0;
	}

	const std::string m_senderName;
	SharedTextureLogger m_logger;

	SyphonOpenGLClient* m_client= nil;
	bool m_bIsGlLoaded= false;

	uint32_t m_frameWidth= 0;
	uint32_t m_frameHeight= 0;

	// The read framebuffer a frame's rectangle texture is attached to for the copy, and the
	// draw framebuffer the caller's texture is
	GLuint m_sourceFramebuffer= 0;
	GLuint m_targetFramebuffer= 0;
};

ISharedTextureReceiverPtr createSharedTextureReceiver(const std::string& senderName,
													  SharedColorBufferType /*bufferType*/,
													  SharedTextureLogCallback logCallback)
{
	return std::make_shared<SyphonTextureReceiver>(senderName, logCallback);
}
