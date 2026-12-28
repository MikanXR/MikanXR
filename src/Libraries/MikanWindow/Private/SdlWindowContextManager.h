// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

//-- includes -----
#include "IMkWindowContextManager.h"
#include "SdlFwd.h"
#include "SdlGlBinding.h"

#include <string>
#include <vector>

//-- definitions -----
class SdlWindowContextManager : public IMkWindowContextManager
{
public:
	SdlWindowContextManager();
	~SdlWindowContextManager();

	// -- IMkWindowContextManager --
	virtual bool startup() override;
	virtual void shutdown() override;
	virtual void pollEvents() override;
	virtual void pumpEvents() override;

	virtual bool getIsInitialized() const override { return m_sdlInitialized; }
	virtual const std::string& getGlslVersion() const override { return m_glslVersion; }
	virtual float getPrimaryDisplayContentScale() const override;
	virtual void setMouseCursor(const std::string& cursorName) override;
	virtual void showErrorMessageBox(const std::string& title, const std::string& message) override;

	virtual bool openSplashWindow(const std::string& title, const uint8_t* rgbaPixels, int width, int height) override;
	virtual void closeSplashWindow() override;

	virtual void pushCurrentWindowContext(IMkWindowContext* window) override;
	virtual IMkWindowContext* getCurrentWindowContext() const override;
	virtual void popCurrentWindowContext(IMkWindowContext* window) override;

	virtual MkGlCurrentState getCurrentGlState() const override;
	virtual void restoreGlState(const MkGlCurrentState& state) override;
	virtual void getNativeWindowDrawableSize(void* nativeWindow, int& outWidth, int& outHeight) const override;
	virtual bool getBindsForeignNativeWindows() const override;
	virtual bool makeCurrentOnNativeWindow(void* nativeWindow) override;
	virtual void swapNativeWindow(void* nativeWindow) override;
	virtual void releaseNativeWindow(void* nativeWindow) override;

	std::vector<SDL_Event>& getEvents() { return m_events; }
	// How this manager's windows get their OpenGL context. Valid between startup and shutdown.
	ISdlGlBinding* getGlBinding() const { return m_glBinding.get(); }

private:
	bool m_sdlInitialized= false;
	std::string m_glslVersion;
	SdlGlBindingPtr m_glBinding;

	std::vector<IMkWindowContext*> m_mkWindowContextStack;

	SDL_Cursor* cursor_default= nullptr;
	SDL_Cursor* cursor_move= nullptr;
	SDL_Cursor* cursor_pointer= nullptr;
	SDL_Cursor* cursor_resize= nullptr;
	SDL_Cursor* cursor_cross= nullptr;
	SDL_Cursor* cursor_text= nullptr;
	SDL_Cursor* cursor_unavailable= nullptr;

	std::vector<SDL_Event> m_events;

	SDL_Window* m_splashWindow= nullptr;
};
