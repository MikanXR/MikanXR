// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "ScriptHttpClient.h"
#include "MikanProfiler.h"

#include "ixwebsocket/IXHttpClient.h"
#include "ixwebsocket/IXNetSystem.h"

#include <utility>

namespace
{
// A script waits on devices on this machine or the local network, so a server
// that takes longer than this is treated as absent
const int k_connectTimeoutSeconds= 2;
const int k_transferTimeoutSeconds= 5;
} // namespace

ScriptHttpClient::ScriptHttpClient() { ix::initNetSystem(); }

ScriptHttpClient::~ScriptHttpClient()
{
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		m_bStopRequested= true;
		if (m_activeRequestArgs)
			m_activeRequestArgs->cancel= true;
	}
	m_wakeWorker.notify_one();

	if (m_worker.joinable())
		m_worker.join();

	ix::uninitNetSystem();
}

int ScriptHttpClient::get(const std::string& url)
{
	int requestId= 0;
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		requestId= m_nextRequestId++;
		m_requests.push_back({requestId, url});
	}

	if (!m_worker.joinable())
		m_worker= std::thread([this]() { workerMain(); });
	m_wakeWorker.notify_one();

	return requestId;
}

std::vector<ScriptHttpClient::Response> ScriptHttpClient::takeResponses()
{
	std::lock_guard<std::mutex> lock(m_mutex);
	return std::exchange(m_responses, {});
}

void ScriptHttpClient::workerMain()
{
	MIKAN_PROFILE_THREAD("ScriptHttpClient");

	ix::HttpClient client;

	while (true)
	{
		Request request;
		ix::HttpRequestArgsPtr args= client.createRequest();
		args->connectTimeout= k_connectTimeoutSeconds;
		args->transferTimeout= k_transferTimeoutSeconds;
		args->cancel= false;

		{
			std::unique_lock<std::mutex> lock(m_mutex);
			m_wakeWorker.wait(lock, [this]() { return m_bStopRequested || !m_requests.empty(); });
			if (m_bStopRequested)
				return;

			request= m_requests.front();
			m_requests.pop_front();
			m_activeRequestArgs= args;
		}

		const ix::HttpResponsePtr httpResponse= client.get(request.url, args);

		Response response;
		response.requestId= request.requestId;
		response.statusCode= httpResponse->statusCode;
		response.bSuccess= httpResponse->errorCode == ix::HttpErrorCode::Ok && httpResponse->statusCode >= 200
						   && httpResponse->statusCode < 300;
		response.body= httpResponse->errorCode == ix::HttpErrorCode::Ok ? httpResponse->body : httpResponse->errorMsg;

		std::lock_guard<std::mutex> lock(m_mutex);
		m_activeRequestArgs= nullptr;
		m_responses.push_back(std::move(response));
	}
}
