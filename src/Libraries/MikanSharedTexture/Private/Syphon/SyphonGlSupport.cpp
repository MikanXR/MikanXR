// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "SyphonGlSupport.h"

#include <dlfcn.h>

namespace
{
// Every entry point of the system's OpenGL is an exported symbol of its framework
void* resolveGlSymbol(const char* symbolName) { return dlsym(RTLD_DEFAULT, symbolName); }
} // namespace

namespace SyphonGlSupport
{
bool ensureGlLoaded(std::string& outError)
{
	if (glad_glGenTextures != nullptr)
		return true;

	return mkLoadGL(resolveGlSymbol, outError);
}
} // namespace SyphonGlSupport

// -- SyphonGlCopyStateGuard -----
SyphonGlCopyStateGuard::SyphonGlCopyStateGuard()
{
	glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &m_readFramebuffer);
	glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &m_drawFramebuffer);
	glGetIntegerv(GL_TEXTURE_BINDING_2D, &m_texture2d);
	m_bScissorTest= glIsEnabled(GL_SCISSOR_TEST) == GL_TRUE;
	m_bFramebufferSrgb= glIsEnabled(GL_FRAMEBUFFER_SRGB) == GL_TRUE;

	// A blit is clipped by the scissor box, and converts between an sRGB and a linear
	// attachment when sRGB writes are on. A surface carries the texels as they are.
	glDisable(GL_SCISSOR_TEST);
	glDisable(GL_FRAMEBUFFER_SRGB);
}

SyphonGlCopyStateGuard::~SyphonGlCopyStateGuard()
{
	glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)m_readFramebuffer);
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)m_drawFramebuffer);
	glBindTexture(GL_TEXTURE_2D, (GLuint)m_texture2d);
	if (m_bScissorTest)
		glEnable(GL_SCISSOR_TEST);
	if (m_bFramebufferSrgb)
		glEnable(GL_FRAMEBUFFER_SRGB);
}
