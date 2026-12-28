// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#include "IMkFrameBuffer.h"
#include "GlCommon.h"
#include "GlDebug.h"
#include "IMkState.h"
#include "MkStateStack.h"
#include "MkStateModifiers.h"
#include "IMkTexture.h"
#include "Logger.h"
#include "MkError.h"

#include <assert.h>
#include <cmath>

namespace GlFrameBufferUtils
{
// The sized internal format used to allocate the texture storage
GLenum getGlColorTextureFormat(IMkFrameBuffer::eColorFormat colorFormat)
{
	switch (colorFormat)
	{
	case IMkFrameBuffer::eColorFormat::RGB:
		return GL_RGB;
	case IMkFrameBuffer::eColorFormat::RGBA:
		return GL_RGBA;
	case IMkFrameBuffer::eColorFormat::RGB16:
		return GL_RGB16;
	case IMkFrameBuffer::eColorFormat::RGBA16:
		return GL_RGBA16;
	case IMkFrameBuffer::eColorFormat::RGBA16F:
		return GL_RGBA16F;
	case IMkFrameBuffer::eColorFormat::R8:
		return GL_R8;
	default:
		return GL_RGB;
	}
}

// The base (unsized) format used when transferring pixel data to/from the texture
GLenum getGlColorBufferFormat(IMkFrameBuffer::eColorFormat colorFormat)
{
	switch (colorFormat)
	{
	case IMkFrameBuffer::eColorFormat::RGB:
	case IMkFrameBuffer::eColorFormat::RGB16:
		return GL_RGB;
	case IMkFrameBuffer::eColorFormat::RGBA:
	case IMkFrameBuffer::eColorFormat::RGBA16:
	case IMkFrameBuffer::eColorFormat::RGBA16F:
		return GL_RGBA;
	case IMkFrameBuffer::eColorFormat::R8:
		return GL_RED;
	default:
		return GL_RGB;
	}
}
} // namespace GlFrameBufferUtils

class GlFrameBuffer : public IMkFrameBuffer
{
public:
	GlFrameBuffer()= default;
	GlFrameBuffer(const std::string& name)
		: m_name(name)
	{
		m_clearColor= glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
	}

	virtual ~GlFrameBuffer() { GlFrameBuffer::disposeResources(); }

	virtual bool isValid() const override { return m_bIsValid; }

	virtual bool createResources() override
	{
		disposeResources();

		switch (m_frameBufferType)
		{
		case IMkFrameBuffer::eFrameBufferType::COLOR:
			m_bIsValid= createColorFrameBuffer();
			break;
		case IMkFrameBuffer::eFrameBufferType::DEPTH:
			m_bIsValid= createDepthFrameBuffer();
			break;
		case IMkFrameBuffer::eFrameBufferType::COLOR_AND_DEPTH:
			m_bIsValid= createColorAndDepthFrameBuffer();
			break;
		case IMkFrameBuffer::eFrameBufferType::DEPTH_STENCIL:
			m_bIsValid= createDepthStencilFrameBuffer();
			break;
		}

		return m_bIsValid;
	}

	bool createDepthStencilFrameBuffer()
	{
		GLint prevFrameBufferID= 0;
		glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFrameBufferID);

		glGenFramebuffers(1, &m_glFrameBufferId);
		glBindFramebuffer(GL_FRAMEBUFFER, m_glFrameBufferId);
		if (!m_name.empty())
		{
			mkGlObjectLabel(GL_FRAMEBUFFER, m_glFrameBufferId, m_name.c_str());
		}

		// No color attachment: with the draw and read buffers off, a depth only frame buffer is complete
		glDrawBuffer(GL_NONE);
		glReadBuffer(GL_NONE);

		// The format of the COLOR type's depth render buffer, which a depth blit needs on both sides
		if (!m_depthTexture)
		{
			m_depthTexture= CreateMkTexture();
			m_depthTexture->setSize(m_width, m_height);
			m_depthTexture->setTextureFormat(GL_DEPTH24_STENCIL8);
			m_depthTexture->setBufferFormat(GL_DEPTH_STENCIL);
			m_depthTexture->setGenerateMipMap(false);
			m_depthTexture->setPixelBufferObjectMode(IMkTexture::PixelBufferObjectMode::NoPBO);
			m_depthTexture->createTexture();
		}
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D,
							   m_depthTexture->getGlTextureId(), 0);

		const bool bSuccess= glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
		if (!bSuccess)
		{
			MIKAN_LOG_ERROR("createFrameBuffer") << "Framebuffer is not complete!";
		}

		glBindFramebuffer(GL_FRAMEBUFFER, prevFrameBufferID);

		return bSuccess;
	}

	bool createColorFrameBuffer()
	{
		// Cache the current frame buffer id
		GLint prevFrameBufferID= 0;
		glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFrameBufferID);

		// Create new frame buffer
		glGenFramebuffers(1, &m_glFrameBufferId);
		glBindFramebuffer(GL_FRAMEBUFFER, m_glFrameBufferId);
		if (!m_name.empty())
		{
			mkGlObjectLabel(GL_FRAMEBUFFER, m_glFrameBufferId, m_name.c_str());
		}

		// Create a color attachment texture with a double buffered pixel-buffer-object for reading
		if (!m_colorTexture)
		{
			const GLenum glTextureFormat= GlFrameBufferUtils::getGlColorTextureFormat(m_colorFormat);
			const GLenum glBufferFormat= GlFrameBufferUtils::getGlColorBufferFormat(m_colorFormat);

			assert(!m_bIsExternalTexture);
			m_colorTexture= CreateMkTexture();
			m_colorTexture->setSize(m_width, m_height);
			// setTextureFormat() also derives the buffer format & pixel type, so set it first
			// and then override the buffer format for sized internal formats (e.g. GL_RGB16).
			m_colorTexture->setTextureFormat(glTextureFormat);
			m_colorTexture->setBufferFormat(glBufferFormat);
			m_colorTexture->setGenerateMipMap(false);
			m_colorTexture->setPixelBufferObjectMode(IMkTexture::PixelBufferObjectMode::DoublePBORead);
			m_colorTexture->createTexture();
		}
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_colorTexture->getGlTextureId(),
							   0);

		// Create depth render buffer attachment for the depth (don't need to read back the depth buffer)
		glGenRenderbuffers(1, &m_glRenderBufferID);
		glBindRenderbuffer(GL_RENDERBUFFER, m_glRenderBufferID);
		if (!m_name.empty())
		{
			mkGlObjectLabel(GL_RENDERBUFFER, m_glRenderBufferID, m_name.c_str());
		}
		glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, m_width, m_height);
		glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, m_glRenderBufferID);
		glBindRenderbuffer(GL_RENDERBUFFER, 0);

		bool bSuccess= glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
		if (!bSuccess)
		{
			MIKAN_LOG_ERROR("createFrameBuffer") << "Framebuffer is not complete!";
		}

		glBindFramebuffer(GL_FRAMEBUFFER, prevFrameBufferID);

		return bSuccess;
	}

	bool createDepthFrameBuffer()
	{
		// Cache the current frame buffer id
		GLint prevFrameBufferID= 0;
		glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFrameBufferID);

		// Create new frame buffer
		glGenFramebuffers(1, &m_glFrameBufferId);
		glBindFramebuffer(GL_FRAMEBUFFER, m_glFrameBufferId);
		if (!m_name.empty())
		{
			mkGlObjectLabel(GL_FRAMEBUFFER, m_glFrameBufferId, m_name.c_str());
		}

		// No color attachment: with the draw and read buffers off, a depth only frame buffer is complete
		glDrawBuffer(GL_NONE);
		glReadBuffer(GL_NONE);

		// Create a depth attachment texture with a double buffered pixel-buffer-object for reading
		if (!m_depthTexture)
		{
			assert(!m_bIsExternalTexture);
			m_depthTexture= CreateMkTexture();
			m_depthTexture->setSize(m_width, m_height);
			m_depthTexture->setTextureFormat(GL_DEPTH_COMPONENT32F);
			m_depthTexture->setBufferFormat(GL_DEPTH_COMPONENT);
			m_depthTexture->setGenerateMipMap(false);
			// Assumption: Depth textures are not read back to the CPU, so no PBO is needed
			m_depthTexture->setPixelBufferObjectMode(IMkTexture::PixelBufferObjectMode::NoPBO);
			m_depthTexture->createTexture();
		}
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, m_depthTexture->getGlTextureId(), 0);

		m_bIsValid= glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
		if (!m_bIsValid)
		{
			MIKAN_LOG_ERROR("createFrameBuffer") << "Framebuffer is not complete!";
		}

		glBindFramebuffer(GL_FRAMEBUFFER, prevFrameBufferID);

		return m_bIsValid;
	}

	bool createColorAndDepthFrameBuffer()
	{
		// Cache the current frame buffer id
		GLint prevFrameBufferID= 0;
		glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFrameBufferID);

		// Create new frame buffer
		glGenFramebuffers(1, &m_glFrameBufferId);
		glBindFramebuffer(GL_FRAMEBUFFER, m_glFrameBufferId);
		if (!m_name.empty())
		{
			mkGlObjectLabel(GL_FRAMEBUFFER, m_glFrameBufferId, m_name.c_str());
		}

		// Create a color attachment texture with a double buffered pixel-buffer-object for reading
		if (!m_colorTexture)
		{
			const GLenum glTextureFormat= GlFrameBufferUtils::getGlColorTextureFormat(m_colorFormat);
			const GLenum glBufferFormat= GlFrameBufferUtils::getGlColorBufferFormat(m_colorFormat);

			assert(!m_bIsExternalTexture);
			m_colorTexture= CreateMkTexture();
			m_colorTexture->setSize(m_width, m_height);
			// setTextureFormat() also derives the buffer format & pixel type, so set it first
			// and then override the buffer format for sized internal formats (e.g. GL_RGB16).
			m_colorTexture->setTextureFormat(glTextureFormat);
			m_colorTexture->setBufferFormat(glBufferFormat);
			m_colorTexture->setGenerateMipMap(false);
			m_colorTexture->setPixelBufferObjectMode(IMkTexture::PixelBufferObjectMode::DoublePBORead);
			m_colorTexture->createTexture();
		}
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_colorTexture->getGlTextureId(),
							   0);

		// Create a depth attachment texture with a double buffered pixel-buffer-object for reading
		if (!m_depthTexture)
		{
			m_depthTexture= CreateMkTexture();
			m_depthTexture->setSize(m_width, m_height);
			m_depthTexture->setTextureFormat(GL_DEPTH_COMPONENT32F);
			m_depthTexture->setBufferFormat(GL_DEPTH_COMPONENT);
			m_depthTexture->setGenerateMipMap(false);
			// Assumption: Depth textures are not read back to the CPU, so no PBO is needed
			m_depthTexture->setPixelBufferObjectMode(IMkTexture::PixelBufferObjectMode::NoPBO);
			m_depthTexture->createTexture();
		}
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, m_depthTexture->getGlTextureId(), 0);

		bool bSuccess= glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
		if (!bSuccess)
		{
			MIKAN_LOG_ERROR("createFrameBuffer") << "Framebuffer is not complete!";
		}

		glBindFramebuffer(GL_FRAMEBUFFER, prevFrameBufferID);

		return bSuccess;
	}

	virtual void disposeResources() override
	{
		if (m_glRenderBufferID != -1)
		{
			glDeleteRenderbuffers(1, &m_glRenderBufferID);
			m_glRenderBufferID= -1;
		}

		if (!m_bIsExternalTexture)
		{
			m_colorTexture= nullptr;
		}

		m_depthTexture= nullptr;

		if (m_glFrameBufferId != -1)
		{
			glDeleteFramebuffers(1, &m_glFrameBufferId);
			m_glFrameBufferId= -1;
		}

		m_bIsValid= false;
	}

	virtual void setName(const std::string& name) override { m_name= name; }

	virtual void setFrameBufferType(IMkFrameBuffer::eFrameBufferType frameBufferType) override
	{
		if (m_frameBufferType != frameBufferType)
		{
			m_frameBufferType= frameBufferType;
			m_bIsValid= false;
		}
	}

	virtual void setSize(int width, int height) override
	{
		if (m_width != width || m_height != height)
		{
			m_width= width;
			m_height= height;
			m_bIsValid= false;
		}
	}

	virtual void setColorFormat(IMkFrameBuffer::eColorFormat colorFormat) override
	{
		if (m_colorFormat != colorFormat)
		{
			m_colorFormat= colorFormat;
			m_bIsValid= false;
		}
	}

	virtual void setClearColor(const glm::vec4& clearColor) override { m_clearColor= clearColor; }

	virtual void attachColorTexture(IMkTexturePtr texture) override
	{
		m_colorTexture= texture;
		m_bIsExternalTexture= true;

		// If the FBO already exists, do a cheap re-attach rather than a full re-create
		if (m_glFrameBufferId != -1 && texture)
		{
			GLint prevFrameBufferID= 0;
			glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFrameBufferID);
			glBindFramebuffer(GL_FRAMEBUFFER, m_glFrameBufferId);
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture->getGlTextureId(), 0);
			glBindFramebuffer(GL_FRAMEBUFFER, prevFrameBufferID);
		}
	}

	virtual bool copyDepthFromBoundFrameBuffer(int srcX, int srcY, float windowPixelScale) override
	{
		if (m_glFrameBufferId == -1)
			return false;

		// GL errors are sticky, so log and clear any left by earlier calls. The check after
		// the blit then reports the blit's own error rather than a stale one.
		checkHasAnyMkError("GlFrameBuffer::copyDepthFromBoundFrameBuffer() pre-existing", __FILE__, __LINE__);

		GLint prevReadFrameBufferID= 0;
		GLint prevDrawFrameBufferID= 0;
		glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prevReadFrameBufferID);
		glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prevDrawFrameBufferID);

		glBindFramebuffer(GL_READ_FRAMEBUFFER, prevDrawFrameBufferID);
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_glFrameBufferId);
		// A frame buffer object's units are its pixels. A back buffer's are window units.
		const float srcScale= (prevDrawFrameBufferID == 0) ? windowPixelScale : 1.f;
		const GLint srcX0= (GLint)std::lround((float)srcX * srcScale);
		const GLint srcY0= (GLint)std::lround((float)srcY * srcScale);
		const GLint srcX1= (GLint)std::lround((float)(srcX + m_width) * srcScale);
		const GLint srcY1= (GLint)std::lround((float)(srcY + m_height) * srcScale);
		glBlitFramebuffer(srcX0, srcY0, srcX1, srcY1, 0, 0, m_width, m_height, GL_DEPTH_BUFFER_BIT, GL_NEAREST);
		const bool bSuccess= !checkHasAnyMkError("GlFrameBuffer::copyDepthFromBoundFrameBuffer()", __FILE__, __LINE__);

		glBindFramebuffer(GL_READ_FRAMEBUFFER, prevReadFrameBufferID);
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, prevDrawFrameBufferID);

		return bSuccess;
	}

	virtual std::string getName() const override { return m_name; }

	virtual uint32_t getMkFrameBufferId() const override { return m_glFrameBufferId; }

	virtual int getWidth() const override { return m_width; }

	virtual int getHeight() const override { return m_height; }

	virtual IMkFrameBuffer::eColorFormat getColorFormat() const override { return m_colorFormat; }

	virtual IMkTexturePtr getColorTexture() const override { return m_colorTexture; }

	virtual IMkTexturePtr getDepthTexture() const override { return m_depthTexture; }

	virtual void bindObject(IMkState* mkState) override
	{
		if (!m_bIsBound && m_glFrameBufferId != -1)
		{
			// Change the viewport to match the frame buffer texture
			mkStateSetViewport(mkState, 0, 0, m_width, m_height);

			// Cache the last frame buffer binding
			glGetIntegerv(GL_FRAMEBUFFER_BINDING, &m_lastGlFrameBufferId);

			// Bind to framebuffer and draw scene as we normally would to color texture
			glBindFramebuffer(GL_FRAMEBUFFER, m_glFrameBufferId);

			switch (m_frameBufferType)
			{
			case IMkFrameBuffer::eFrameBufferType::COLOR:
			{
				mkStateSetDrawBuffer(mkState, eMkFrameBuffer::COLOR_ATTACHMENT0);
				mkStateSetReadBuffer(mkState, eMkFrameBuffer::COLOR_ATTACHMENT0);
				mkStateSetClearColor(mkState, m_clearColor);
				glClear(GL_COLOR_BUFFER_BIT);
			}
			break;
			case IMkFrameBuffer::eFrameBufferType::DEPTH:
			{
				// Since we only care about depth, tell OpenGL we're not going to render any color data
				mkStateSetDrawBuffer(mkState, eMkFrameBuffer::NONE);
				mkStateSetReadBuffer(mkState, eMkFrameBuffer::NONE);
				glClear(GL_DEPTH_BUFFER_BIT);
				mkState->enableFlag(eMkStateFlagType::depthTest);
			}
			break;
			case IMkFrameBuffer::eFrameBufferType::DEPTH_STENCIL:
			{
				mkStateSetDrawBuffer(mkState, eMkFrameBuffer::NONE);
				mkStateSetReadBuffer(mkState, eMkFrameBuffer::NONE);
				glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
				mkState->enableFlag(eMkStateFlagType::depthTest);
			}
			break;
			case IMkFrameBuffer::eFrameBufferType::COLOR_AND_DEPTH:
			{
				mkStateSetDrawBuffer(mkState, eMkFrameBuffer::COLOR_ATTACHMENT0);
				mkStateSetReadBuffer(mkState, eMkFrameBuffer::COLOR_ATTACHMENT0);
				mkStateSetClearColor(mkState, m_clearColor);
				glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
				mkState->enableFlag(eMkStateFlagType::depthTest);
			}
			break;
			default:
				break;
			}

			m_bIsBound= true;
		}
	}

	virtual void unbindObject() override
	{
		if (m_bIsBound)
		{
			// Unbind the layer frame buffer
			glBindFramebuffer(GL_FRAMEBUFFER, m_lastGlFrameBufferId);

			m_bIsBound= false;
		}
	}

	virtual bool getIsBound() const override { return m_bIsBound; }

private:
	std::string m_name;
	IMkFrameBuffer::eFrameBufferType m_frameBufferType= IMkFrameBuffer::eFrameBufferType::COLOR;
	IMkFrameBuffer::eColorFormat m_colorFormat= IMkFrameBuffer::eColorFormat::RGB;
	glm::vec4 m_clearColor= glm::vec4(0.f, 0.f, 0.f, 1.f);

	int m_width= 800;
	int m_height= 600;

	IMkTexturePtr m_colorTexture;
	bool m_bIsExternalTexture= false;
	IMkTexturePtr m_depthTexture;
	GLuint m_glRenderBufferID= -1;

	// Cached GLState
	GLuint m_glFrameBufferId= -1;
	GLint m_lastGlFrameBufferId= 0;

	bool m_bIsBound= false;
	bool m_bIsValid= false;
};

IMkFrameBufferPtr createMkFrameBuffer() { return std::make_shared<GlFrameBuffer>(); }

IMkFrameBufferPtr createMkFrameBuffer(const std::string& name) { return std::make_shared<GlFrameBuffer>(name); }