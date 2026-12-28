// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "IMikanModule.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// Remote clients: clients on other machines whose messages and pictures reach
// the editor over a peer connection set up through a relay lobby, in place of the
// websocket and a shared texture. The module that implements this owns the
// networking and the video decoding. The editor sees messages as text and
// pictures as RGBA bytes.
//
// Each remote client has an invitation: a lobby the editor opens, whose code the
// person at the other end types to join. One invitation serves one client.
//
// Every call is made from the editor's main thread. The implementation owns
// whatever threads it starts and calls nothing back: the editor asks.

using RemoteClientInvitationId= int;
constexpr RemoteClientInvitationId k_invalidRemoteClientInvitationId= -1;

enum class eRemoteClientState
{
	// The lobby is being created
	opening,
	// The lobby is open and its code can be given out
	waitingForClient,
	// A client has joined and waits to be accepted or rejected
	clientWaiting,
	// Accepted, and the connection is being set up
	connecting,
	connected,
	// Over. RemoteClientStatus::endReason says why. The invitation stays readable
	// until it is closed.
	ended,
};

// What an invitation's client sends. A client of the other layout is turned away when it joins.
enum class eRemoteClientStreamLayout
{
	// One picture with color and alpha
	picture,
	// A Mikan client's frame: color, depth and shadow
	client,
};

struct RemoteClientSettings
{
	eRemoteClientStreamLayout streamLayout= eRemoteClientStreamLayout::picture;
	// The relay lobbies are opened on, such as wss://relay.mikanxr.org
	std::string relayUrl;
	// Take only a relayed path. For testing the relay.
	bool bForceRelay= false;
	// The most the client's video may use
	int maxBitrateKbps= 8000;
	// What the client sees this editor called
	std::string hostName;
	// 64 hexadecimal characters the inviter keeps and shows no one. With one, the relay
	// holds the lobby's code for it between one invitation and the next. Empty for a code
	// that is new each time.
	std::string holdSecret;
	// The code the relay last held for the secret, to open the lobby under again. Empty the
	// first time. A code no longer held is replaced by a new one, which the status tells.
	std::string heldCode;
};

struct RemoteClientStatus
{
	eRemoteClientState state= eRemoteClientState::opening;
	std::string endReason;
	// The code the client joins with. Empty until the lobby is open.
	std::string lobbyCode;
	// True once the lobby is open and the relay holds its code for the secret it was
	// opened with, so the next invitation under that secret has the same code
	bool bIsCodeHeld= false;
	// What the client called itself. Empty until one has joined.
	std::string clientName;
	// True when the stream crosses a relay, false on a direct path
	bool bIsRelayed= false;
	std::string remoteAddress;
	double roundTripMs= 0.0;
	int targetBitrateKbps= 0;
	int actualBitrateKbps= 0;
	// True while the bitrate sits at its floor, so the link is too slow to use
	bool bIsLinkTooSlow= false;
	uint32_t pictureWidth= 0;
	uint32_t pictureHeight= 0;
	uint64_t framesReceived= 0;
	// Frames that could not be shown: damaged, missing, or waiting on a keyframe
	uint64_t framesUnshowable= 0;
	double decodeMs= 0.0;
	// True once the client's end has said it sends each frame with the index it was published
	// under, so the client can be sent frame events and its frames paired with video frames
	bool bCanPairFrames= false;
};

enum class eRemoteClientEventType
{
	// The status changed. Read it with getStatus.
	statusChanged,
	// The client sent one message. RemoteClientEvent::message holds it.
	messageReceived,
	// The client asked for a file the editor serves. RemoteClientEvent::fileRequestId and
	// filePath hold the request. Answer it with sendFile or refuseFile.
	fileRequested,
};

struct RemoteClientEvent
{
	RemoteClientInvitationId invitationId= k_invalidRemoteClientInvitationId;
	eRemoteClientEventType type= eRemoteClientEventType::statusChanged;
	std::string message;
	std::string fileRequestId;
	std::string filePath;
};

// One picture from a remote client: 8-bit RGBA, first row at the top, rows
// packed with no padding, color sRGB-encoded, alpha as the client sent it.
// A client layout's frame adds depth and shadow at the aux size: depth packed
// across the four bytes of each pixel as the client API packs it, shadow gray
// with full alpha. Both are empty, with an aux size of zero, for the picture
// layout.
struct RemoteClientPicture
{
	std::vector<uint8_t> pixels;
	uint32_t width= 0;
	uint32_t height= 0;
	uint32_t frameIndex= 0;
	std::vector<uint8_t> depthPixels;
	std::vector<uint8_t> shadowPixels;
	uint32_t auxWidth= 0;
	uint32_t auxHeight= 0;
	// The index the client published the frame under, when its end tells it: the video frame
	// the client rendered it for, or -1 from a client that runs free. frameIndex above is the
	// sender's own count of the pictures it sent.
	bool bHasPublishedIndex= false;
	int64_t publishedIndex= -1;
};

class IRemoteClientHost
{
public:
	virtual ~IRemoteClientHost() {}

	// Opens a lobby for one client. Its code arrives in the status once the
	// lobby is open.
	virtual RemoteClientInvitationId openInvitation(const RemoteClientSettings& settings)= 0;
	// Ends the invitation, and its client's connection if it has one, and forgets it
	virtual void closeInvitation(RemoteClientInvitationId invitationId)= 0;

	// Answers a client in the clientWaiting state. Nothing of a client is taken
	// until it is accepted.
	virtual void acceptClient(RemoteClientInvitationId invitationId)= 0;
	virtual void rejectClient(RemoteClientInvitationId invitationId, const std::string& reason)= 0;

	// Appends what happened since the last call, oldest first
	virtual void pollEvents(std::vector<RemoteClientEvent>& outEvents)= 0;

	virtual bool getStatus(RemoteClientInvitationId invitationId, RemoteClientStatus& outStatus) const= 0;

	// False unless the client is connected
	virtual bool sendMessage(RemoteClientInvitationId invitationId, const std::string& message)= 0;

	// Answer a fileRequested event: the file's bytes, or the reason there is none.
	// False unless the client is connected.
	virtual bool sendFile(RemoteClientInvitationId invitationId, const std::string& requestId,
						  const std::vector<uint8_t>& bytes)= 0;
	virtual bool refuseFile(RemoteClientInvitationId invitationId, const std::string& requestId,
							const std::string& reason)= 0;

	// Copies out the newest picture when it is newer than lastFrameIndex, or
	// whatever is newest with bHasLastFrameIndex false. False, with outPicture
	// untouched, when there is none. Only a picture that arrived whole is ever
	// given: the last good one stands while the stream recovers from a loss.
	virtual bool takeNewestPicture(RemoteClientInvitationId invitationId, bool bHasLastFrameIndex,
								   uint32_t lastFrameIndex, RemoteClientPicture& outPicture)= 0;

	// Moves out the oldest picture not yet taken, so asking until the answer is false gives
	// every picture once, in the order they were sent. Only a few are held, and the oldest is
	// dropped when the caller falls behind. A picture taken here is gone from takeNewestPicture
	// too, which in turn forgets every picture older than the newest.
	virtual bool takeNextPicture(RemoteClientInvitationId invitationId, RemoteClientPicture& outPicture)= 0;
};
using IRemoteClientHostPtr= std::shared_ptr<IRemoteClientHost>;

class IRemoteClientModule : public IMikanModule
{
public:
	IRemoteClientModule()= default;

	virtual IRemoteClientHostPtr createRemoteClientHost()= 0;
};
