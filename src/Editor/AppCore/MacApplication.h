// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#ifdef __APPLE__
// The application object of the editor's process on macOS
namespace MacApplication
{
// Creates the application object. Chromium requires one that reports whether it is inside
// sendEvent, and SDL keeps an application object that exists when it starts, so this runs
// before either starts. SDL still installs its own delegate on it, which turns Quit into
// the quit event the editor closes on.
void create();
}; // namespace MacApplication
#endif // __APPLE__
