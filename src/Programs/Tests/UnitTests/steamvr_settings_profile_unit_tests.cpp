// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

//-- includes -----
#include "unit_test.h"

#include "SteamVRSettingsProfile.h"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

//-- private functions -----
namespace
{
// A folder of its own for one test, emptied first
std::filesystem::path makeTestFolder(const char* testName)
{
	const std::filesystem::path folder=
		std::filesystem::temp_directory_path() / "mikan_steamvr_settings_profile_tests" / testName;
	std::error_code errorCode;
	std::filesystem::remove_all(folder, errorCode);
	std::filesystem::create_directories(folder, errorCode);
	return folder;
}

void writeTextFile(const std::filesystem::path& path, const std::string& text)
{
	std::ofstream stream(path, std::ios::trunc);
	stream << text;
}

std::string readTextFile(const std::filesystem::path& path)
{
	std::ifstream stream(path);
	std::stringstream text;
	text << stream.rdbuf();
	return text.str();
}

// What a person with a headset might have: settings of their own, and none of MikanXR's
const char* k_userSettings= R"({
   "steamvr" : {
      "lastVersionNotice" : "2.18.4",
      "supersampleScale" : 1.5
   },
   "userinterface" : {
      "StatusAlwaysOnTop" : false
   }
})";
} // namespace

static bool steamvr_settings_profile_test_missing_file()
{
	UNIT_TEST_BEGIN("applying where there is no file writes one, with nothing to back up")

	const std::filesystem::path settingsPath= makeTestFolder("missing_file") / "steamvr.vrsettings";
	SteamVRSettingsProfile profile(settingsPath);
	std::string error;

	success&= UNIT_TEST_CHECK(!profile.isTrackingProfileApplied());

	success&= UNIT_TEST_CHECK(profile.applyTrackingProfile(error));
	success&= UNIT_TEST_CHECK(profile.isTrackingProfileApplied());
	success&= UNIT_TEST_CHECK(std::filesystem::exists(settingsPath));
	success&= UNIT_TEST_CHECK(!std::filesystem::exists(profile.getBackupFilePath()));

	UNIT_TEST_COMPLETE()
}

static bool steamvr_settings_profile_test_merge_and_backup()
{
	UNIT_TEST_BEGIN("applying keeps a person's other settings, and leaves a copy of their file as it was")

	const std::filesystem::path settingsPath= makeTestFolder("merge_and_backup") / "steamvr.vrsettings";
	writeTextFile(settingsPath, k_userSettings);
	SteamVRSettingsProfile profile(settingsPath);
	std::string error;

	success&= UNIT_TEST_CHECK(!profile.isTrackingProfileApplied());
	success&= UNIT_TEST_CHECK(profile.applyTrackingProfile(error));
	success&= UNIT_TEST_CHECK(profile.isTrackingProfileApplied());

	const std::string applied= readTextFile(settingsPath);
	success&= UNIT_TEST_CHECK(applied.find("supersampleScale") != std::string::npos);
	success&= UNIT_TEST_CHECK(applied.find("StatusAlwaysOnTop") != std::string::npos);
	success&= UNIT_TEST_CHECK(applied.find("driver_null") != std::string::npos);
	success&= UNIT_TEST_CHECK(readTextFile(profile.getBackupFilePath()) == k_userSettings);

	UNIT_TEST_COMPLETE()
}

static bool steamvr_settings_profile_test_already_configured()
{
	UNIT_TEST_BEGIN("a file that already holds the four settings is recognized, with other keys in the way")

	const std::filesystem::path settingsPath= makeTestFolder("already_configured") / "steamvr.vrsettings";
	writeTextFile(settingsPath, R"({
   "driver_null" : { "enable" : true, "serialNumber" : "x" },
   "steamvr" : { "activateMultipleDrivers" : true, "forcedDriver" : "null", "requireHmd" : false, "other" : 1 }
})");
	SteamVRSettingsProfile profile(settingsPath);
	success&= UNIT_TEST_CHECK(profile.isTrackingProfileApplied());

	// One of the four set otherwise is enough to need applying
	writeTextFile(settingsPath, R"({
   "driver_null" : { "enable" : true },
   "steamvr" : { "activateMultipleDrivers" : true, "forcedDriver" : "", "requireHmd" : false }
})");
	success&= UNIT_TEST_CHECK(!profile.isTrackingProfileApplied());

	UNIT_TEST_COMPLETE()
}

static bool steamvr_settings_profile_test_copied_back()
{
	UNIT_TEST_BEGIN("a file put back by hand is the person's again, and the next backup is of it")

	const std::filesystem::path settingsPath= makeTestFolder("copied_back") / "steamvr.vrsettings";
	writeTextFile(settingsPath, k_userSettings);
	SteamVRSettingsProfile profile(settingsPath);
	std::string error;

	success&= UNIT_TEST_CHECK(profile.applyTrackingProfile(error));

	// The person goes back to a setup of their own, changed since the first backup
	const std::string laterSettings= R"({ "steamvr" : { "requireHmd" : true, "supersampleScale" : 2.0 } })";
	writeTextFile(settingsPath, laterSettings);
	success&= UNIT_TEST_CHECK(!profile.isTrackingProfileApplied());

	success&= UNIT_TEST_CHECK(profile.applyTrackingProfile(error));
	success&= UNIT_TEST_CHECK(profile.isTrackingProfileApplied());
	success&= UNIT_TEST_CHECK(readTextFile(profile.getBackupFilePath()) == laterSettings);

	UNIT_TEST_COMPLETE()
}

static bool steamvr_settings_profile_test_unreadable_file()
{
	UNIT_TEST_BEGIN("a file that is not JSON is left as it is")

	const std::filesystem::path settingsPath= makeTestFolder("unreadable_file") / "steamvr.vrsettings";
	const std::string garbage= "{ not json";
	writeTextFile(settingsPath, garbage);
	SteamVRSettingsProfile profile(settingsPath);
	std::string error;

	success&= UNIT_TEST_CHECK(!profile.applyTrackingProfile(error));
	success&= UNIT_TEST_CHECK(!error.empty());
	success&= UNIT_TEST_CHECK(readTextFile(settingsPath) == garbage);
	success&= UNIT_TEST_CHECK(!std::filesystem::exists(profile.getBackupFilePath()));

	UNIT_TEST_COMPLETE()
}

//-- public interface -----
bool run_steamvr_settings_profile_unit_tests()
{
	UNIT_TEST_MODULE_BEGIN("steamvr_settings_profile")
	UNIT_TEST_MODULE_CALL_TEST(steamvr_settings_profile_test_missing_file);
	UNIT_TEST_MODULE_CALL_TEST(steamvr_settings_profile_test_merge_and_backup);
	UNIT_TEST_MODULE_CALL_TEST(steamvr_settings_profile_test_already_configured);
	UNIT_TEST_MODULE_CALL_TEST(steamvr_settings_profile_test_copied_back);
	UNIT_TEST_MODULE_CALL_TEST(steamvr_settings_profile_test_unreadable_file);
	UNIT_TEST_MODULE_END()
}
