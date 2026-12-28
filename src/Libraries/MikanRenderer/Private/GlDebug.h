// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "GlCommon.h"

// The KHR_debug calls, each of which does nothing on a context without the extension.
// The extension is core from OpenGL 4.3, and the renderer also runs on 4.1 contexts.
// A loader leaves an entry point null when the context does not have it, which is the
// test used here.

inline bool mkGlHasDebugOutput() { return glDebugMessageCallback != nullptr; }

inline void mkGlObjectLabel(GLenum identifier, GLuint name, const char* label)
{
	if (glObjectLabel != nullptr)
	{
		glObjectLabel(identifier, name, -1, label);
	}
}

inline void mkGlPushDebugGroup(const char* message)
{
	if (glPushDebugGroup != nullptr)
	{
		glPushDebugGroup(GL_DEBUG_SOURCE_APPLICATION, 0, -1, message);
	}
}

inline void mkGlPopDebugGroup()
{
	if (glPopDebugGroup != nullptr)
	{
		glPopDebugGroup();
	}
}
