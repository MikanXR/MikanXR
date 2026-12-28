// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "LocalizationRemoteFetcher.h"
#include "HttpDownloader.h"
#include "Logger.h"
#include "MikanProfiler.h"

#include <fstream>

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4244) // conversion from X to Y, possible loss of data
#endif
#include <nlohmann/json.hpp>
#ifdef _MSC_VER
#pragma warning(pop)
#endif

LocalizationRemoteFetcher::LocalizationRemoteFetcher(const std::string& baseUrl, const std::filesystem::path& cacheDir,
													 std::chrono::hours cacheTTL)
	: m_baseUrl(baseUrl)
	, m_cacheDir(cacheDir)
	, m_cacheTTL(cacheTTL)
{
}

LocalizationRemoteFetcher::~LocalizationRemoteFetcher() { cancelFetch(); }

void LocalizationRemoteFetcher::startFetch(std::function<void(bool)> onComplete)
{
	if (m_thread.joinable())
		return;

	m_cancelled= false;
	m_onComplete= onComplete;
	m_thread= std::thread(&LocalizationRemoteFetcher::fetchThread, this);
}

void LocalizationRemoteFetcher::cancelFetch()
{
	m_cancelled= true;
	if (m_thread.joinable())
		m_thread.join();
}

bool LocalizationRemoteFetcher::isCacheFresh() const
{
	const std::filesystem::path manifestPath= m_cacheDir / "manifest.json";
	if (!std::filesystem::exists(manifestPath))
		return false;

	std::error_code ec;
	const auto mtime= std::filesystem::last_write_time(manifestPath, ec);
	if (ec)
		return false;

	const auto age= std::filesystem::file_time_type::clock::now() - mtime;
	return age < m_cacheTTL;
}

bool LocalizationRemoteFetcher::httpGet(const std::string& url, std::string& outBody)
{
	// One attempt: a failed fetch leaves the cache as it was, and the next launch tries again
	const HttpDownloader::Result result= HttpDownloader::downloadToString(url, outBody, &m_cancelled, 0);
	if (!result.bSuccess && !result.bCancelled)
	{
		MIKAN_LOG_WARNING("LocalizationRemoteFetcher::httpGet") << result.errorMessage << " for " << url;
	}

	return result.bSuccess;
}

bool LocalizationRemoteFetcher::fetchManifest(std::vector<std::string>& outFiles)
{
	const std::string manifestUrl= m_baseUrl + "/manifest.json";
	std::string body;
	if (!httpGet(manifestUrl, body))
		return false;

	// Write manifest to cache so its mtime tracks freshness
	const std::filesystem::path manifestPath= m_cacheDir / "manifest.json";
	{
		std::ofstream fileStream(manifestPath, std::ios::binary);

		if (fileStream)
		{
			fileStream << body;
		}
	}

	try
	{
		const nlohmann::json j= nlohmann::json::parse(body);
		for (const auto& file : j.at("files"))
			outFiles.push_back(file.get<std::string>());

		return true;
	}
	catch (const std::exception& e)
	{
		MIKAN_LOG_ERROR("LocalizationRemoteFetcher::fetchManifest") << "Failed to parse manifest JSON: " << e.what();

		return false;
	}
}

bool LocalizationRemoteFetcher::fetchFile(const std::string& filename)
{
	const std::string fileUrl= m_baseUrl + "/" + filename;
	std::string body;
	if (!httpGet(fileUrl, body))
		return false;

	const std::filesystem::path filePath= m_cacheDir / filename;
	std::ofstream out(filePath, std::ios::binary);
	if (!out)
	{
		MIKAN_LOG_ERROR("LocalizationRemoteFetcher::fetchFile") << "Failed to write cache file: " << filePath;
		return false;
	}
	out << body;
	return true;
}

void LocalizationRemoteFetcher::fetchThread()
{
	MIKAN_PROFILE_THREAD("Localization fetch");

	if (isCacheFresh())
	{
		MIKAN_LOG_INFO("LocalizationRemoteFetcher") << "Localization cache is fresh, skipping remote fetch.";
		if (m_onComplete)
			m_onComplete(true);
		return;
	}

	// Ensure cache directory exists
	std::error_code ec;
	std::filesystem::create_directories(m_cacheDir, ec);
	if (ec)
	{
		MIKAN_LOG_ERROR("LocalizationRemoteFetcher") << "Failed to create cache directory: " << ec.message();
		if (m_onComplete)
			m_onComplete(false);
		return;
	}

	// Fetch manifest (also writes it to cache to update mtime)
	std::vector<std::string> files;
	if (!fetchManifest(files))
	{
		MIKAN_LOG_WARNING("LocalizationRemoteFetcher") << "Failed to fetch localization manifest from " << m_baseUrl;
		if (m_onComplete)
			m_onComplete(false);
		return;
	}

	MIKAN_LOG_INFO("LocalizationRemoteFetcher") << "Fetching " << files.size() << " localization file(s) from CDN...";

	bool allSucceeded= true;
	for (const auto& filename : files)
	{
		if (m_cancelled)
			break;

		if (!fetchFile(filename))
		{
			MIKAN_LOG_WARNING("LocalizationRemoteFetcher") << "Failed to fetch: " << filename;
			allSucceeded= false;
		}
		else
		{
			MIKAN_LOG_INFO("LocalizationRemoteFetcher") << "Cached: " << filename;
		}
	}

	if (m_onComplete)
		m_onComplete(allSucceeded && !m_cancelled);
}
