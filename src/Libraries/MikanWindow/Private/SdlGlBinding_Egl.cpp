// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "SdlGlBinding.h"

#include <SDL2/SDL.h>
#include <SDL2/SDL_syswm.h>

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <X11/Xlib.h>

#include <map>
#include <vector>

namespace
{
const char* getEglErrorName(EGLint error)
{
	switch (error)
	{
	case EGL_SUCCESS:
		return "EGL_SUCCESS";
	case EGL_NOT_INITIALIZED:
		return "EGL_NOT_INITIALIZED";
	case EGL_BAD_ACCESS:
		return "EGL_BAD_ACCESS";
	case EGL_BAD_ALLOC:
		return "EGL_BAD_ALLOC";
	case EGL_BAD_ATTRIBUTE:
		return "EGL_BAD_ATTRIBUTE";
	case EGL_BAD_CONTEXT:
		return "EGL_BAD_CONTEXT";
	case EGL_BAD_CONFIG:
		return "EGL_BAD_CONFIG";
	case EGL_BAD_CURRENT_SURFACE:
		return "EGL_BAD_CURRENT_SURFACE";
	case EGL_BAD_DISPLAY:
		return "EGL_BAD_DISPLAY";
	case EGL_BAD_SURFACE:
		return "EGL_BAD_SURFACE";
	case EGL_BAD_MATCH:
		return "EGL_BAD_MATCH";
	case EGL_BAD_PARAMETER:
		return "EGL_BAD_PARAMETER";
	case EGL_BAD_NATIVE_PIXMAP:
		return "EGL_BAD_NATIVE_PIXMAP";
	case EGL_BAD_NATIVE_WINDOW:
		return "EGL_BAD_NATIVE_WINDOW";
	case EGL_CONTEXT_LOST:
		return "EGL_CONTEXT_LOST";
	default:
		return "unknown EGL error";
	}
}

void* resolveEglSymbol(const char* symbolName) { return (void*)eglGetProcAddress(symbolName); }
} // namespace

// Contexts made through EGL on the X11 windows SDL creates. SDL makes the windows as
// plain ones and takes no part in OpenGL: this binding owns the EGL display, one config,
// and a window surface per SDL window. A context is not tied to the window it was made
// for, so one context serves every window by being made current on each window's surface.
class EglX11GlBinding : public ISdlGlBinding
{
public:
	virtual bool startup(std::string& outGlslVersion) override
	{
		// The display is opened with the first window, which is where SDL's X11
		// connection becomes reachable
		outGlslVersion= "#version 410";

		return true;
	}

	virtual void shutdown() override
	{
		if (m_display == EGL_NO_DISPLAY)
			return;

		eglMakeCurrent(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
		for (const auto& entry : m_surfaces)
		{
			eglDestroySurface(m_display, entry.second);
		}
		m_surfaces.clear();
		m_currentWindow= nullptr;

		eglTerminate(m_display);
		m_display= EGL_NO_DISPLAY;
	}

	virtual uint32_t getWindowFlags() const override { return 0; }
	virtual bool bindsForeignWindows() const override { return true; }

	virtual void shareNextContextWithCurrent() override { m_bShareNextContext= true; }

	virtual void* createContext(SDL_Window* window) override
	{
		const bool bShare= m_bShareNextContext;
		m_bShareNextContext= false;

		if (!ensureDisplay(window))
			return nullptr;

		const EGLSurface surface= findOrCreateSurface(window);
		if (surface == EGL_NO_SURFACE)
			return nullptr;

		const EGLint contextAttributes[]= {
			EGL_CONTEXT_MAJOR_VERSION,           4,       EGL_CONTEXT_MINOR_VERSION, 1, EGL_CONTEXT_OPENGL_PROFILE_MASK,
			EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE};
		const EGLContext shareContext= bShare ? eglGetCurrentContext() : EGL_NO_CONTEXT;
		const EGLContext context= eglCreateContext(m_display, m_config, shareContext, contextAttributes);
		if (context == EGL_NO_CONTEXT)
		{
			setLastEglError("eglCreateContext");
			return nullptr;
		}

		// A new context is left current on its window, as SDL leaves the ones it makes
		if (!makeCurrent(window, context))
		{
			eglDestroyContext(m_display, context);
			return nullptr;
		}

		return context;
	}

	virtual void destroyContext(void* context) override
	{
		if (m_display == EGL_NO_DISPLAY || context == nullptr)
			return;

		if (eglGetCurrentContext() == (EGLContext)context)
		{
			eglMakeCurrent(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
			m_currentWindow= nullptr;
		}
		eglDestroyContext(m_display, (EGLContext)context);
	}

	virtual void* getCurrentContext() const override
	{
		const EGLContext context= eglGetCurrentContext();

		return context != EGL_NO_CONTEXT ? context : nullptr;
	}

	virtual SDL_Window* getCurrentWindow() const override { return m_currentWindow; }

	virtual bool makeCurrent(SDL_Window* window, void* context) override
	{
		if (window == nullptr || context == nullptr)
		{
			if (m_display != EGL_NO_DISPLAY)
			{
				eglMakeCurrent(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
			}
			m_currentWindow= nullptr;
			return true;
		}

		if (!ensureDisplay(window))
			return false;

		bool bNewSurface= false;
		const EGLSurface surface= findOrCreateSurface(window, &bNewSurface);
		if (surface == EGL_NO_SURFACE)
			return false;

		if (!eglMakeCurrent(m_display, surface, surface, (EGLContext)context))
		{
			setLastEglError("eglMakeCurrent");
			return false;
		}
		m_currentWindow= window;

		// The swap interval belongs to the surface, and is set through whichever
		// surface is current
		if (bNewSurface)
		{
			eglSwapInterval(m_display, m_swapInterval);
		}

		return true;
	}

	virtual void setSwapInterval(int interval) override
	{
		m_swapInterval= interval;
		if (m_display != EGL_NO_DISPLAY && eglGetCurrentContext() != EGL_NO_CONTEXT)
		{
			eglSwapInterval(m_display, interval);
		}
	}

	virtual void swapWindow(SDL_Window* window) override
	{
		const auto it= m_surfaces.find(window);
		if (it == m_surfaces.end())
			return;

		// EGL only swaps the surface that is current
		const EGLContext context= eglGetCurrentContext();
		if (context == EGL_NO_CONTEXT)
			return;

		SDL_Window* previousWindow= m_currentWindow;
		if (previousWindow != window)
		{
			makeCurrent(window, context);
		}

		eglSwapBuffers(m_display, it->second);

		if (previousWindow != window)
		{
			makeCurrent(previousWindow, context);
		}
	}

	virtual void getDrawableSize(SDL_Window* window, int& outWidth, int& outHeight) const override
	{
		// An X11 window's size is already in pixels
		SDL_GetWindowSize(window, &outWidth, &outHeight);
	}

	virtual void onWindowDestroyed(SDL_Window* window) override
	{
		const auto it= m_surfaces.find(window);
		if (it == m_surfaces.end())
			return;

		// The surface has to go before its X11 window does. The context survives it,
		// since every window shares the one.
		if (m_currentWindow == window)
		{
			eglMakeCurrent(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
			m_currentWindow= nullptr;
		}
		eglDestroySurface(m_display, it->second);
		m_surfaces.erase(it);
	}

	virtual MkNativeSymbolResolver getSymbolResolver() const override { return &resolveEglSymbol; }
	virtual const char* getLastError() const override { return m_lastError.c_str(); }

private:
	void setLastEglError(const char* call)
	{
		m_lastError= call;
		m_lastError+= " failed: ";
		m_lastError+= getEglErrorName(eglGetError());
	}

	static bool getX11Window(SDL_Window* window, Display*& outDisplay, Window& outWindow)
	{
		SDL_SysWMinfo info;
		SDL_VERSION(&info.version);
		if (SDL_GetWindowWMInfo(window, &info) != SDL_TRUE || info.subsystem != SDL_SYSWM_X11)
			return false;

		outDisplay= info.info.x11.display;
		outWindow= info.info.x11.window;
		return true;
	}

	bool ensureDisplay(SDL_Window* window)
	{
		if (m_display != EGL_NO_DISPLAY)
			return true;

		Display* x11Display= nullptr;
		Window x11Window= 0;
		if (!getX11Window(window, x11Display, x11Window))
		{
			m_lastError= "The window is not an X11 window. Run with SDL_VIDEODRIVER=x11.";
			return false;
		}

		const EGLDisplay display= eglGetDisplay((EGLNativeDisplayType)x11Display);
		if (display == EGL_NO_DISPLAY)
		{
			setLastEglError("eglGetDisplay");
			return false;
		}
		if (!eglInitialize(display, nullptr, nullptr))
		{
			setLastEglError("eglInitialize");
			return false;
		}
		if (!eglBindAPI(EGL_OPENGL_API))
		{
			setLastEglError("eglBindAPI");
			eglTerminate(display);
			return false;
		}

		const EGLint configAttributes[]= {EGL_SURFACE_TYPE,
										  EGL_WINDOW_BIT,
										  EGL_RENDERABLE_TYPE,
										  EGL_OPENGL_BIT,
										  EGL_RED_SIZE,
										  8,
										  EGL_GREEN_SIZE,
										  8,
										  EGL_BLUE_SIZE,
										  8,
										  EGL_DEPTH_SIZE,
										  24,
										  EGL_STENCIL_SIZE,
										  8,
										  EGL_NONE};
		EGLint configCount= 0;
		eglChooseConfig(display, configAttributes, nullptr, 0, &configCount);
		std::vector<EGLConfig> configs((size_t)(configCount > 0 ? configCount : 0));
		if (configCount <= 0 || !eglChooseConfig(display, configAttributes, configs.data(), configCount, &configCount)
			|| configCount <= 0)
		{
			m_lastError= "No EGL config offers a desktop OpenGL window surface with 24 bit depth and 8 bit stencil";
			eglTerminate(display);
			return false;
		}

		// Every window SDL makes without asking for OpenGL has the same visual, so the
		// config is picked once: the one made for that visual when the driver has one
		XWindowAttributes windowAttributes;
		EGLConfig chosenConfig= configs[0];
		if (XGetWindowAttributes(x11Display, x11Window, &windowAttributes) != 0)
		{
			const EGLint windowVisualId= (EGLint)XVisualIDFromVisual(windowAttributes.visual);
			for (const EGLConfig config : configs)
			{
				EGLint configVisualId= 0;
				if (eglGetConfigAttrib(display, config, EGL_NATIVE_VISUAL_ID, &configVisualId)
					&& configVisualId == windowVisualId)
				{
					chosenConfig= config;
					break;
				}
			}
		}

		m_display= display;
		m_config= chosenConfig;
		return true;
	}

	EGLSurface findOrCreateSurface(SDL_Window* window, bool* outCreated= nullptr)
	{
		if (outCreated != nullptr)
		{
			*outCreated= false;
		}

		const auto it= m_surfaces.find(window);
		if (it != m_surfaces.end())
			return it->second;

		Display* x11Display= nullptr;
		Window x11Window= 0;
		if (!getX11Window(window, x11Display, x11Window))
		{
			m_lastError= "The window is not an X11 window";
			return EGL_NO_SURFACE;
		}

		const EGLSurface surface= eglCreateWindowSurface(m_display, m_config, (EGLNativeWindowType)x11Window, nullptr);
		if (surface == EGL_NO_SURFACE)
		{
			setLastEglError("eglCreateWindowSurface");
			return EGL_NO_SURFACE;
		}

		m_surfaces[window]= surface;
		if (outCreated != nullptr)
		{
			*outCreated= true;
		}

		return surface;
	}

	EGLDisplay m_display= EGL_NO_DISPLAY;
	EGLConfig m_config= nullptr;
	std::map<SDL_Window*, EGLSurface> m_surfaces;
	SDL_Window* m_currentWindow= nullptr;
	int m_swapInterval= 0;
	bool m_bShareNextContext= false;
	std::string m_lastError;
};

SdlGlBindingPtr createSdlGlBinding() { return std::make_unique<EglX11GlBinding>(); }
