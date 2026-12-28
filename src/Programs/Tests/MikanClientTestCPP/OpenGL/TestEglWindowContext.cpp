// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#if defined(__linux__)

#include "TestEglWindowContext.h"

#include <EGL/egl.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_syswm.h>
#include <X11/Xlib.h>

void* TestEglWindowContext::resolveSymbol(const char* symbolName) { return (void*)eglGetProcAddress(symbolName); }

bool TestEglWindowContext::create(SDL_Window* window, std::string& outError)
{
	SDL_SysWMinfo windowInfo;
	SDL_VERSION(&windowInfo.version);
	if (!SDL_GetWindowWMInfo(window, &windowInfo) || windowInfo.subsystem != SDL_SYSWM_X11)
	{
		outError= "the window is not an X11 window";
		return false;
	}

	Display* x11Display= windowInfo.info.x11.display;
	XWindowAttributes windowAttributes;
	XGetWindowAttributes(x11Display, windowInfo.info.x11.window, &windowAttributes);
	const EGLint windowVisualId= (EGLint)XVisualIDFromVisual(windowAttributes.visual);

	const EGLDisplay display= eglGetDisplay((EGLNativeDisplayType)x11Display);
	if (display == EGL_NO_DISPLAY || !eglInitialize(display, nullptr, nullptr) || !eglBindAPI(EGL_OPENGL_API))
	{
		outError= "EGL failed to initialize";
		return false;
	}

	// A window surface needs a config whose visual is the window's own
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
									  EGL_NONE};
	EGLConfig configs[256];
	EGLint configCount= 0;
	eglChooseConfig(display, configAttributes, configs, 256, &configCount);
	EGLConfig windowConfig= nullptr;
	for (EGLint configIndex= 0; configIndex < configCount && windowConfig == nullptr; ++configIndex)
	{
		EGLint visualId= 0;
		eglGetConfigAttrib(display, configs[configIndex], EGL_NATIVE_VISUAL_ID, &visualId);
		if (visualId == windowVisualId)
		{
			windowConfig= configs[configIndex];
		}
	}
	if (windowConfig == nullptr)
	{
		outError= "no EGL config matches the window's visual";
		return false;
	}

	const EGLSurface surface=
		eglCreateWindowSurface(display, windowConfig, (EGLNativeWindowType)windowInfo.info.x11.window, nullptr);
	const EGLint contextAttributes[]= {
		EGL_CONTEXT_MAJOR_VERSION,           4,       EGL_CONTEXT_MINOR_VERSION, 1, EGL_CONTEXT_OPENGL_PROFILE_MASK,
		EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE};
	const EGLContext context= eglCreateContext(display, windowConfig, EGL_NO_CONTEXT, contextAttributes);
	if (surface == EGL_NO_SURFACE || context == EGL_NO_CONTEXT || !eglMakeCurrent(display, surface, surface, context))
	{
		outError= "the EGL surface or context could not be made";
		return false;
	}
	eglSwapInterval(display, 1);

	m_display= display;
	m_surface= surface;
	m_context= context;
	return true;
}

void TestEglWindowContext::swapBuffers() { eglSwapBuffers((EGLDisplay)m_display, (EGLSurface)m_surface); }

void TestEglWindowContext::destroy()
{
	if (m_context == nullptr)
		return;

	eglMakeCurrent((EGLDisplay)m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
	eglDestroyContext((EGLDisplay)m_display, (EGLContext)m_context);
	eglDestroySurface((EGLDisplay)m_display, (EGLSurface)m_surface);
	m_context= nullptr;
	m_surface= nullptr;
}

#endif // defined(__linux__)
