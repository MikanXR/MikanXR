//-- includes -----
#include "App.h"
#include "DiscreteGpuPreference.h"
#include "MikanCefApp.h"
#include "MikanProfiler.h"
#include "include/base/cef_compiler_specific.h"
#include "ThreadUtils.h"

#ifdef WIN32
#include <windows.h>
#endif

MIKAN_REQUEST_DISCRETE_GPU()

//-- entry point -----
#ifdef WIN32
int __stdcall WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nShowCmd)
{
	// Allow Mikan.exe to act as its own CEF subprocess handler.
	// Subprocess invocations return >= 0 and must exit immediately.
	// MikanCefApp must be passed here so that OnBeforeCommandLineProcessing
	// runs in every subprocess instance of Mikan.exe.
	CefMainArgs cef_args(hInstance);
	CefRefPtr<MikanCefApp> cef_app= new MikanCefApp();
	int cef_exit= CefExecuteProcess(cef_args, cef_app, nullptr);
	if (cef_exit >= 0)
		return cef_exit;

	// Only the editor's own process profiles, never a Chromium helper
	MIKAN_PROFILE_STARTUP();
	ThreadUtils::initMainThreadId();

	int result;
	{
		App app;
		result= app.exec(__argc, __argv);
	}

	MIKAN_PROFILE_SHUTDOWN();
	return result;
}
#else
// Chromium gives each helper process it forks a new stack canary, and those
// processes return through this function when they finish. A stack check here
// would compare against the canary from before the fork and abort the helper.
extern "C" NO_STACK_PROTECTOR int main(int argc, char* argv[])
{
	// On Linux/macOS, CefMainArgs wraps (argc, argv) instead of an HINSTANCE.
	CefMainArgs cef_args(argc, argv);
	CefRefPtr<MikanCefApp> cef_app= new MikanCefApp();
	int cef_exit= CefExecuteProcess(cef_args, cef_app, nullptr);
	if (cef_exit >= 0)
		return cef_exit;

	// Only the editor's own process profiles, never a Chromium helper
	MIKAN_PROFILE_STARTUP();
	ThreadUtils::initMainThreadId();

	int result;
	{
		App app;
		result= app.exec(argc, argv);
	}

	MIKAN_PROFILE_SHUTDOWN();
	return result;
}
#endif