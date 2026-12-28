// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

//-- includes -----
#include "SdlWindowContextManager.h"
#include "IMkWindowContext.h"
#include "Logger.h"
#include "MikanProfilerGpu.h"
#include "MkError.h"

#if defined(_WIN32)
#include <SDL.h>
#include <SDL_events.h>
#include <SDL_mouse.h>
#include <SDL_syswm.h>
#else
#include <SDL2/SDL.h>
#include <SDL2/SDL_events.h>
#include <SDL2/SDL_mouse.h>
#include <SDL2/SDL_syswm.h>
#endif

#include "SdlCommon.h"

#include <algorithm>
#include <assert.h>

//-- private methods -----
// The binding of the one window manager, for the profiler's context query
static ISdlGlBinding* s_profilerGlBinding= nullptr;

static void* queryCurrentGlContext()
{
	return s_profilerGlBinding != nullptr ? s_profilerGlBinding->getCurrentContext() : nullptr;
}

//-- public methods -----
SdlWindowContextManager::SdlWindowContextManager()
	: m_sdlInitialized(false)
{
}

SdlWindowContextManager::~SdlWindowContextManager() { assert(!m_sdlInitialized); }

bool SdlWindowContextManager::startup()
{
	bool success= true;

	MIKAN_LOG_INFO("SdlWindowContextManager::startup()") << "Initializing SDL Library";

	if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER | SDL_INIT_GAMECONTROLLER) == 0)
	{
		m_sdlInitialized= true;
	}
	else
	{
		MIKAN_LOG_ERROR("SdlWindowContextManager::startup") << "Unable to initialize SDL: " << SDL_GetError();
		success= false;
	}

	if (success)
	{
		m_glBinding= createSdlGlBinding();
		if (!m_glBinding->startup(m_glslVersion))
		{
			MIKAN_LOG_ERROR("SdlWindowContextManager::startup")
				<< "Unable to set up OpenGL contexts: " << m_glBinding->getLastError();
			success= false;
		}
	}

	if (success)
	{
		s_profilerGlBinding= m_glBinding.get();
		MkGpuProfiler::setCurrentContextQuery(queryCurrentGlContext);

		cursor_default= SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_ARROW);
		cursor_move= SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_SIZEALL);
		cursor_pointer= SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_HAND);
		cursor_resize= SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_SIZENWSE);
		cursor_cross= SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_CROSSHAIR);
		cursor_text= SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_IBEAM);
		cursor_unavailable= SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_NO);
	}

	return success;
}

void SdlWindowContextManager::shutdown()
{
	closeSplashWindow();

	if (m_glBinding)
	{
		MkGpuProfiler::setCurrentContextQuery(nullptr);
		s_profilerGlBinding= nullptr;

		m_glBinding->shutdown();
		m_glBinding.reset();
	}

	// Free cursors
	if (cursor_default != nullptr)
	{
		SDL_FreeCursor(cursor_default);
		cursor_default= nullptr;
	}
	if (cursor_move != nullptr)
	{
		SDL_FreeCursor(cursor_move);
		cursor_move= nullptr;
	}
	if (cursor_pointer != nullptr)
	{
		SDL_FreeCursor(cursor_pointer);
		cursor_pointer= nullptr;
	}
	if (cursor_resize != nullptr)
	{
		SDL_FreeCursor(cursor_resize);
		cursor_resize= nullptr;
	}
	if (cursor_cross != nullptr)
	{
		SDL_FreeCursor(cursor_cross);
		cursor_cross= nullptr;
	}
	if (cursor_text != nullptr)
	{
		SDL_FreeCursor(cursor_text);
		cursor_text= nullptr;
	}
	if (cursor_unavailable != nullptr)
	{
		SDL_FreeCursor(cursor_unavailable);
		cursor_unavailable= nullptr;
	}

	if (m_sdlInitialized)
	{
		SDL_Quit();
		m_sdlInitialized= false;
	}
}

void SdlWindowContextManager::pollEvents()
{
	m_events.clear();

	SDL_Event event;
	while (SDL_PollEvent(&event))
	{
		m_events.push_back(event);
	}
}

void SdlWindowContextManager::pumpEvents()
{
	SDL_PumpEvents();

	// The splash has no render loop, so put its image back after anything covered it
	if (m_splashWindow != nullptr)
	{
		SDL_UpdateWindowSurface(m_splashWindow);
	}
}

bool SdlWindowContextManager::openSplashWindow(const std::string& title, const uint8_t* rgbaPixels, int width,
											   int height)
{
	assert(m_sdlInitialized);

	closeSplashWindow();

	const float displayScale= getPrimaryDisplayContentScale();
	const SDL_WindowFlags windowFlags= (SDL_WindowFlags)(SDL_WINDOW_BORDERLESS | SDL_WINDOW_ALLOW_HIGHDPI);
	m_splashWindow= SDL_CreateWindow(title.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
									 (int)(width * displayScale), (int)(height * displayScale), windowFlags);
	if (m_splashWindow == nullptr)
	{
		MIKAN_LOG_WARNING("SdlWindowContextManager::openSplashWindow")
			<< "Unable to create splash window: " << SDL_GetError();
		return false;
	}

	// The surface only borrows the caller's pixels, and the blit below is the copy
	SDL_Surface* imageSurface= SDL_CreateRGBSurfaceWithFormatFrom(const_cast<uint8_t*>(rgbaPixels), width, height, 32,
																  width * 4, SDL_PIXELFORMAT_RGBA32);
	SDL_Surface* windowSurface= SDL_GetWindowSurface(m_splashWindow);
	const bool bDrawn= imageSurface != nullptr && windowSurface != nullptr
					   && SDL_BlitScaled(imageSurface, nullptr, windowSurface, nullptr) == 0
					   && SDL_UpdateWindowSurface(m_splashWindow) == 0;
	if (imageSurface != nullptr)
	{
		SDL_FreeSurface(imageSurface);
	}

	if (!bDrawn)
	{
		MIKAN_LOG_WARNING("SdlWindowContextManager::openSplashWindow")
			<< "Unable to draw splash image: " << SDL_GetError();
		closeSplashWindow();
		return false;
	}

	SDL_PumpEvents();

	return true;
}

void SdlWindowContextManager::closeSplashWindow()
{
	if (m_splashWindow != nullptr)
	{
		SDL_DestroyWindow(m_splashWindow);
		m_splashWindow= nullptr;
	}
}

float SdlWindowContextManager::getPrimaryDisplayContentScale() const
{
#ifdef __APPLE__
	// A macOS window is sized in points, which the system already scales to the display.
	// SDL reports the panel's physical density there, which says nothing about that scale.
	return 1.f;
#else
	// SDL reports the display's effective DPI, which is the Windows scale factor
	// against 96. It is only meaningful because the process declares DPI awareness
	// in its manifest.
	float ddpi= 0.f;
	if (SDL_GetDisplayDPI(0, &ddpi, nullptr, nullptr) != 0 || ddpi < 96.f)
	{
		return 1.f;
	}

	return ddpi / 96.f;
#endif
}

void SdlWindowContextManager::setMouseCursor(const std::string& cursor_name)
{
	SDL_Cursor* cursor= nullptr;

	if (cursor_name.empty() || cursor_name == "arrow")
		cursor= cursor_default;
	else if (cursor_name == "move")
		cursor= cursor_move;
	else if (cursor_name == "pointer")
		cursor= cursor_pointer;
	else if (cursor_name == "resize")
		cursor= cursor_resize;
	else if (cursor_name == "cross")
		cursor= cursor_cross;
	else if (cursor_name == "text")
		cursor= cursor_text;
	else if (cursor_name == "unavailable")
		cursor= cursor_unavailable;

	if (cursor)
		SDL_SetCursor(cursor);
}

void SdlWindowContextManager::showErrorMessageBox(const std::string& title, const std::string& message)
{
	// SDL shows a message box before SDL_Init and without a parent window
	if (SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title.c_str(), message.c_str(), nullptr) != 0)
	{
		MIKAN_LOG_ERROR("SdlWindowContextManager::showErrorMessageBox")
			<< "Unable to show message box: " << SDL_GetError();
	}
}

void SdlWindowContextManager::pushCurrentWindowContext(IMkWindowContext* window)
{
	if (m_mkWindowContextStack.size() == 0 || m_mkWindowContextStack.back() != window)
	{
		// Add the window to the window stack
		m_mkWindowContextStack.push_back(window);

		// Make the window's GL context current
		window->makeContextCurrent();
	}
	else
	{
		MIKAN_LOG_WARNING("SdlWindowContextManager::pushCurrentWindowContext")
			<< "Unable to push window " << window->getTitle() << " (already current)";
	}
}

IMkWindowContext* SdlWindowContextManager::getCurrentWindowContext() const
{
	return m_mkWindowContextStack.size() > 0 ? m_mkWindowContextStack.back() : nullptr;
}

void SdlWindowContextManager::popCurrentWindowContext(IMkWindowContext* window)
{
	if (checkHasAnyMkError("SdlWindowContextManager::popCurrentWindowContext", __FILE__, __LINE__))
	{
		MIKAN_LOG_ERROR("SdlWindowContextManager::popCurrentWindowContext")
			<< "Unhandled Mk Error found before popping window";
	}

	if (m_mkWindowContextStack.size() > 0 && m_mkWindowContextStack.back() == window)
	{
		// Remove the window from the window stack
		m_mkWindowContextStack.pop_back();

		// Make the previous window's GL context current
		if (m_mkWindowContextStack.size() > 0)
		{
			m_mkWindowContextStack.back()->makeContextCurrent();
		}
	}
	else
	{
		MIKAN_LOG_WARNING("SdlWindowContextManager::popCurrentWindowContext")
			<< "Unable to pop window " << window->getTitle() << " (not current)";
	}
}

MkGlCurrentState SdlWindowContextManager::getCurrentGlState() const
{
	MkGlCurrentState state;
	if (m_glBinding)
	{
		state.nativeWindow= m_glBinding->getCurrentWindow();
		state.nativeContext= m_glBinding->getCurrentContext();
	}

	return state;
}

void SdlWindowContextManager::restoreGlState(const MkGlCurrentState& state)
{
	if (m_glBinding)
	{
		m_glBinding->makeCurrent((SDL_Window*)state.nativeWindow, state.nativeContext);
	}
}

void SdlWindowContextManager::getNativeWindowDrawableSize(void* nativeWindow, int& outWidth, int& outHeight) const
{
	outWidth= 0;
	outHeight= 0;
	if (m_glBinding && nativeWindow != nullptr)
	{
		m_glBinding->getDrawableSize((SDL_Window*)nativeWindow, outWidth, outHeight);
	}
}

bool SdlWindowContextManager::getBindsForeignNativeWindows() const
{
	return m_glBinding && m_glBinding->bindsForeignWindows();
}

bool SdlWindowContextManager::makeCurrentOnNativeWindow(void* nativeWindow)
{
	if (!m_glBinding || nativeWindow == nullptr)
		return false;

	void* currentContext= m_glBinding->getCurrentContext();

	return currentContext != nullptr && m_glBinding->makeCurrent((SDL_Window*)nativeWindow, currentContext);
}

void SdlWindowContextManager::swapNativeWindow(void* nativeWindow)
{
	if (m_glBinding && nativeWindow != nullptr)
	{
		m_glBinding->swapWindow((SDL_Window*)nativeWindow);
	}
}

void SdlWindowContextManager::releaseNativeWindow(void* nativeWindow)
{
	if (m_glBinding && nativeWindow != nullptr)
	{
		m_glBinding->onWindowDestroyed((SDL_Window*)nativeWindow);
	}
}

IMkWindowContextManagerPtr createMkWindowContextManager() { return std::make_shared<SdlWindowContextManager>(); }
