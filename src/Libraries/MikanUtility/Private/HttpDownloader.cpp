// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

// -- includes -----
#include "HttpDownloader.h"
#include "PathUtils.h"

#include <algorithm>
#include <cstring>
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

/// One POST, performPost below, pulls its body from the source a block at a time. The
/// source fills up to capacity bytes and reports how many, and returns false when it
/// cannot read, which abandons the transfer.
using BlockSource= std::function<bool(char* buffer, size_t capacity, size_t& outLength)>;

// The size of one block of an upload body
constexpr size_t k_uploadBlockBytes= 64 * 1024;

bool isSuccessStatus(int httpStatus) { return httpStatus >= 200 && httpStatus < 300; }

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

// How often a wait on an upload's request checks the cancel flag
constexpr DWORD k_cancelPollMs= 50;

/// An upload's request in WinHTTP's asynchronous mode, whose waits check the cancel flag. WinHTTP
/// does not support closing a synchronous request from another thread, so a cancel could otherwise
/// only land between two blocking calls. Each operation is started after beginOperation, and the
/// status callback signals its end. The destructor closes the request and waits for its last
/// callback, after which WinHTTP touches neither this object nor a buffer the request was given.
class AsyncUploadRequest
{
public:
	enum class Outcome
	{
		Completed,
		Failed,
		Cancelled
	};

	explicit AsyncUploadRequest(const std::atomic<bool>* cancelFlag)
		: m_cancelFlag(cancelFlag)
		, m_operationDone(CreateEventW(nullptr, TRUE, FALSE, nullptr))
		, m_handleClosed(CreateEventW(nullptr, TRUE, FALSE, nullptr))
	{
	}

	~AsyncUploadRequest()
	{
		if (m_request != nullptr && !m_bClosed)
		{
			WinHttpCloseHandle(m_request);
		}
		if (m_bCallbackInstalled)
		{
			WaitForSingleObject(m_handleClosed, INFINITE);
		}

		if (m_operationDone != nullptr)
			CloseHandle(m_operationDone);
		if (m_handleClosed != nullptr)
			CloseHandle(m_handleClosed);
	}

	AsyncUploadRequest(const AsyncUploadRequest&)= delete;
	AsyncUploadRequest& operator=(const AsyncUploadRequest&)= delete;

	// Takes ownership of the request and installs the status callback. On false the error is the
	// last error, and the request is closed when this goes away, with no callback to wait for.
	bool attach(HINTERNET request, DWORD& outError)
	{
		m_request= request;

		if (m_operationDone == nullptr || m_handleClosed == nullptr)
		{
			outError= ERROR_NOT_ENOUGH_MEMORY;
			return false;
		}

		DWORD_PTR context= (DWORD_PTR)this;
		if (!WinHttpSetOption(m_request, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof(context)))
		{
			outError= GetLastError();
			return false;
		}

		if (WinHttpSetStatusCallback(m_request, &AsyncUploadRequest::onStatus,
									 WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES, 0)
			== WINHTTP_INVALID_STATUS_CALLBACK)
		{
			outError= GetLastError();
			return false;
		}

		m_bCallbackInstalled= true;
		return true;
	}

	HINTERNET get() const { return m_request; }
	DWORD_PTR getContext() const { return (DWORD_PTR)this; }

	// Starts an operation with start, which returns the WinHTTP call's result, and waits for its
	// callback. Completed gives the byte count the operation reports, and Failed the error.
	template <typename t_start_function>
	Outcome run(const t_start_function& start, DWORD& outValue, DWORD& outError)
	{
		outValue= 0;
		outError= 0;

		// Set before the call, since the callback can run on this thread before the call returns
		ResetEvent(m_operationDone);
		if (!start())
		{
			outError= GetLastError();
			return Outcome::Failed;
		}

		for (;;)
		{
			const DWORD waitResult= WaitForSingleObject(m_operationDone, k_cancelPollMs);
			if (waitResult == WAIT_OBJECT_0)
			{
				outValue= m_value;
				outError= m_error;
				return m_bFailed ? Outcome::Failed : Outcome::Completed;
			}
			if (waitResult != WAIT_TIMEOUT)
			{
				outError= GetLastError();
				return Outcome::Failed;
			}

			if (m_cancelFlag != nullptr && m_cancelFlag->load())
			{
				// Ends the operation under way, which reports its cancel before the handle's last callback
				m_bClosed= true;
				WinHttpCloseHandle(m_request);
				return Outcome::Cancelled;
			}
		}
	}

private:
	static void CALLBACK onStatus(HINTERNET, DWORD_PTR context, DWORD status, LPVOID info, DWORD infoLength)
	{
		AsyncUploadRequest* self= reinterpret_cast<AsyncUploadRequest*>(context);
		if (self == nullptr)
			return;

		switch (status)
		{
		case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
		case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE:
			self->signalOperation(false, 0, 0);
			break;
		case WINHTTP_CALLBACK_STATUS_WRITE_COMPLETE:
		case WINHTTP_CALLBACK_STATUS_DATA_AVAILABLE:
			self->signalOperation(false, *static_cast<const DWORD*>(info), 0);
			break;
		case WINHTTP_CALLBACK_STATUS_READ_COMPLETE:
			self->signalOperation(false, infoLength, 0);
			break;
		case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR:
			self->signalOperation(true, 0, static_cast<const WINHTTP_ASYNC_RESULT*>(info)->dwError);
			break;
		case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING:
			// The last touch of this object, which its destructor is waiting for
			SetEvent(self->m_handleClosed);
			break;
		default:
			break;
		}
	}

	void signalOperation(bool bFailed, DWORD value, DWORD error)
	{
		m_bFailed= bFailed;
		m_value= value;
		m_error= error;
		SetEvent(m_operationDone);
	}

	const std::atomic<bool>* m_cancelFlag= nullptr;
	HINTERNET m_request= nullptr;
	HANDLE m_operationDone= nullptr;
	HANDLE m_handleClosed= nullptr;
	bool m_bCallbackInstalled= false;
	bool m_bClosed= false;

	// What the operation's callback reported, read once its event is set
	bool m_bFailed= false;
	DWORD m_value= 0;
	DWORD m_error= 0;
};

HttpDownloader::Result performPost(const std::string& url, uint64_t totalBytes, const BlockSource& source,
								   const HttpDownloader::UploadProgressCallback& progressCallback,
								   const std::atomic<bool>* cancelFlag)
{
	HttpDownloader::Result result;

	const auto bIsCancelled= [cancelFlag]() { return cancelFlag != nullptr && cancelFlag->load(); };

	// An upload goes to the editor's own HTTP server as often as anywhere, so plain http
	// and an explicit port are accepted, which WinHttpCrackUrl separates out
	const std::wstring wideUrl= widenAscii(url);
	URL_COMPONENTS components= {};
	components.dwStructSize= sizeof(components);
	components.dwHostNameLength= (DWORD)-1;
	components.dwUrlPathLength= (DWORD)-1;
	components.dwExtraInfoLength= (DWORD)-1;
	if (!WinHttpCrackUrl(wideUrl.c_str(), (DWORD)wideUrl.size(), 0, &components)
		|| (components.nScheme != INTERNET_SCHEME_HTTP && components.nScheme != INTERNET_SCHEME_HTTPS)
		|| components.dwHostNameLength == 0)
	{
		result.errorMessage= "not an http or https URL: " + url;
		return result;
	}

	const std::wstring host(components.lpszHostName, components.dwHostNameLength);
	std::wstring path(components.lpszUrlPath, components.dwUrlPathLength);
	path.append(components.lpszExtraInfo, components.dwExtraInfoLength);
	if (path.empty())
		path= L"/";
	const bool bSecure= components.nScheme == INTERNET_SCHEME_HTTPS;

	ScopedInternetHandle session(WinHttpOpen(L"MikanXR/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
											 WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC));
	if (!session)
	{
		result.errorMessage= "WinHttpOpen failed (" + std::to_string(GetLastError()) + ")";
		return result;
	}
	WinHttpSetTimeouts(session.get(), k_connectTimeoutMs, k_connectTimeoutMs, k_sendTimeoutMs, k_receiveTimeoutMs);

	ScopedInternetHandle connection(WinHttpConnect(session.get(), host.c_str(), components.nPort, 0));
	if (!connection)
	{
		result.errorMessage= "WinHttpConnect failed (" + std::to_string(GetLastError()) + ")";
		return result;
	}

	// The buffer a write or read is given has to outlive the request, which the request's
	// destructor waits out, so it is declared first
	std::vector<char> buffer(k_uploadBlockBytes);
	AsyncUploadRequest request(cancelFlag);

	HINTERNET requestHandle= WinHttpOpenRequest(connection.get(), L"POST", path.c_str(), nullptr, WINHTTP_NO_REFERER,
												WINHTTP_DEFAULT_ACCEPT_TYPES, bSecure ? WINHTTP_FLAG_SECURE : 0);
	if (requestHandle == nullptr)
	{
		result.errorMessage= "WinHttpOpenRequest failed (" + std::to_string(GetLastError()) + ")";
		return result;
	}

	DWORD attachError= 0;
	if (!request.attach(requestHandle, attachError))
	{
		result.errorMessage= "WinHttpOpenRequest failed (" + std::to_string(attachError) + ")";
		return result;
	}

	// A redirect would resend the body somewhere the caller did not name
	DWORD redirectPolicy= WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
	WinHttpSetOption(request.get(), WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));

	// Runs one asynchronous operation. False when it failed, with the error message set from
	// failureText, or when it was cancelled.
	const auto runOperation= [&request, &result](const char* failureText, const auto& start, DWORD& outValue) -> bool
	{
		DWORD error= 0;
		const AsyncUploadRequest::Outcome outcome= request.run(start, outValue, error);
		if (outcome == AsyncUploadRequest::Outcome::Cancelled)
		{
			result.bCancelled= true;
			return false;
		}
		if (outcome == AsyncUploadRequest::Outcome::Failed)
		{
			result.errorMessage= std::string(failureText) + " (" + std::to_string(error) + ")";
			return false;
		}

		return true;
	};

	// WinHTTP writes the Content-Length itself from a total that fits a DWORD. A larger
	// body names its length in a header of its own.
	std::wstring headers= L"Content-Type: application/octet-stream\r\n";
	DWORD totalLengthArg= (DWORD)totalBytes;
	if (totalBytes > (uint64_t)MAXDWORD)
	{
		headers+= L"Content-Length: " + std::to_wstring(totalBytes) + L"\r\n";
		totalLengthArg= WINHTTP_IGNORE_REQUEST_TOTAL_LENGTH;
	}

	DWORD operationValue= 0;
	if (!runOperation(
			"request failed",
			[&]()
			{
				return WinHttpSendRequest(request.get(), headers.c_str(), (DWORD)-1L, WINHTTP_NO_REQUEST_DATA, 0,
										  totalLengthArg, request.getContext());
			},
			operationValue))
	{
		return result;
	}

	while (result.sentBytes < totalBytes)
	{
		if (bIsCancelled())
		{
			result.bCancelled= true;
			return result;
		}

		const size_t capacity= (size_t)std::min<uint64_t>(buffer.size(), totalBytes - result.sentBytes);
		size_t blockLength= 0;
		if (!source(buffer.data(), capacity, blockLength) || blockLength == 0)
		{
			result.errorMessage= "could not read the body to send";
			return result;
		}

		DWORD bytesWritten= 0;
		if (!runOperation(
				"send failed", [&]()
				{ return WinHttpWriteData(request.get(), buffer.data(), (DWORD)blockLength, nullptr); }, bytesWritten))
		{
			return result;
		}
		if (bytesWritten != blockLength)
		{
			result.errorMessage= "send failed (" + std::to_string(GetLastError()) + ")";
			return result;
		}

		result.sentBytes+= bytesWritten;

		if (progressCallback && !progressCallback(result.sentBytes, totalBytes))
		{
			result.bCancelled= true;
			return result;
		}
	}

	if (!runOperation("no reply", [&]() { return WinHttpReceiveResponse(request.get(), nullptr); }, operationValue))
	{
		return result;
	}

	DWORD statusCode= 0;
	DWORD statusCodeSize= sizeof(statusCode);
	WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
						WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusCodeSize, WINHTTP_NO_HEADER_INDEX);
	result.httpStatus= (int)statusCode;

	for (;;)
	{
		DWORD bytesAvailable= 0;
		if (!runOperation(
				"reply read stalled", [&]() { return WinHttpQueryDataAvailable(request.get(), nullptr); },
				bytesAvailable))
		{
			return result;
		}
		if (bytesAvailable == 0)
			break;

		if (buffer.size() < bytesAvailable)
			buffer.resize(bytesAvailable);

		DWORD bytesRead= 0;
		if (!runOperation(
				"reply read failed",
				[&]() { return WinHttpReadData(request.get(), buffer.data(), bytesAvailable, nullptr); }, bytesRead))
		{
			return result;
		}
		if (bytesRead == 0)
			break;

		result.responseBody.append(buffer.data(), bytesRead);
		result.receivedBytes+= bytesRead;
	}

	if (!isSuccessStatus(result.httpStatus))
	{
		result.errorMessage= "HTTP " + std::to_string(statusCode);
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

/// What the libcurl callbacks of one upload share
struct CurlUpload
{
	const BlockSource* source= nullptr;
	const HttpDownloader::UploadProgressCallback* progressCallback= nullptr;
	const std::atomic<bool>* cancelFlag= nullptr;
	HttpDownloader::Result* result= nullptr;
	uint64_t totalBytes= 0;

	bool isCancelled() const { return cancelFlag != nullptr && cancelFlag->load(); }
};

size_t onCurlUploadRead(char* buffer, size_t size, size_t count, void* userData)
{
	CurlUpload* upload= static_cast<CurlUpload*>(userData);
	HttpDownloader::Result* result= upload->result;

	if (upload->isCancelled())
	{
		result->bCancelled= true;
		return CURL_READFUNC_ABORT;
	}

	const uint64_t remaining= upload->totalBytes - result->sentBytes;
	const size_t capacity= (size_t)std::min<uint64_t>(size * count, remaining);
	if (capacity == 0)
		return 0;

	size_t blockLength= 0;
	if (!(*upload->source)(buffer, capacity, blockLength) || blockLength == 0)
	{
		result->errorMessage= "could not read the body to send";
		return CURL_READFUNC_ABORT;
	}

	result->sentBytes+= blockLength;

	if (*upload->progressCallback && !(*upload->progressCallback)(result->sentBytes, upload->totalBytes))
	{
		result->bCancelled= true;
		return CURL_READFUNC_ABORT;
	}

	return blockLength;
}

size_t onCurlUploadReply(char* data, size_t size, size_t count, void* userData)
{
	CurlUpload* upload= static_cast<CurlUpload*>(userData);
	const size_t length= size * count;

	upload->result->responseBody.append(data, length);
	upload->result->receivedBytes+= length;

	return length;
}

int onCurlUploadTransferInfo(void* userData, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
	CurlUpload* upload= static_cast<CurlUpload*>(userData);
	if (upload->isCancelled())
	{
		upload->result->bCancelled= true;
		return 1;
	}

	return 0;
}

HttpDownloader::Result performPost(const std::string& url, uint64_t totalBytes, const BlockSource& source,
								   const HttpDownloader::UploadProgressCallback& progressCallback,
								   const std::atomic<bool>* cancelFlag)
{
	HttpDownloader::Result result;

	if (url.compare(0, 7, "http://") != 0 && url.compare(0, 8, "https://") != 0)
	{
		result.errorMessage= "not an http or https URL: " + url;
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

	CurlUpload upload;
	upload.source= &source;
	upload.progressCallback= &progressCallback;
	upload.cancelFlag= cancelFlag;
	upload.result= &result;
	upload.totalBytes= totalBytes;

	// An empty Expect drops the 100-continue handshake, which not every server answers
	curl_slist* headers= nullptr;
	headers= curl_slist_append(headers, "Content-Type: application/octet-stream");
	headers= curl_slist_append(headers, "Expect:");

	curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
	curl_easy_setopt(curl, CURLOPT_USERAGENT, "MikanXR/1.0");
	curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
	curl_easy_setopt(curl, CURLOPT_POST, 1L);
	curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)totalBytes);
	curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
	curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, (long)k_connectTimeoutMs);
	curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
	curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, (long)(k_receiveTimeoutMs / 1000));
	curl_easy_setopt(curl, CURLOPT_READFUNCTION, onCurlUploadRead);
	curl_easy_setopt(curl, CURLOPT_READDATA, &upload);
	curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, onCurlUploadReply);
	curl_easy_setopt(curl, CURLOPT_WRITEDATA, &upload);
	curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, onCurlUploadTransferInfo);
	curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &upload);
	curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);

	const CURLcode code= curl_easy_perform(curl);

	long statusCode= 0;
	curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &statusCode);
	result.httpStatus= (int)statusCode;
	curl_easy_cleanup(curl);
	curl_slist_free_all(headers);

	// A cancel or a failed read aborted the transfer from a callback, and has already said why
	if (result.bCancelled || !result.errorMessage.empty())
	{
		return result;
	}

	if (code != CURLE_OK)
	{
		result.errorMessage= std::string("request failed (") + curl_easy_strerror(code) + ")";
		return result;
	}

	if (!isSuccessStatus(result.httpStatus))
	{
		result.errorMessage= "HTTP " + std::to_string(statusCode);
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

Result uploadFile(const std::string& url, const std::filesystem::path& filePath,
				  const UploadProgressCallback& progressCallback, const std::atomic<bool>* cancelFlag)
{
	Result result;

	std::error_code ec;
	const uintmax_t fileSize= std::filesystem::file_size(filePath, ec);
	if (ec)
	{
		result.errorMessage= "could not read the size of " + PathUtils::pathToUtf8(filePath) + ": " + ec.message();
		return result;
	}

	std::ifstream in(filePath, std::ios::binary);
	if (!in)
	{
		result.errorMessage= "could not open " + PathUtils::pathToUtf8(filePath) + " for reading";
		return result;
	}

	const auto source= [&in](char* buffer, size_t capacity, size_t& outLength) -> bool
	{
		in.read(buffer, (std::streamsize)capacity);
		outLength= (size_t)in.gcount();
		return outLength > 0;
	};

	return performPost(url, (uint64_t)fileSize, source, progressCallback, cancelFlag);
}

Result uploadBytes(const std::string& url, const void* data, uint64_t size,
				   const UploadProgressCallback& progressCallback, const std::atomic<bool>* cancelFlag)
{
	if (data == nullptr && size > 0)
	{
		Result result;
		result.errorMessage= "no body to send";
		return result;
	}

	const char* bytes= static_cast<const char*>(data);
	uint64_t offset= 0;
	const auto source= [bytes, size, &offset](char* buffer, size_t capacity, size_t& outLength) -> bool
	{
		outLength= (size_t)std::min<uint64_t>(capacity, size - offset);
		std::memcpy(buffer, bytes + offset, outLength);
		offset+= outLength;
		return outLength > 0;
	};

	return performPost(url, size, source, progressCallback, cancelFlag);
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
