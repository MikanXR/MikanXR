// -- includes -----
#include "HttpDownloader.h"

#include <fstream>
#include <vector>

#if defined WIN32 || defined _WIN32 || defined WINCE
#include <windows.h>
// winhttp.h has to follow windows.h
#include <winhttp.h>
#else
#include <curl/curl.h>
#include <mutex>
#endif

namespace
{
constexpr int k_connectTimeoutMs= 15000;
constexpr int k_sendTimeoutMs= 15000;
// A large asset arrives over many reads; this is the gap allowed between two
// of them, not a budget for the whole transfer.
constexpr int k_receiveTimeoutMs= 30000;

/// One GET attempt, performGet below, hands each received block to the sink. The
/// sink returns false to abandon the transfer, which is how a write failure stops it.
using BlockSink= std::function<bool(const char* data, size_t length)>;

#if defined WIN32 || defined _WIN32 || defined WINCE
struct UrlParts
{
	std::wstring host;
	std::wstring path;
	bool bValid= false;
};

// URLs are ASCII by construction (anything else is percent-encoded), so a
// widening copy is the whole conversion.
std::wstring widenAscii(const std::string& text) { return std::wstring(text.begin(), text.end()); }

UrlParts parseHttpsUrl(const std::string& url, std::string& outError)
{
	UrlParts parts;

	const std::string httpsPrefix= "https://";
	if (url.compare(0, httpsPrefix.size(), httpsPrefix) != 0)
	{
		outError= "only https URLs are supported: " + url;
		return parts;
	}

	const std::string remainder= url.substr(httpsPrefix.size());
	const size_t slashPos= remainder.find('/');
	const std::string host= (slashPos != std::string::npos) ? remainder.substr(0, slashPos) : remainder;
	const std::string path= (slashPos != std::string::npos) ? remainder.substr(slashPos) : "/";
	if (host.empty())
	{
		outError= "no host in URL: " + url;
		return parts;
	}

	parts.host= widenAscii(host);
	parts.path= widenAscii(path);
	parts.bValid= true;

	return parts;
}

/// Closes a WinHTTP handle when it goes out of scope, so the several early
/// exits below cannot leak one.
class ScopedInternetHandle
{
public:
	explicit ScopedInternetHandle(HINTERNET handle= nullptr)
		: m_handle(handle)
	{
	}
	~ScopedInternetHandle()
	{
		if (m_handle != nullptr)
			WinHttpCloseHandle(m_handle);
	}
	ScopedInternetHandle(const ScopedInternetHandle&)= delete;
	ScopedInternetHandle& operator=(const ScopedInternetHandle&)= delete;

	HINTERNET get() const { return m_handle; }
	explicit operator bool() const { return m_handle != nullptr; }

private:
	HINTERNET m_handle= nullptr;
};

HttpDownloader::Result performGet(const std::string& url, const BlockSink& sink,
								  const HttpDownloader::ProgressCallback& progressCallback,
								  const std::atomic<bool>* cancelFlag)
{
	HttpDownloader::Result result;

	const auto bIsCancelled= [cancelFlag]() { return cancelFlag != nullptr && cancelFlag->load(); };

	std::string parseError;
	const UrlParts parts= parseHttpsUrl(url, parseError);
	if (!parts.bValid)
	{
		result.errorMessage= parseError;
		return result;
	}

	ScopedInternetHandle session(WinHttpOpen(L"MikanXR/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
											 WINHTTP_NO_PROXY_BYPASS, 0));
	if (!session)
	{
		result.errorMessage= "WinHttpOpen failed (" + std::to_string(GetLastError()) + ")";
		return result;
	}
	WinHttpSetTimeouts(session.get(), k_connectTimeoutMs, k_connectTimeoutMs, k_sendTimeoutMs, k_receiveTimeoutMs);

	ScopedInternetHandle connection(WinHttpConnect(session.get(), parts.host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0));
	if (!connection)
	{
		result.errorMessage= "WinHttpConnect failed (" + std::to_string(GetLastError()) + ")";
		return result;
	}

	ScopedInternetHandle request(WinHttpOpenRequest(connection.get(), L"GET", parts.path.c_str(), nullptr,
													WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
													WINHTTP_FLAG_SECURE));
	if (!request)
	{
		result.errorMessage= "WinHttpOpenRequest failed (" + std::to_string(GetLastError()) + ")";
		return result;
	}

	if (!WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, nullptr, 0, 0, 0)
		|| !WinHttpReceiveResponse(request.get(), nullptr))
	{
		result.errorMessage= "request failed (" + std::to_string(GetLastError()) + ")";
		return result;
	}

	DWORD statusCode= 0;
	DWORD statusCodeSize= sizeof(statusCode);
	WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
						WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusCodeSize, WINHTTP_NO_HEADER_INDEX);
	result.httpStatus= (int)statusCode;
	if (statusCode != 200)
	{
		result.errorMessage= "HTTP " + std::to_string(statusCode);
		return result;
	}

	// Absent on a chunked response, which leaves the progress callback with a
	// total of 0 and the caller showing an indeterminate transfer.
	uint64_t totalBytes= 0;
	{
		DWORD contentLength= 0;
		DWORD contentLengthSize= sizeof(contentLength);
		if (WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
								WINHTTP_HEADER_NAME_BY_INDEX, &contentLength, &contentLengthSize,
								WINHTTP_NO_HEADER_INDEX))
		{
			totalBytes= contentLength;
		}
	}

	std::vector<char> buffer;
	for (;;)
	{
		if (bIsCancelled())
		{
			result.bCancelled= true;
			return result;
		}

		DWORD bytesAvailable= 0;
		if (!WinHttpQueryDataAvailable(request.get(), &bytesAvailable))
		{
			result.errorMessage= "read stalled (" + std::to_string(GetLastError()) + ")";
			return result;
		}
		if (bytesAvailable == 0)
			break;

		if (buffer.size() < bytesAvailable)
			buffer.resize(bytesAvailable);

		DWORD bytesRead= 0;
		if (!WinHttpReadData(request.get(), buffer.data(), bytesAvailable, &bytesRead))
		{
			result.errorMessage= "read failed (" + std::to_string(GetLastError()) + ")";
			return result;
		}
		if (bytesRead == 0)
			break;

		if (!sink(buffer.data(), (size_t)bytesRead))
		{
			result.errorMessage= "could not write the received data";
			return result;
		}

		result.receivedBytes+= bytesRead;

		if (progressCallback && !progressCallback(result.receivedBytes, totalBytes))
		{
			result.bCancelled= true;
			return result;
		}
	}

	// A transfer that ends early looks like success to the read loop, so the
	// promised length is the only thing that catches a truncated body.
	if (totalBytes != 0 && result.receivedBytes != totalBytes)
	{
		result.errorMessage=
			"received " + std::to_string(result.receivedBytes) + " of " + std::to_string(totalBytes) + " bytes";
		return result;
	}

	result.bSuccess= true;
	return result;
}
#else
/// What the libcurl callbacks of one transfer share
struct CurlTransfer
{
	CURL* curl= nullptr;
	const BlockSink* sink= nullptr;
	const HttpDownloader::ProgressCallback* progressCallback= nullptr;
	const std::atomic<bool>* cancelFlag= nullptr;
	HttpDownloader::Result* result= nullptr;
	uint64_t totalBytes= 0;

	bool isCancelled() const { return cancelFlag != nullptr && cancelFlag->load(); }
};

// Returning a count other than the one offered makes libcurl abort the transfer
size_t onCurlWrite(char* data, size_t size, size_t count, void* userData)
{
	CurlTransfer* transfer= static_cast<CurlTransfer*>(userData);
	const size_t length= size * count;

	if (transfer->isCancelled())
	{
		transfer->result->bCancelled= true;
		return 0;
	}

	if (!(*transfer->sink)(data, length))
	{
		transfer->result->errorMessage= "could not write the received data";
		return 0;
	}

	transfer->result->receivedBytes+= length;

	// Absent on a chunked response, which leaves the progress callback with a
	// total of 0 and the caller showing an indeterminate transfer.
	curl_off_t contentLength= -1;
	if (curl_easy_getinfo(transfer->curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &contentLength) == CURLE_OK
		&& contentLength > 0)
	{
		transfer->totalBytes= (uint64_t)contentLength;
	}

	if (*transfer->progressCallback
		&& !(*transfer->progressCallback)(transfer->result->receivedBytes, transfer->totalBytes))
	{
		transfer->result->bCancelled= true;
		return 0;
	}

	return length;
}

// Polled by libcurl while it waits, so a cancel lands during a stall as well as
// between blocks. A non-zero return aborts the transfer.
int onCurlTransferInfo(void* userData, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
	CurlTransfer* transfer= static_cast<CurlTransfer*>(userData);
	if (transfer->isCancelled())
	{
		transfer->result->bCancelled= true;
		return 1;
	}

	return 0;
}

HttpDownloader::Result performGet(const std::string& url, const BlockSink& sink,
								  const HttpDownloader::ProgressCallback& progressCallback,
								  const std::atomic<bool>* cancelFlag)
{
	HttpDownloader::Result result;

	const std::string httpsPrefix= "https://";
	if (url.compare(0, httpsPrefix.size(), httpsPrefix) != 0)
	{
		result.errorMessage= "only https URLs are supported: " + url;
		return result;
	}

	static std::once_flag s_curlGlobalInit;
	std::call_once(s_curlGlobalInit, []() { curl_global_init(CURL_GLOBAL_DEFAULT); });

	CURL* curl= curl_easy_init();
	if (curl == nullptr)
	{
		result.errorMessage= "curl_easy_init failed";
		return result;
	}

	CurlTransfer transfer;
	transfer.curl= curl;
	transfer.sink= &sink;
	transfer.progressCallback= &progressCallback;
	transfer.cancelFlag= cancelFlag;
	transfer.result= &result;

	curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
	curl_easy_setopt(curl, CURLOPT_USERAGENT, "MikanXR/1.0");
	curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
	curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
	curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "https");
	// A body is only wanted from a 200, so an error status ends the transfer
	// before its page reaches the sink
	curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
	curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, (long)k_connectTimeoutMs);
	// The gap allowed between two reads: under a byte a second for that long is a stall
	curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
	curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, (long)(k_receiveTimeoutMs / 1000));
	curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, onCurlWrite);
	curl_easy_setopt(curl, CURLOPT_WRITEDATA, &transfer);
	curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, onCurlTransferInfo);
	curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &transfer);
	curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);

	const CURLcode code= curl_easy_perform(curl);

	long statusCode= 0;
	curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &statusCode);
	result.httpStatus= (int)statusCode;
	curl_easy_cleanup(curl);

	// A cancel or a failed write aborted the transfer from a callback, and has
	// already said why
	if (result.bCancelled || !result.errorMessage.empty())
	{
		return result;
	}

	if (statusCode != 0 && statusCode != 200)
	{
		result.errorMessage= "HTTP " + std::to_string(statusCode);
		return result;
	}

	if (code != CURLE_OK)
	{
		result.errorMessage= std::string("request failed (") + curl_easy_strerror(code) + ")";
		return result;
	}

	// A transfer that ends early looks like success, so the promised length is
	// the only thing that catches a truncated body.
	if (transfer.totalBytes != 0 && result.receivedBytes != transfer.totalBytes)
	{
		result.errorMessage= "received " + std::to_string(result.receivedBytes) + " of "
							 + std::to_string(transfer.totalBytes) + " bytes";
		return result;
	}

	result.bSuccess= true;
	return result;
}
#endif // WIN32
} // namespace

namespace HttpDownloader
{
Result downloadToFile(const std::string& url, const std::filesystem::path& destPath,
					  const ProgressCallback& progressCallback, const std::atomic<bool>* cancelFlag, int retryCount)
{
	Result result;

	std::error_code ec;
	std::filesystem::create_directories(destPath.parent_path(), ec);

	// The partial file carries a different name until the transfer completes,
	// so an interrupted download is never mistaken for an installed model.
	std::filesystem::path partialPath= destPath;
	partialPath+= ".part";

	for (int attempt= 0; attempt <= retryCount; ++attempt)
	{
		std::ofstream out(partialPath, std::ios::binary | std::ios::trunc);
		if (!out)
		{
			result.errorMessage= "could not open " + partialPath.string() + " for writing";
			return result;
		}

		const auto sink= [&out](const char* data, size_t length) -> bool
		{
			out.write(data, (std::streamsize)length);
			return (bool)out;
		};

		result= performGet(url, sink, progressCallback, cancelFlag);
		out.close();

		if (result.bSuccess)
		{
			std::filesystem::remove(destPath, ec);
			std::filesystem::rename(partialPath, destPath, ec);
			if (ec)
			{
				result.bSuccess= false;
				result.errorMessage= "could not move " + partialPath.string() + " into place: " + ec.message();
			}
			return result;
		}

		std::filesystem::remove(partialPath, ec);

		// A cancel is a decision, not a failure to retry past.
		if (result.bCancelled)
			return result;
	}

	return result;
}

Result downloadToString(const std::string& url, std::string& outBody, const std::atomic<bool>* cancelFlag,
						int retryCount)
{
	Result result;

	for (int attempt= 0; attempt <= retryCount; ++attempt)
	{
		outBody.clear();

		const auto sink= [&outBody](const char* data, size_t length) -> bool
		{
			outBody.append(data, length);
			return true;
		};

		result= performGet(url, sink, {}, cancelFlag);
		if (result.bSuccess || result.bCancelled)
			return result;
	}

	return result;
}

uint64_t getFreeDiskSpace(const std::filesystem::path& directory)
{
	// The target directory usually does not exist yet, so ask about the
	// nearest ancestor that does.
	std::filesystem::path probe= directory;
	std::error_code ec;
	while (!probe.empty() && !std::filesystem::exists(probe, ec))
	{
		const std::filesystem::path parent= probe.parent_path();
		if (parent == probe)
			break;
		probe= parent;
	}

#if defined WIN32 || defined _WIN32 || defined WINCE
	ULARGE_INTEGER freeBytesAvailable= {};
	if (!GetDiskFreeSpaceExW(probe.wstring().c_str(), &freeBytesAvailable, nullptr, nullptr))
		return 0;

	return (uint64_t)freeBytesAvailable.QuadPart;
#else
	const auto info= std::filesystem::space(probe, ec);
	return ec ? 0 : (uint64_t)info.available;
#endif // WIN32
}
}; // namespace HttpDownloader
