// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

// The one lock around the process's DbgHelp calls, which are not thread safe. This file
// compiles into the Tracy client library, whose TRACY_DBGHELP_LOCK hook takes the lock
// around the client's own symbol work. The crash reporter finds the exported lock by name
// in the loaded client and holds it while it writes a minidump.

//-- includes -----
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

//-- private data -----
namespace
{
// Recursive, and ready once the library has loaded, before any thread can take it. It is
// never deleted, so a crash during shutdown can still take it.
struct DbgHelpLockState
{
	DbgHelpLockState() { InitializeCriticalSection(&criticalSection); }

	CRITICAL_SECTION criticalSection;
};

DbgHelpLockState g_dbgHelpLock;
} // namespace

//-- public interface -----
extern "C"
{
	// Tracy calls this once before its first lock, and the lock is ready before then
	__declspec(dllexport) void MikanDbgHelpInit() {}

	__declspec(dllexport) void MikanDbgHelpLock() { EnterCriticalSection(&g_dbgHelpLock.criticalSection); }

	__declspec(dllexport) void MikanDbgHelpUnlock() { LeaveCriticalSection(&g_dbgHelpLock.criticalSection); }
}
