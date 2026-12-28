// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include "MikanCoreTypes.h"
#include "MikanAPITypes.h"
#include "MikanTypeFwd.h"
#include "MikanResponseFuture.h"
#include "JsonSerializer.h"
#include "ReflectionHandles.h"

#include <future>
#include <mutex>
#include <string>

struct MikanRequest;
typedef void* MikanContext;

class MikanRequestManager
{
public:
	MikanRequestManager()= default;

	MikanAPIResult init(MikanContext context);
	// Forgets the context once the core has freed it, so later requests reach the core with none
	void shutdown() { m_context= nullptr; }
	MikanContext getContext() const { return m_context; }

	MikanResponseFuture sendRequest(MikanRequest& request);
	// expectedResponseType is the struct a result is read into, the plain MikanResponse when null
	MikanResponseFuture addResponseHandler(MikanRequestID requestId, MikanAPIResult result,
										   Serialization::StructTypeHandle expectedResponseType= nullptr);
	MikanAPIResult cancelRequest(MikanRequestID requestId);
	// A request the client answers itself, later and possibly from another thread: stamps the request
	// with an id whose future completes when completeLocalRequest is called with that id
	MikanResponseFuture addLocalRequest(MikanRequest& request);
	void completeLocalRequest(MikanRequestID requestId, MikanAPIResult result);

protected:
	static void textResponseHandlerStatic(MikanRequestID requestId, const char* utf8ResponseString, void* userdata);
	void textResponseHander(MikanRequestID requestId, const char* utf8ResponseString);
	MikanResponsePtr parseResponseString(MikanRequestID requestId, const char* utf8ResponseString,
										 Serialization::StructTypeHandle expectedResponseType);

private:
	struct PendingRequest
	{
		MikanRequestID id= INVALID_MIKAN_ID;
		MikanResponsePromise promise;
		// A result carries no type name, so the request records what answers it
		Serialization::StructTypeHandle expectedResponseType= nullptr;
	};
	using PendingRequestPtr= std::shared_ptr<PendingRequest>;
	void insertPendingRequest(MikanRequestManager::PendingRequestPtr pendingRequest);
	PendingRequestPtr removePendingRequest(MikanRequestID requestId);

	MikanContext m_context= nullptr;
	std::map<MikanRequestID, PendingRequestPtr> m_pendingRequests;
	std::mutex m_pending_request_map_mutex;
	MikanRequestID m_nextRequestID= 0;
};
