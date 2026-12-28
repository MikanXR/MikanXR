// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "SdlGlBinding.h"

#if defined(_WIN32)
#include <SDL.h>
#else
#include <SDL2/SDL.h>
#endif

#include "SdlCommon.h"

// Contexts made by SDL itself, through whichever of WGL, GLX, or CGL it uses on the platform
class SdlOwnedGlBinding : public ISdlGlBinding
{
public:
	virtual bool startup(std::string& outGlslVersion) override
	{
		// Decide GL+GLSL versions
#if defined(IMGUI_IMPL_OPENGL_ES2)
		// GL ES 2.0 + GLSL 100
		outGlslVersion= "#version 100";
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#elif defined(__APPLE__)
		// GL 4.1 Core + GLSL 410, the newest macOS provides
		outGlslVersion= "#version 410";
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG); // Always required on Mac
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#else
		// GL 3.0 + GLSL 130
		outGlslVersion= "#version 130";
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif

		SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
		SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
		SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);

		return true;
	}

	virtual void shutdown() override {}

	virtual uint32_t getWindowFlags() const override { return SDL_WINDOW_OPENGL; }
	virtual bool bindsForeignWindows() const override { return false; }

	virtual void shareNextContextWithCurrent() override { SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 1); }

	virtual void* createContext(SDL_Window* window) override { return SDL_GL_CreateContext(window); }
	virtual void destroyContext(void* context) override { SDL_GL_DeleteContext(context); }

	virtual void* getCurrentContext() const override { return SDL_GL_GetCurrentContext(); }
	virtual SDL_Window* getCurrentWindow() const override { return SDL_GL_GetCurrentWindow(); }

	virtual bool makeCurrent(SDL_Window* window, void* context) override
	{
		return SDL_GL_MakeCurrent(window, context) == 0;
	}

	virtual void setSwapInterval(int interval) override { SDL_GL_SetSwapInterval(interval); }
	virtual void swapWindow(SDL_Window* window) override { SDL_GL_SwapWindow(window); }

	virtual void getDrawableSize(SDL_Window* window, int& outWidth, int& outHeight) const override
	{
		SDL_GL_GetDrawableSize(window, &outWidth, &outHeight);
	}

	virtual void onWindowDestroyed(SDL_Window* window) override { (void)window; }

	virtual MkNativeSymbolResolver getSymbolResolver() const override { return &SDL_GL_GetProcAddress; }
	virtual const char* getLastError() const override { return SDL_GetError(); }
};

SdlGlBindingPtr createSdlGlBinding() { return std::make_unique<SdlOwnedGlBinding>(); }
