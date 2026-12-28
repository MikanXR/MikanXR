// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

// -- includes -----
#include "GStreamerUtils.h"

#include <mutex>
#include <string>
#include <vector>

#if defined WIN32 || defined _WIN32 || defined WINCE
#include <windows.h>
#elif defined(__APPLE__)
#include "PathUtils.h"

#include <cstdlib>
#endif

// -- private helpers -----
namespace
{
#if defined WIN32 || defined _WIN32 || defined WINCE
std::wstring readEnvironmentVariable(const wchar_t* name)
{
	const DWORD length= GetEnvironmentVariableW(name, nullptr, 0);
	if (length == 0)
		return std::wstring();

	std::wstring value(length, L'\0');
	const DWORD written= GetEnvironmentVariableW(name, value.data(), length);
	value.resize(written);

	return value;
}

// The GStreamer MSI records its install directory here alongside the environment variable
std::wstring readRegistryInstallDir()
{
	const wchar_t* keyPath= L"SOFTWARE\\GStreamer1.0\\x86_64";
	const wchar_t* valueName= L"InstallDir";

	DWORD byteCount= 0;
	if (RegGetValueW(HKEY_LOCAL_MACHINE, keyPath, valueName, RRF_RT_REG_SZ, nullptr, nullptr, &byteCount)
		!= ERROR_SUCCESS)
		return std::wstring();

	std::wstring value(byteCount / sizeof(wchar_t), L'\0');
	if (RegGetValueW(HKEY_LOCAL_MACHINE, keyPath, valueName, RRF_RT_REG_SZ, nullptr, value.data(), &byteCount)
		!= ERROR_SUCCESS)
		return std::wstring();

	// byteCount includes the terminating null
	const size_t charCount= byteCount / sizeof(wchar_t);
	value.resize(charCount > 0 ? charCount - 1 : 0);

	return value;
}

// PATH entries may or may not carry a trailing separator
std::filesystem::path normalizeDir(const std::filesystem::path& dir)
{
	const std::filesystem::path normalized= dir.lexically_normal();
	return normalized.has_filename() ? normalized : normalized.parent_path();
}

bool pathListContains(const std::wstring& pathList, const std::filesystem::path& dir)
{
	const std::filesystem::path normalizedDir= normalizeDir(dir);

	size_t start= 0;
	while (start <= pathList.length())
	{
		size_t end= pathList.find(L';', start);
		if (end == std::wstring::npos)
			end= pathList.length();

		const std::wstring entry= pathList.substr(start, end - start);
		if (!entry.empty() && _wcsicmp(normalizeDir(entry).c_str(), normalizedDir.c_str()) == 0)
			return true;

		start= end + 1;
	}

	return false;
}

std::filesystem::path locateRuntimeDir()
{
	std::vector<std::filesystem::path> candidateRoots;

	const std::wstring envRoot= readEnvironmentVariable(L"GSTREAMER_1_0_ROOT_MINGW_X86_64");
	if (!envRoot.empty())
		candidateRoots.push_back(std::filesystem::path(envRoot));

	const std::wstring installDir= readRegistryInstallDir();
	if (!installDir.empty())
		candidateRoots.push_back(std::filesystem::path(installDir) / L"1.0" / L"mingw_x86_64");

	// A stale environment variable or a partly removed install fails this check
	// and falls through to the next candidate
	std::error_code error;
	for (const std::filesystem::path& root : candidateRoots)
	{
		const std::filesystem::path binDir= root / L"bin";
		if (std::filesystem::exists(binDir / L"libgstreamer-1.0-0.dll", error))
			return binDir;
	}

	return std::filesystem::path();
}

// The plugins link GStreamer implicitly, so its DLLs resolve through the standard
// search order. PATH is used rather than AddDllDirectory, which only applies to
// loads that opt into it, and the gst-plugin-scanner child process inherits PATH.
void prependToProcessPath(const std::filesystem::path& dir)
{
	const std::wstring pathList= readEnvironmentVariable(L"PATH");
	if (pathListContains(pathList, dir))
		return;

	const std::wstring newPathList= pathList.empty() ? dir.wstring() : dir.wstring() + L";" + pathList;
	SetEnvironmentVariableW(L"PATH", newPathList.c_str());
}
#elif defined(__APPLE__)
// macOS has no installed GStreamer to find. The runtime is the trimmed copy that ships in
// the application bundle, or in a build tree the one the setup script put in deps.
struct AppleRuntime
{
	std::filesystem::path libraryDir;
	std::filesystem::path pluginDir;
	std::filesystem::path scannerPath;
};

bool isPluginDir(const std::filesystem::path& dir)
{
	std::error_code error;
	return std::filesystem::exists(dir / "libgstcoreelements.dylib", error);
}

AppleRuntime locateAppleRuntime()
{
	AppleRuntime runtime;

	// <name>.app/Contents/MacOS/<executable>, with the libraries in Contents/Frameworks.
	// The plugin folder has no period in its name, since code signing reads a folder with
	// one as a bundle.
	const std::filesystem::path programsDir= PathUtils::getModulePath();
	const std::filesystem::path frameworksDir= programsDir.parent_path() / "Frameworks";
	if (isPluginDir(frameworksDir / "gstreamer"))
	{
		runtime.libraryDir= frameworksDir;
		runtime.pluginDir= frameworksDir / "gstreamer";
		runtime.scannerPath= programsDir / "gst-plugin-scanner";
		return runtime;
	}

	// A build tree sits inside the checkout, a few folders below the one that holds deps
	static constexpr int k_maxParentDepth= 8;
	std::filesystem::path dir= programsDir;
	for (int depth= 0; depth < k_maxParentDepth && dir.has_relative_path(); ++depth)
	{
		const std::filesystem::path root= dir / "deps" / "gstreamer";
		if (isPluginDir(root / "lib" / "gstreamer-1.0"))
		{
			runtime.libraryDir= root / "lib";
			runtime.pluginDir= root / "lib" / "gstreamer-1.0";
			runtime.scannerPath= root / "libexec" / "gstreamer-1.0" / "gst-plugin-scanner";
			return runtime;
		}

		dir= dir.parent_path();
	}

	return runtime;
}

// GStreamer reads these when it starts. The plugin path is this runtime's folder and no
// other, so plugins a package manager installed are never mixed in, and the registry is a
// file of Mikan's own, so it never holds another GStreamer's plugin list.
void pointGStreamerAtRuntime(const AppleRuntime& runtime)
{
	const std::filesystem::path registryDir= PathUtils::getLocalDataDirectory() / "MikanXR";
	std::error_code error;
	std::filesystem::create_directories(registryDir, error);

	setenv("GST_PLUGIN_SYSTEM_PATH_1_0", runtime.pluginDir.c_str(), 1);
	setenv("GST_PLUGIN_PATH_1_0", "", 1);
	setenv("GST_PLUGIN_SCANNER_1_0", runtime.scannerPath.c_str(), 1);
	setenv("GST_REGISTRY_1_0", (registryDir / "gstreamer-registry.bin").c_str(), 1);
}
#endif
} // namespace

// -- public methods -----
namespace GStreamerUtils
{
bool ensureRuntimeLoadable(std::filesystem::path& outRuntimeDir)
{
#if defined WIN32 || defined _WIN32 || defined WINCE
	// Located once per process: both GStreamer-backed plugin loaders call this
	static std::once_flag s_onceFlag;
	static std::filesystem::path s_runtimeDir;
	std::call_once(s_onceFlag,
				   []()
				   {
					   s_runtimeDir= locateRuntimeDir();
					   if (!s_runtimeDir.empty())
						   prependToProcessPath(s_runtimeDir);
				   });

	outRuntimeDir= s_runtimeDir;
	return !s_runtimeDir.empty();
#elif defined(__APPLE__)
	static std::once_flag s_onceFlag;
	static std::filesystem::path s_runtimeDir;
	std::call_once(s_onceFlag,
				   []()
				   {
					   const AppleRuntime runtime= locateAppleRuntime();
					   if (!runtime.pluginDir.empty())
					   {
						   pointGStreamerAtRuntime(runtime);
						   s_runtimeDir= runtime.libraryDir;
					   }
				   });

	outRuntimeDir= s_runtimeDir;
	return !s_runtimeDir.empty();
#else
	outRuntimeDir.clear();
	return true;
#endif
}
}; // namespace GStreamerUtils
