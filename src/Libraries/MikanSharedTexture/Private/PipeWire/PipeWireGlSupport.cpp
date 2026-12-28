// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "PipeWireGlSupport.h"

#include <dlfcn.h>

#include <sstream>

namespace
{
using GlEglImageTargetTexture2DFn= void (*)(GLenum target, void* image);

void* resolveEglSymbol(const char* symbolName) { return (void*)eglGetProcAddress(symbolName); }

void* resolveGlxSymbol(const char* symbolName)
{
	using GlxGetProcAddressFn= void* (*)(const GLubyte*);
	static GlxGetProcAddressFn s_getProcAddress= nullptr;
	if (s_getProcAddress == nullptr)
	{
		void* glLibrary= dlopen("libGL.so.1", RTLD_LAZY | RTLD_GLOBAL);
		if (glLibrary != nullptr)
		{
			s_getProcAddress= (GlxGetProcAddressFn)dlsym(glLibrary, "glXGetProcAddressARB");
		}
	}

	return s_getProcAddress != nullptr ? s_getProcAddress((const GLubyte*)symbolName) : nullptr;
}
} // namespace

namespace PipeWireGlSupport
{
bool ensureGlLoaded(std::string& outError)
{
	if (glad_glGenTextures != nullptr)
		return true;

	const bool bIsEglContext= eglGetCurrentContext() != EGL_NO_CONTEXT;
	return mkLoadGL(bIsEglContext ? resolveEglSymbol : resolveGlxSymbol, outError);
}

std::vector<uint64_t> queryTexture2dModifiers(EGLDisplay display, uint32_t drmFourcc)
{
	std::vector<uint64_t> modifiers;

	const auto queryModifiers= (PFNEGLQUERYDMABUFMODIFIERSEXTPROC)eglGetProcAddress("eglQueryDmaBufModifiersEXT");
	if (display == EGL_NO_DISPLAY || queryModifiers == nullptr)
		return modifiers;

	EGLint modifierCount= 0;
	if (!queryModifiers(display, (EGLint)drmFourcc, 0, nullptr, nullptr, &modifierCount) || modifierCount <= 0)
	{
		eglGetError();
		return modifiers;
	}

	std::vector<EGLuint64KHR> listedModifiers(modifierCount);
	std::vector<EGLBoolean> externalOnly(modifierCount);
	queryModifiers(display, (EGLint)drmFourcc, modifierCount, listedModifiers.data(), externalOnly.data(),
				   &modifierCount);
	for (EGLint index= 0; index < modifierCount; ++index)
	{
		// An external-only buffer binds to no target this GL version can sample or attach
		if (!externalOnly[index])
		{
			modifiers.push_back((uint64_t)listedModifiers[index]);
		}
	}

	return modifiers;
}

bool importDmaBufTexture(EGLDisplay display, const PipeWireDmaBufLayout& layout, PipeWireDmaBufTexture& outTexture,
						 std::string& outError)
{
	static const auto s_imageTargetTexture2D=
		(GlEglImageTargetTexture2DFn)eglGetProcAddress("glEGLImageTargetTexture2DOES");
	if (s_imageTargetTexture2D == nullptr)
	{
		outError= "the OpenGL context cannot make a texture from an EGL image";
		return false;
	}

	std::vector<EGLAttrib> attributes= {EGL_WIDTH,
										(EGLAttrib)layout.width,
										EGL_HEIGHT,
										(EGLAttrib)layout.height,
										EGL_LINUX_DRM_FOURCC_EXT,
										(EGLAttrib)layout.drmFourcc,
										EGL_DMA_BUF_PLANE0_FD_EXT,
										(EGLAttrib)layout.fd,
										EGL_DMA_BUF_PLANE0_OFFSET_EXT,
										(EGLAttrib)layout.offset,
										EGL_DMA_BUF_PLANE0_PITCH_EXT,
										(EGLAttrib)layout.stride};
	if (layout.bHasModifier)
	{
		attributes.push_back(EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT);
		attributes.push_back((EGLAttrib)(layout.modifier & 0xffffffffu));
		attributes.push_back(EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT);
		attributes.push_back((EGLAttrib)(layout.modifier >> 32));
	}
	attributes.push_back(EGL_NONE);

	PipeWireDmaBufTexture texture;
	texture.image=
		eglCreateImage(display, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, (EGLClientBuffer) nullptr, attributes.data());
	if (texture.image == EGL_NO_IMAGE)
	{
		std::ostringstream message;
		message << "eglCreateImage failed (0x" << std::hex << eglGetError() << ")";
		outError= message.str();
		return false;
	}

	while (glGetError() != GL_NO_ERROR)
	{
	}

	glGenTextures(1, &texture.texture);
	glBindTexture(GL_TEXTURE_2D, texture.texture);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	s_imageTargetTexture2D(GL_TEXTURE_2D, texture.image);

	glGenFramebuffers(1, &texture.framebuffer);
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, texture.framebuffer);
	glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture.texture, 0);

	if (glGetError() != GL_NO_ERROR || glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
	{
		releaseDmaBufTexture(display, texture);
		outError= "the buffer cannot be a framebuffer attachment";
		return false;
	}

	outTexture= texture;
	return true;
}

void releaseDmaBufTexture(EGLDisplay display, PipeWireDmaBufTexture& texture)
{
	if (texture.framebuffer != 0)
		glDeleteFramebuffers(1, &texture.framebuffer);
	if (texture.texture != 0)
		glDeleteTextures(1, &texture.texture);
	if (texture.image != EGL_NO_IMAGE)
		eglDestroyImage(display, texture.image);

	texture= PipeWireDmaBufTexture();
}
} // namespace PipeWireGlSupport

// -- PipeWireGlCopyStateGuard -----
PipeWireGlCopyStateGuard::PipeWireGlCopyStateGuard()
{
	glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &m_readFramebuffer);
	glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &m_drawFramebuffer);
	glGetIntegerv(GL_TEXTURE_BINDING_2D, &m_texture2d);
	glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &m_pixelPackBuffer);
	glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &m_pixelUnpackBuffer);
	glGetIntegerv(GL_PACK_ALIGNMENT, &m_packAlignment);
	glGetIntegerv(GL_PACK_ROW_LENGTH, &m_packRowLength);
	glGetIntegerv(GL_UNPACK_ALIGNMENT, &m_unpackAlignment);
	glGetIntegerv(GL_UNPACK_ROW_LENGTH, &m_unpackRowLength);
	m_bScissorTest= glIsEnabled(GL_SCISSOR_TEST) == GL_TRUE;
	m_bFramebufferSrgb= glIsEnabled(GL_FRAMEBUFFER_SRGB) == GL_TRUE;

	// A blit is clipped by the scissor box, and converts between an sRGB and a linear
	// attachment when sRGB writes are on. The stream carries the texels as they are.
	glDisable(GL_SCISSOR_TEST);
	glDisable(GL_FRAMEBUFFER_SRGB);
	glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
	glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
	glPixelStorei(GL_PACK_ALIGNMENT, 1);
	glPixelStorei(GL_PACK_ROW_LENGTH, 0);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
}

PipeWireGlCopyStateGuard::~PipeWireGlCopyStateGuard()
{
	glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)m_readFramebuffer);
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)m_drawFramebuffer);
	glBindTexture(GL_TEXTURE_2D, (GLuint)m_texture2d);
	glBindBuffer(GL_PIXEL_PACK_BUFFER, (GLuint)m_pixelPackBuffer);
	glBindBuffer(GL_PIXEL_UNPACK_BUFFER, (GLuint)m_pixelUnpackBuffer);
	glPixelStorei(GL_PACK_ALIGNMENT, m_packAlignment);
	glPixelStorei(GL_PACK_ROW_LENGTH, m_packRowLength);
	glPixelStorei(GL_UNPACK_ALIGNMENT, m_unpackAlignment);
	glPixelStorei(GL_UNPACK_ROW_LENGTH, m_unpackRowLength);
	if (m_bScissorTest)
		glEnable(GL_SCISSOR_TEST);
	if (m_bFramebufferSrgb)
		glEnable(GL_FRAMEBUFFER_SRGB);
}
