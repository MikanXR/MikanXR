// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "MkGL.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>

#include <stdint.h>
#include <string>
#include <vector>

/// A DMA-BUF made a texture of the current context, attached to a framebuffer of its own
struct PipeWireDmaBufTexture
{
	EGLImage image= EGL_NO_IMAGE;
	GLuint texture= 0;
	GLuint framebuffer= 0;
};

struct PipeWireDmaBufLayout
{
	uint32_t drmFourcc= 0;
	uint32_t width= 0;
	uint32_t height= 0;
	int fd= -1;
	uint32_t stride= 0;
	uint32_t offset= 0;
	uint64_t modifier= 0;
	// False for a buffer negotiated with no modifier, whose layout the driver implies
	bool bHasModifier= true;
};

namespace PipeWireGlSupport
{
// The OpenGL entry points come from a loader shared with the rest of the process. A host
// that draws through its own loader has not filled it, so the transport does.
bool ensureGlLoaded(std::string& outError);

// The modifiers a buffer of the format can have and still be a GL_TEXTURE_2D of this
// display, which is what a framebuffer attachment has to be
std::vector<uint64_t> queryTexture2dModifiers(EGLDisplay display, uint32_t drmFourcc);

// Makes the buffer a texture and attaches it to a new framebuffer. Changes the texture and
// framebuffer bindings, which the caller's state guard restores.
bool importDmaBufTexture(EGLDisplay display, const PipeWireDmaBufLayout& layout, PipeWireDmaBufTexture& outTexture,
						 std::string& outError);
void releaseDmaBufTexture(EGLDisplay display, PipeWireDmaBufTexture& texture);
} // namespace PipeWireGlSupport

/// The transport copies inside its host's context, so everything it changes is put back
class PipeWireGlCopyStateGuard
{
public:
	PipeWireGlCopyStateGuard();
	~PipeWireGlCopyStateGuard();

	PipeWireGlCopyStateGuard(const PipeWireGlCopyStateGuard&)= delete;
	PipeWireGlCopyStateGuard& operator=(const PipeWireGlCopyStateGuard&)= delete;

private:
	GLint m_readFramebuffer= 0;
	GLint m_drawFramebuffer= 0;
	GLint m_texture2d= 0;
	GLint m_pixelPackBuffer= 0;
	GLint m_pixelUnpackBuffer= 0;
	GLint m_packAlignment= 4;
	GLint m_packRowLength= 0;
	GLint m_unpackAlignment= 4;
	GLint m_unpackRowLength= 0;
	bool m_bScissorTest= false;
	bool m_bFramebufferSrgb= false;
};
