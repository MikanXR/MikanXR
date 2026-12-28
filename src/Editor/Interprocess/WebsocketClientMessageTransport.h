// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "ClientMessageTransport.h"

#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace ix
{
class WebSocketServer;
class ConnectionState;
} // namespace ix
using WebSocketServerPtr= std::shared_ptr<ix::WebSocketServer>;
using ConnectionStatePtr= std::shared_ptr<ix::ConnectionState>;
using WebSocketClientConnectionPtr= std::shared_ptr<class WebSocketClientConnection>;

// The websocket server local and LAN clients connect to
class WebsocketClientMessageTransport : public IClientMessageTransport
{
public:
	WebsocketClientMessageTransport();
	virtual ~WebsocketClientMessageTransport();

	bool initialize(bool bAllowRemote) override;
	void dispose() override;

	void pollSocketEvents(std::vector<ClientSocketEvent>& outEvents) override;
	void pollRequestFrames(std::vector<ClientRequestFrame>& outFrames) override;

	bool ownsConnection(const std::string& connectionId) const override;
	void sendMessageToClient(const std::string& connectionId, const std::string& message) override;
	void sendMessageToAllClients(const std::string& message) override;

	bool isMethodAllowed(const std::string& connectionId, const std::string& method) const override { return true; }

protected:
	void getConnectionList(std::vector<WebSocketClientConnectionPtr>& outConnections) const;
	WebSocketClientConnectionPtr findConnection(const std::string& connectionId) const;

private:
	WebSocketServerPtr m_server;
	std::vector<WebSocketClientConnectionPtr> m_connections;
	mutable std::mutex m_connectionsMutex;

	// Round-robin cursor into the connection list, advanced once per pollRequestFrames() so no
	// connection is always answered first.
	size_t m_nextRequestConnectionIndex= 0;
};
