// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include <filesystem>
#include <string>

/// SteamVR's settings file as MikanXR needs it for tracking with no headset, and a copy of
/// the file as the person had it.
///
/// Tracking without a headset needs four settings: no headset required, the null driver
/// forced as the headset, other drivers left active beside it for the trackers, and the null
/// driver switched on. Applying changes those four inside the person's file and leaves
/// everything else in it alone. The file as it was is copied beside it and never put back:
/// going back is the person's to do, by copying it over the file with SteamVR closed.
///
/// SteamVR reads the file when it starts and writes it when it exits, so applying is for
/// when SteamVR is not running.
class SteamVRSettingsProfile
{
public:
	explicit SteamVRSettingsProfile(const std::filesystem::path& settingsFilePath);

	/// Where SteamVR keeps its settings, from OpenVR's path registry. False when the
	/// registry is missing or names no config folder, which is a machine with no SteamVR.
	static bool findSettingsFilePath(std::filesystem::path& outSettingsFilePath);

	const std::filesystem::path& getSettingsFilePath() const { return m_settingsFilePath; }
	const std::filesystem::path& getBackupFilePath() const { return m_backupFilePath; }

	/// Whether the file already holds the four settings
	bool isTrackingProfileApplied() const;

	/// Copies the file as it is to the backup, replacing an older one, and writes the four
	/// settings. A file that lacks them is the person's own, whatever was backed up before.
	bool applyTrackingProfile(std::string& outError);

private:
	std::filesystem::path m_settingsFilePath;
	std::filesystem::path m_backupFilePath;
};
