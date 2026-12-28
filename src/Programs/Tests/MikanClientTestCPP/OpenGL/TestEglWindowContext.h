// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include <string>

struct SDL_Window;

/// An OpenGL context made through EGL on the X11 window SDL made. A context SDL makes on
/// X11 is a GLX one, which has no route to a DMA-BUF, so this is the context a client that
/// wants its frames shared without a copy has to have.
class TestEglWindowContext
{
public:
	/// Makes a GL 4.1 core context on the window and makes it current
	bool create(SDL_Window* window, std::string& outError);
	void swapBuffers();
	void destroy();

	void* getContext() const { return m_context; }

	static void* resolveSymbol(const char* symbolName);

private:
	void* m_display= nullptr;
	void* m_surface= nullptr;
	void* m_context= nullptr;
};
