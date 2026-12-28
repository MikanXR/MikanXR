// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

//-- includes -----
#include <cstddef>
#include <filesystem>
#include <functional>
#include <utility>
#include <vector>

//-- definitions -----
/// Ends an upload's files in order, and ends as failed every file the upload has not reached when it
/// leaves scope, so an upload that throws leaves none of its files held. Header only, with the end
/// call passed in, so it is testable without the client core's private state.
class MikanAvatarUploadRelease
{
public:
	using EndUploadFunction= std::function<void(const std::filesystem::path& filePath, bool bSuccess)>;

	MikanAvatarUploadRelease(std::vector<std::filesystem::path> filePaths, EndUploadFunction endUpload)
		: m_filePaths(std::move(filePaths))
		, m_endUpload(std::move(endUpload))
	{
	}

	~MikanAvatarUploadRelease()
	{
		while (m_nextIndex < m_filePaths.size())
		{
			// A throw here would end the process, so a file that fails to end is left for discardAll
			try
			{
				endNext(false);
			}
			catch (...)
			{
			}
		}
	}

	MikanAvatarUploadRelease(const MikanAvatarUploadRelease&)= delete;
	MikanAvatarUploadRelease& operator=(const MikanAvatarUploadRelease&)= delete;

	// Ends the next file. The index moves first, so a file whose end throws is not ended twice.
	void endNext(bool bSuccess)
	{
		const std::filesystem::path& filePath= m_filePaths[m_nextIndex];
		++m_nextIndex;
		m_endUpload(filePath, bSuccess);
	}

private:
	std::vector<std::filesystem::path> m_filePaths;
	EndUploadFunction m_endUpload;
	size_t m_nextIndex= 0;
};
