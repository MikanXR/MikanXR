// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "SteamVRSettingsProfile.h"

#include "nlohmann/json.hpp"

#include <cstdlib>
#include <fstream>

namespace
{
const char* k_steamvrSection= "steamvr";
const char* k_requireHmdKey= "requireHmd";
const char* k_forcedDriverKey= "forcedDriver";
const char* k_activateMultipleDriversKey= "activateMultipleDrivers";
const char* k_nullDriverSection= "driver_null";
const char* k_nullDriverEnableKey= "enable";
const char* k_nullDriverName= "null";

// Key order is kept, so applying changes four values and moves nothing
using Json= nlohmann::ordered_json;

bool readJsonFile(const std::filesystem::path& path, Json& outJson)
{
	std::ifstream stream(path);
	if (!stream.is_open())
		return false;

	outJson= Json::parse(stream, nullptr, false);
	return !outJson.is_discarded() && outJson.is_object();
}

bool writeJsonFile(const std::filesystem::path& path, const Json& json)
{
	// Written beside the file and renamed over it, so a failure midway leaves the file whole
	std::filesystem::path temporaryPath= path;
	temporaryPath+= ".mikanxr-tmp";
	{
		std::ofstream stream(temporaryPath, std::ios::trunc);
		if (!stream.is_open())
			return false;

		// Three spaces, which is how SteamVR itself writes the file
		stream << json.dump(3) << "\n";
		if (!stream.good())
			return false;
	}

	std::error_code errorCode;
	std::filesystem::rename(temporaryPath, path, errorCode);
	return !errorCode;
}

// std::getenv, which MSVC flags as unsafe for the buffer it shares. The value is copied at once.
std::string readEnvironmentVariable(const char* name)
{
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4996)
#endif
	const char* value= std::getenv(name);
#if defined(_MSC_VER)
#pragma warning(pop)
#endif
	return value != nullptr ? std::string(value) : std::string();
}

std::filesystem::path findPathRegistryFile()
{
#if defined(_WIN32)
	const std::string localAppData= readEnvironmentVariable("LOCALAPPDATA");
	return !localAppData.empty() ? std::filesystem::path(localAppData) / "openvr" / "openvrpaths.vrpath"
								 : std::filesystem::path();
#else
	const std::string configHome= readEnvironmentVariable("XDG_CONFIG_HOME");
	if (!configHome.empty())
		return std::filesystem::path(configHome) / "openvr" / "openvrpaths.vrpath";

	const std::string home= readEnvironmentVariable("HOME");
	return !home.empty() ? std::filesystem::path(home) / ".config" / "openvr" / "openvrpaths.vrpath"
						 : std::filesystem::path();
#endif
}
} // namespace

SteamVRSettingsProfile::SteamVRSettingsProfile(const std::filesystem::path& settingsFilePath)
	: m_settingsFilePath(settingsFilePath)
	, m_backupFilePath(settingsFilePath)
{
	m_backupFilePath+= ".mikanxr-backup";
}

bool SteamVRSettingsProfile::findSettingsFilePath(std::filesystem::path& outSettingsFilePath)
{
	Json pathRegistry;
	if (!readJsonFile(findPathRegistryFile(), pathRegistry))
		return false;

	const auto configIt= pathRegistry.find("config");
	if (configIt == pathRegistry.end() || !configIt->is_array() || configIt->empty() || !(*configIt)[0].is_string())
		return false;

	outSettingsFilePath= std::filesystem::path((*configIt)[0].get<std::string>()) / "steamvr.vrsettings";
	return true;
}

bool SteamVRSettingsProfile::isTrackingProfileApplied() const
{
	Json settings;
	if (!readJsonFile(m_settingsFilePath, settings))
		return false;

	const Json steamvr= settings.value(k_steamvrSection, Json::object());
	const Json nullDriver= settings.value(k_nullDriverSection, Json::object());
	if (!steamvr.is_object() || !nullDriver.is_object())
		return false;

	// A key that is absent has SteamVR's default, which is the opposite in each case
	return steamvr.value(k_requireHmdKey, Json(true)) == Json(false)
		   && steamvr.value(k_forcedDriverKey, Json("")) == Json(k_nullDriverName)
		   && steamvr.value(k_activateMultipleDriversKey, Json(false)) == Json(true)
		   && nullDriver.value(k_nullDriverEnableKey, Json(false)) == Json(true);
}

bool SteamVRSettingsProfile::applyTrackingProfile(std::string& outError)
{
	std::error_code errorCode;
	const bool bHasSettingsFile= std::filesystem::exists(m_settingsFilePath, errorCode);

	Json settings= Json::object();
	if (bHasSettingsFile && !readJsonFile(m_settingsFilePath, settings))
	{
		// Left alone: a file that does not parse is not one to merge into or to replace
		outError= m_settingsFilePath.string() + " is not a JSON object";
		return false;
	}

	if (bHasSettingsFile)
	{
		std::filesystem::copy_file(m_settingsFilePath, m_backupFilePath,
								   std::filesystem::copy_options::overwrite_existing, errorCode);
		if (errorCode)
		{
			outError= "unable to back up " + m_settingsFilePath.string() + ": " + errorCode.message();
			return false;
		}
	}

	if (!settings[k_steamvrSection].is_object())
		settings[k_steamvrSection]= Json::object();
	if (!settings[k_nullDriverSection].is_object())
		settings[k_nullDriverSection]= Json::object();
	settings[k_steamvrSection][k_requireHmdKey]= false;
	settings[k_steamvrSection][k_forcedDriverKey]= k_nullDriverName;
	settings[k_steamvrSection][k_activateMultipleDriversKey]= true;
	settings[k_nullDriverSection][k_nullDriverEnableKey]= true;

	if (!writeJsonFile(m_settingsFilePath, settings))
	{
		outError= "unable to write " + m_settingsFilePath.string();
		return false;
	}

	return true;
}
