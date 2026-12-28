// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "MkWindowExport.h"

#include <cstdint>
#include <memory>
#include <string>

class IMkWindowContext;

class IMkWindowContextManager;
using IMkWindowContextManagerPtr= std::shared_ptr<IMkWindowContextManager>;

// Which window and OpenGL context are current on the calling thread, as opaque handles.
// Something that makes another context current reads this first and restores it after.
struct MkGlCurrentState
{
	void* nativeWindow= nullptr;
	void* nativeContext= nullptr;
};

class MIKAN_WINDOW_CLASS IMkWindowContextManager
{
public:
	virtual ~IMkWindowContextManager() {}

	virtual bool startup()= 0;
	virtual void shutdown()= 0;
	virtual void pollEvents()= 0;
	// Runs the OS message pump without consuming any event, so the windows stay responsive
	// across a long synchronous step. The events are still there for the next pollEvents.
	virtual void pumpEvents()= 0;

	virtual bool getIsInitialized() const= 0;
	virtual const std::string& getGlslVersion() const= 0;
	// The primary display's content scale (1.0 at 96 DPI). Where a window is created in
	// physical pixels, a size authored for 96 DPI is multiplied by this to open at the
	// same apparent size on a high DPI display. It is 1.0 on macOS, where a window is
	// created in points and the system scales them.
	virtual float getPrimaryDisplayContentScale() const= 0;
	virtual void setMouseCursor(const std::string& cursorName)= 0;
	// A native OS error dialog that blocks until dismissed. Needs no window or graphics
	// context, so it can report a failure that prevented either from starting.
	virtual void showErrorMessageBox(const std::string& title, const std::string& message)= 0;

	// A borderless window showing one image while the app starts. Needs no graphics context,
	// so it can open before the first real window. The pixels are 8-bit RGBA rows, top row
	// first, and are copied. The window is sized to the image at the display's content scale.
	virtual bool openSplashWindow(const std::string& title, const uint8_t* rgbaPixels, int width, int height)= 0;
	virtual void closeSplashWindow()= 0;

	virtual void pushCurrentWindowContext(IMkWindowContext* window)= 0;
	virtual IMkWindowContext* getCurrentWindowContext() const= 0;
	virtual void popCurrentWindowContext(IMkWindowContext* window)= 0;

	// -- For code that renders into windows this manager did not create ----
	// (the GUI's torn-out panels are OS windows its backend makes)
	virtual MkGlCurrentState getCurrentGlState() const= 0;
	virtual void restoreGlState(const MkGlCurrentState& state)= 0;
	// The size in pixels of what a native window renders to, which on a high DPI
	// display is larger than the window's size in screen coordinates
	virtual void getNativeWindowDrawableSize(void* nativeWindow, int& outWidth, int& outHeight) const= 0;

	// True where a native window made outside the window classes, such as a GUI
	// backend's torn-out window, gets no context of its own. Its owner renders it
	// through the context that is current, using the three calls below.
	virtual bool getBindsForeignNativeWindows() const= 0;
	// Makes the context that is current render to the given native window
	virtual bool makeCurrentOnNativeWindow(void* nativeWindow)= 0;
	virtual void swapNativeWindow(void* nativeWindow)= 0;
	// Called before such a window is destroyed
	virtual void releaseNativeWindow(void* nativeWindow)= 0;
};

MIKAN_WINDOW_FUNC(IMkWindowContextManagerPtr) createMkWindowContextManager();
