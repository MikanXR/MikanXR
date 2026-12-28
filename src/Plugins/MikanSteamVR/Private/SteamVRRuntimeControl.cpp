// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "SteamVRRuntimeControl.h"

#include "openvr.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <thread>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__linux__)
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace
{
// VREvent_Quit, sent to every connected application, SteamVR's own monitor among them.
// With its monitor gone and no application left, the server exits. The tool connects as a
// utility, which a SteamVR with no headset accepts where it refuses every other kind of
// application, and that is the SteamVR a person is most likely to have left running.
const char* k_quitEventArguments= "--util --send-vrevent 700";

bool findCommandLineTool(std::filesystem::path& outToolPath)
{
	char runtimePath[4096]= {};
	uint32_t requiredSize= 0;
	if (!vr::VR_GetRuntimePath(runtimePath, sizeof(runtimePath), &requiredSize) || runtimePath[0] == '\0')
		return false;

#if defined(_WIN32)
	outToolPath= std::filesystem::path(runtimePath) / "bin" / "win64" / "vrcmd.exe";
#else
	outToolPath= std::filesystem::path(runtimePath) / "bin" / "linux64" / "vrcmd";
#endif

	std::error_code errorCode;
	return std::filesystem::exists(outToolPath, errorCode);
}
} // namespace

namespace SteamVRRuntimeControl
{
bool isRunning()
{
	vr::EVRInitError initError= vr::VRInitError_None;
	if (vr::VR_Init(&initError, vr::EVRApplicationType::VRApplication_Background) != nullptr
		&& initError == vr::VRInitError_None)
	{
		vr::VR_Shutdown();
		return true;
	}

	// A refusal is still an answer from a running server: one with no headset turns every
	// application away. Only these mean there was no server to ask.
	switch (initError)
	{
	case vr::VRInitError_Init_NoServerForBackgroundApp:
	case vr::VRInitError_Init_InstallationNotFound:
	case vr::VRInitError_Init_InstallationCorrupt:
	case vr::VRInitError_Init_VRClientDLLNotFound:
	case vr::VRInitError_Init_PathRegistryNotFound:
		return false;
	default:
		return true;
	}
}

bool requestQuit(std::string& outError)
{
	std::filesystem::path toolPath;
	if (!findCommandLineTool(toolPath))
	{
		outError= "SteamVR's vrcmd tool was not found";
		return false;
	}

#if defined(_WIN32)
	// Started with no window: the tool is a console program, and the editor is not
	std::string commandLine= "\"" + toolPath.string() + "\" " + k_quitEventArguments;
	STARTUPINFOA startupInfo= {};
	startupInfo.cb= sizeof(startupInfo);
	PROCESS_INFORMATION processInfo= {};
	if (!CreateProcessA(nullptr, commandLine.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
						&startupInfo, &processInfo))
	{
		outError= "unable to run " + toolPath.string();
		return false;
	}

	WaitForSingleObject(processInfo.hProcess, 10000);
	CloseHandle(processInfo.hThread);
	CloseHandle(processInfo.hProcess);
	return true;
#else
#if defined(__linux__)
	keepSocketsOutOfChildProcesses();
#endif

	// The tool loads SteamVR's own libraries from beside itself
	const std::string toolFolder= toolPath.parent_path().string();
	const std::string command= "LD_LIBRARY_PATH=\"" + toolFolder + "\" \"" + toolPath.string() + "\" "
							   + k_quitEventArguments + " > /dev/null 2>&1";
	if (std::system(command.c_str()) != 0)
	{
		outError= "unable to run " + toolPath.string();
		return false;
	}

	return true;
#endif
}

bool waitForExit(float timeoutSeconds)
{
	const auto deadline=
		std::chrono::steady_clock::now() + std::chrono::milliseconds((int64_t)(timeoutSeconds * 1000.f));
	while (isRunning())
	{
		if (std::chrono::steady_clock::now() >= deadline)
			return false;

		std::this_thread::sleep_for(std::chrono::milliseconds(500));
	}

	return true;
}

#if defined(__linux__)
void keepSocketsOutOfChildProcesses()
{
	std::error_code errorCode;
	for (const auto& entry : std::filesystem::directory_iterator("/proc/self/fd", errorCode))
	{
		const int fd= atoi(entry.path().filename().c_str());
		struct stat descriptorInfo;
		if (fd > STDERR_FILENO && fstat(fd, &descriptorInfo) == 0 && S_ISSOCK(descriptorInfo.st_mode))
		{
			const int flags= fcntl(fd, F_GETFD);
			if (flags >= 0 && (flags & FD_CLOEXEC) == 0)
			{
				fcntl(fd, F_SETFD, flags | FD_CLOEXEC);
			}
		}
	}
}
#endif
} // namespace SteamVRRuntimeControl
