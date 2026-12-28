// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include <string>

/// SteamVR as a set of processes: whether it is running, and asking it to quit. Used around
/// a change to its settings file, which it reads when it starts and writes when it exits.
namespace SteamVRRuntimeControl
{
/// Whether SteamVR's server is running. Asked by connecting as a background application,
/// which neither starts SteamVR nor keeps it alive. A server that refuses the connection
/// counts as running.
bool isRunning();

/// Asks SteamVR to quit, through its own command line tool. Returns once the request is
/// made. False when the tool cannot be found or run.
bool requestQuit(std::string& outError);

/// Waits for SteamVR's server to exit. False when it is still running at the timeout.
bool waitForExit(float timeoutSeconds);

#if defined(__linux__)
/// SteamVR's processes are started as children of this one and outlive it. A child inherits
/// every descriptor not marked close-on-exec, so this marks the process's sockets, or
/// SteamVR would keep the editor's listening ports open after the editor has gone.
void keepSocketsOutOfChildProcesses();
#endif
} // namespace SteamVRRuntimeControl
