// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

// The one place the OpenGL API comes from. Every source that calls OpenGL includes this
// header and none includes a loader's header directly, so which loader a platform uses
// is decided here.

#if defined(__linux__) || defined(__APPLE__)
#include <glad/gl.h>
#else
#include <GL/glew.h>
#endif

#include <string>

// Resolves an OpenGL entry point by name against the context that is current. The window
// layer supplies it, since it is the layer that knows how the context was made.
using MkGlSymbolResolver= void* (*)(const char* symbolName);

// Loads the OpenGL entry points for the context that is current on the calling thread.
// Called once per process that makes OpenGL calls, after its first context is current.
#if defined(__linux__) || defined(__APPLE__)
inline bool mkLoadGL(MkGlSymbolResolver resolveSymbol, std::string& outError)
{
	if (resolveSymbol == nullptr)
	{
		outError= "No OpenGL symbol resolver was supplied";
		return false;
	}

	const auto resolve= [](void* userData, const char* symbolName) -> GLADapiproc
	{ return (GLADapiproc)((MkGlSymbolResolver)userData)(symbolName); };
	if (gladLoadGLUserPtr(resolve, (void*)resolveSymbol) == 0)
	{
		outError= "glad found no OpenGL entry points on the current context";
		return false;
	}

	return true;
}
#else
inline bool mkLoadGL(MkGlSymbolResolver resolveSymbol, std::string& outError)
{
	// GLEW finds the entry points through the platform's own lookup
	(void)resolveSymbol;

	glewExperimental= GL_TRUE; // Please expose OpenGL 3.x+ interfaces
	const GLenum result= glewInit();
	if (result != GLEW_OK)
	{
		outError= (const char*)glewGetErrorString(result);
		return false;
	}

	return true;
}
#endif
