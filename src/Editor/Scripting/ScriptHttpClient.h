// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace ix
{
struct HttpRequestArgs;
};

// The outgoing HTTP requests of one script state. Requests run one at a time,
// in the order they were made, on a worker thread that starts with the first
// of them. Responses wait until the main thread takes them.
class ScriptHttpClient
{
public:
	struct Response
	{
		int requestId= 0;
		// True for a 2xx status
		bool bSuccess= false;
		// 0 when the server never answered
		int statusCode= 0;
		// The reply's body, or what went wrong when the server never answered
		std::string body;
	};

	ScriptHttpClient();
	// Abandons the request in flight and every queued one
	~ScriptHttpClient();

	ScriptHttpClient(const ScriptHttpClient&)= delete;
	ScriptHttpClient& operator=(const ScriptHttpClient&)= delete;

	// Queue a GET and return the id its response will carry
	int get(const std::string& url);
	// Hand over the responses that arrived since the last call, oldest first
	std::vector<Response> takeResponses();

private:
	struct Request
	{
		int requestId= 0;
		std::string url;
	};

	void workerMain();

	std::thread m_worker;
	std::mutex m_mutex;
	std::condition_variable m_wakeWorker;
	std::deque<Request> m_requests;
	std::vector<Response> m_responses;
	std::shared_ptr<ix::HttpRequestArgs> m_activeRequestArgs;
	int m_nextRequestId= 1;
	bool m_bStopRequested= false;
};
