// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "MikanUtilityExport.h"

#include <filesystem>

//-- utility methods -----
namespace GStreamerUtils
{
/// Locate the installed GStreamer runtime and make its DLLs loadable by a plugin that
/// links it. On Windows the root comes from GSTREAMER_1_0_ROOT_MINGW_X86_64, then from
/// the MSI's HKLM\SOFTWARE\GStreamer1.0\x86_64 InstallDir, and <root>/bin is prepended
/// to this process's PATH once. On macOS the runtime is the copy in the application bundle,
/// or the one in deps above a build tree, and GStreamer's plugin path, plugin scanner and
/// registry file are pointed at it through the environment. On Linux the system loader
/// finds GStreamer and this returns true. outRuntimeDir receives the directory holding the
/// runtime's libraries (empty when not found, and on Linux).
MIKAN_UTILITY_FUNC(bool) ensureRuntimeLoadable(std::filesystem::path& outRuntimeDir);
}; // namespace GStreamerUtils
