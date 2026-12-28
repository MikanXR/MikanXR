// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "InterprocessMessageServerMux.h"
#include "JsonRpc.h"
#include "Logger.h"
#include "ServerResponseHelpers.h"

//-- InterprocessMessageServerMux -----
InterprocessMessageServerMux::InterprocessMessageServerMux() {}

InterprocessMessageServerMux::~InterprocessMessageServerMux() {}

void InterprocessMessageServerMux::addTransport(IClientMessageTransportPtr transport)
{
	if (transport)
	{
		m_transports.push_back(transport);
	}
}

bool InterprocessMessageServerMux::initialize(bool bAllowRemote)
{
	bool bSuccess= true;

	m_bAllowRemote= bAllowRemote;

	for (IClientMessageTransportPtr& transport : m_transports)
	{
		if (!transport->initialize(bAllowRemote))
		{
			bSuccess= false;
		}
	}

	return bSuccess;
}

void InterprocessMessageServerMux::dispose()
{
	for (IClientMessageTransportPtr& transport : m_transports)
	{
		transport->dispose();
	}
}

void InterprocessMessageServerMux::setSocketEventHandler(const std::string& eventType, SocketEventHandler handler)
{
	m_socketEventHandlers[eventType]= handler;
}

void InterprocessMessageServerMux::setRequestHandler(const std::string& method, RequestHandler handler)
{
	m_requestHandlers[method]= handler;
}

std::vector<std::string> InterprocessMessageServerMux::getRequestHandlerNames() const
{
	std::vector<std::string> names;
	for (const auto& handler_it : m_requestHandlers)
	{
		names.push_back(handler_it.first);
	}

	return names;
}

void InterprocessMessageServerMux::sendMessageToClient(const std::string& connectionId, const std::string& message)
{
	for (IClientMessageTransportPtr& transport : m_transports)
	{
		if (transport->ownsConnection(connectionId))
		{
			transport->sendMessageToClient(connectionId, message);
			return;
		}
	}
}

void InterprocessMessageServerMux::sendMessageToAllClients(const std::string& message)
{
	for (IClientMessageTransportPtr& transport : m_transports)
	{
		transport->sendMessageToAllClients(message);
	}
}

void InterprocessMessageServerMux::processSocketEvents()
{
	std::vector<ClientSocketEvent> socketEvents;
	for (IClientMessageTransportPtr& transport : m_transports)
	{
		transport->pollSocketEvents(socketEvents);
	}

	for (const ClientSocketEvent& socketEvent : socketEvents)
	{
		auto handler_it= m_socketEventHandlers.find(socketEvent.eventType);
		if (handler_it != m_socketEventHandlers.end())
		{
			handler_it->second(socketEvent);
		}
	}
}

void InterprocessMessageServerMux::processRequests()
{
	if (m_transports.empty())
		return;

	// Start on a different transport each tick so no transport is always answered first
	const size_t transportCount= m_transports.size();
	const size_t startIndex= m_nextRequestTransportIndex % transportCount;
	m_nextRequestTransportIndex= startIndex + 1;

	std::vector<ClientRequestFrame> frames;
	for (size_t offset= 0; offset < transportCount; ++offset)
	{
		IClientMessageTransportPtr transport= m_transports[(startIndex + offset) % transportCount];

		frames.clear();
		transport->pollRequestFrames(frames);

		for (const ClientRequestFrame& frame : frames)
		{
			// NOTE: Connection ID here is a unique ID for the transport's connection on the server
			// and is not the same as the client ID that the client sends to identify itself
			const std::string& connectionId= frame.connectionId;
			auto isMethodAllowed= [&transport, &connectionId](const std::string& method)
			{ return transport->isMethodAllowed(connectionId, method); };

			const std::string reply=
				dispatchRequestFrame(m_requestHandlers, connectionId, frame.frame, isMethodAllowed);

			if (!reply.empty())
			{
				transport->sendMessageToClient(connectionId, reply);
			}
		}
	}
}

std::string InterprocessMessageServerMux::dispatchRequestFrame(
	const std::map<std::string, RequestHandler>& requestHandlers, const std::string& connectionId,
	const std::string& requestFrame, const MethodAllowedPredicate& isMethodAllowed)
{
	JsonRpcFrame frame;
	switch (JsonRpc::parseIncoming(requestFrame, frame))
	{
	case eJsonRpcFrameKind::request:
	case eJsonRpcFrameKind::notification:
		break;
	case eJsonRpcFrameKind::response:
	{
		// The server sends no requests, so there is nothing a response could answer
		MIKAN_LOG_WARNING("processRequest") << "Dropped a response frame: " << requestFrame;
		return std::string();
	}
	default:
	{
		// An unreadable frame is answered even without an id, since it cannot be known to be a
		// notification. The data carries a resultCode like every other error.
		MIKAN_LOG_WARNING("processRequest")
			<< "Invalid JSON-RPC frame (" << frame.error.message << "): " << requestFrame;
		frame.error.data= makeMikanJsonRpcError(MikanAPIResult::MalformedParameters).data;
		return JsonRpc::formatError(frame.errorId, frame.error);
	}
	}

	const JsonRpcRequest& rpcRequest= frame.request;

	ClientRequest request;
	request.connectionId= connectionId;
	request.method= rpcRequest.method;
	request.requestId= rpcRequest.id;

	ClientResponse response;

	// A refused method is answered as an unknown one, so the reply does not reveal that it exists
	if (isMethodAllowed && !isMethodAllowed(rpcRequest.method))
	{
		MIKAN_LOG_WARNING("processRequest") << "Connection " << connectionId << " may not call " << rpcRequest.method;
		writeSimpleJsonResponse(request.requestId, MikanAPIResult::UnknownFunction, response);
		return response.utf8String;
	}

	auto handler_it= requestHandlers.find(rpcRequest.method);
	if (handler_it == requestHandlers.end())
	{
		writeSimpleJsonResponse(request.requestId, MikanAPIResult::UnknownFunction, response);
		return response.utf8String;
	}

	// Params are by name. An empty array is what a client sends for a method with no params.
	if (rpcRequest.params.is_object())
	{
		request.utf8RequestString= rpcRequest.params.dump();
	}
	else if (rpcRequest.params.empty())
	{
		request.utf8RequestString= "{}";
	}
	else
	{
		MIKAN_LOG_WARNING("processRequest") << rpcRequest.method << " was sent positional params";
		writeSimpleJsonResponse(request.requestId, MikanAPIResult::MalformedParameters, response);
		return response.utf8String;
	}

	handler_it->second(request, response);

	if (!rpcRequest.isNotification() && response.utf8String.empty())
	{
		MIKAN_LOG_WARNING("processRequest")
			<< "Request handler for " << rpcRequest.method << " returned empty response, but response expected!";
	}

	return response.utf8String;
}
