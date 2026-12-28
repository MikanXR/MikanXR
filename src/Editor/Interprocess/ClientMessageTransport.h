// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "InterprocessMessageServerInterface.h"

#include <memory>
#include <string>
#include <vector>

struct ClientRequestFrame
{
	std::string connectionId;
	// One JSON-RPC frame as text
	std::string frame;
};

// One source of client connections. Every method is called on the main thread. A transport's
// own threads only feed the queues the poll methods drain.
class IClientMessageTransport
{
public:
	virtual ~IClientMessageTransport() {}

	virtual bool initialize(bool bAllowRemote)= 0;
	virtual void dispose()= 0;

	// Appends the socket events (connect, disconnect, error, ...) that arrived since the last call
	virtual void pollSocketEvents(std::vector<ClientSocketEvent>& outEvents)= 0;
	// Appends the request frames that arrived since the last call, in the order to dispatch them
	virtual void pollRequestFrames(std::vector<ClientRequestFrame>& outFrames)= 0;

	virtual bool ownsConnection(const std::string& connectionId) const= 0;
	virtual void sendMessageToClient(const std::string& connectionId, const std::string& message)= 0;
	virtual void sendMessageToAllClients(const std::string& message)= 0;

	// Whether this connection may call this method. A refused call never reaches its handler.
	virtual bool isMethodAllowed(const std::string& connectionId, const std::string& method) const= 0;
};
using IClientMessageTransportPtr= std::shared_ptr<IClientMessageTransport>;
