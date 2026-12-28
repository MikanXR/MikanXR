// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "ClientMessageTransport.h"
#include "InterprocessMessageServerInterface.h"

#include <functional>
#include <map>
#include <string>
#include <vector>

// Whether a connection may call a method, asked before its handler runs
using MethodAllowedPredicate= std::function<bool(const std::string& method)>;

// The client message server the editor's handlers register with. It owns the handler maps and
// dispatch, and gathers the connections of every transport added to it.
class InterprocessMessageServerMux : public IInterprocessMessageServer
{
public:
	InterprocessMessageServerMux();
	virtual ~InterprocessMessageServerMux();

	// Transports are added before initialize(), and each keeps its place in the order
	void addTransport(IClientMessageTransportPtr transport);

	bool initialize(bool bAllowRemote) override;
	bool getIsAllowRemote() const override { return m_bAllowRemote; }
	void dispose() override;
	void setSocketEventHandler(const std::string& eventType, SocketEventHandler handler) override;
	void setRequestHandler(const std::string& method, RequestHandler handler) override;
	std::vector<std::string> getRequestHandlerNames() const override;

	void sendMessageToClient(const std::string& connectionId, const std::string& message) override;
	void sendMessageToAllClients(const std::string& message) override;
	void processSocketEvents() override;
	void processRequests() override;

	// Dispatches one JSON-RPC frame from a connection to the handler its method names and
	// returns the reply, empty when there is none: a notification is never answered.
	// A method the predicate refuses is answered as an unknown method and never reaches its
	// handler. An empty predicate allows every method.
	// Separate from any transport so the dispatch rules can be exercised without a connection.
	static std::string dispatchRequestFrame(const std::map<std::string, RequestHandler>& requestHandlers,
											const std::string& connectionId, const std::string& requestFrame,
											const MethodAllowedPredicate& isMethodAllowed= MethodAllowedPredicate());

private:
	std::vector<IClientMessageTransportPtr> m_transports;
	bool m_bAllowRemote= false;
	std::map<std::string, SocketEventHandler> m_socketEventHandlers;
	std::map<std::string, RequestHandler> m_requestHandlers;

	// Round-robin cursor into the transport list, advanced once per processRequests() so no
	// transport is always answered first.
	size_t m_nextRequestTransportIndex= 0;
};
