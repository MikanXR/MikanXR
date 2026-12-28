// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

//-- includes -----
#include "MikanCefApp.h"

#include "include/cef_sandbox_mac.h"
#include "include/wrapper/cef_library_loader.h"

//-- entry point -----
// The executable of each Chromium helper application inside the editor's bundle on macOS,
// where a helper is a program of its own and not the editor started again
int main(int argc, char* argv[])
{
	// The sandbox is entered before the Chromium framework is loaded
	CefScopedSandboxContext sandboxContext;
	if (!sandboxContext.Initialize(argc, argv))
		return 1;

	CefScopedLibraryLoader libraryLoader;
	if (!libraryLoader.LoadInHelper())
		return 1;

	// The same application object the editor gives Chromium, so every process takes the
	// same command line switches
	CefMainArgs cefArgs(argc, argv);
	CefRefPtr<MikanCefApp> cefApp= new MikanCefApp();
	return CefExecuteProcess(cefArgs, cefApp, nullptr);
}
