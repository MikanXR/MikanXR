// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "MkGL.h"

#include <string>

namespace SyphonGlSupport
{
// The OpenGL entry points come from a loader shared with the rest of the process. A host that draws
// through its own loader has not filled it, so the transport does.
bool ensureGlLoaded(std::string& outError);
} // namespace SyphonGlSupport

/// The transport copies inside its host's context, so everything it changes is put back
class SyphonGlCopyStateGuard
{
public:
	SyphonGlCopyStateGuard();
	~SyphonGlCopyStateGuard();

	SyphonGlCopyStateGuard(const SyphonGlCopyStateGuard&)= delete;
	SyphonGlCopyStateGuard& operator=(const SyphonGlCopyStateGuard&)= delete;

private:
	GLint m_readFramebuffer= 0;
	GLint m_drawFramebuffer= 0;
	GLint m_texture2d= 0;
	bool m_bScissorTest= false;
	bool m_bFramebufferSrgb= false;
};
