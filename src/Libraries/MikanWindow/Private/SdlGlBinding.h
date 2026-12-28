// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "IMkGraphicsContext.h"
#include "SdlFwd.h"

#include <cstdint>
#include <memory>
#include <string>

// How the windows get their OpenGL context. The window classes ask for a context, make
// it current, and swap through this, and call no context API themselves, so a platform
// whose contexts SDL cannot make supplies another implementation of it.
class ISdlGlBinding
{
public:
	virtual ~ISdlGlBinding()= default;

	// Called once, after SDL is initialized and before any window exists. Hands back
	// the #version line that matches the contexts this binding makes.
	virtual bool startup(std::string& outGlslVersion)= 0;
	virtual void shutdown()= 0;

	// The SDL window flags a window needs at creation to be rendered to through a context
	virtual uint32_t getWindowFlags() const= 0;
	// False when SDL can make a context for a window it creates on its own behalf. True
	// when only this binding can, so such a window is bound through makeCurrent with
	// the context that is current.
	virtual bool bindsForeignWindows() const= 0;

	// The next context made shares its objects with the one that is current
	virtual void shareNextContextWithCurrent()= 0;
	virtual void* createContext(SDL_Window* window)= 0;
	virtual void destroyContext(void* context)= 0;

	virtual void* getCurrentContext() const= 0;
	virtual SDL_Window* getCurrentWindow() const= 0;
	virtual bool makeCurrent(SDL_Window* window, void* context)= 0;
	virtual void setSwapInterval(int interval)= 0;
	virtual void swapWindow(SDL_Window* window)= 0;
	virtual void getDrawableSize(SDL_Window* window, int& outWidth, int& outHeight) const= 0;

	// Called before a window is destroyed, to release what the binding holds for it
	virtual void onWindowDestroyed(SDL_Window* window)= 0;

	virtual MkNativeSymbolResolver getSymbolResolver() const= 0;
	// Why the last call that reported failure failed
	virtual const char* getLastError() const= 0;
};
using SdlGlBindingPtr= std::unique_ptr<ISdlGlBinding>;

SdlGlBindingPtr createSdlGlBinding();
