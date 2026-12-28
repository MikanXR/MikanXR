// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "IRemoteClientHost.h"
#include "SharedTextureReceiver.h"

#include <chrono>
#include <map>
#include <memory>
#include <stdint.h>

// The remote client host, reached through an editor-owned holder. The host's code lives in the
// plugin, so the service empties the holder before the plugin is unloaded, and whatever keeps
// a holder past then finds no host rather than a dangling one.
struct RemoteClientHostHolder
{
	IRemoteClientHostPtr host;
};
using RemoteClientHostHolderPtr= std::shared_ptr<RemoteClientHostHolder>;

// The buffer of a remote client's render target a receiver copies out
enum class eRemoteClientPicturePlane
{
	color,
	depth,
	shadow,
};

// The picture of one invitation taken from the host, shared by the receivers of its client's
// buffers so a frame's color, depth and shadow all come from one picture. A newer picture is
// taken only when every reader has consumed the current one, or none has consumed it yet, so
// the picture never changes between one reader's copy and another's. A picture some readers
// have consumed and others have not is given up after a short hold, so a reader that stops
// consuming does not stop the rest. Once the invitation is closed, or the host is gone, the
// picture is let go.
//
// A client whose end tells the index each frame was published under is read in order: every
// picture is taken once, oldest first, and one that no reader has consumed stands until it is
// consumed or held too long, so none is passed over for a newer one. Any other client is read
// newest first.
class RemoteClientPictureFeed
{
public:
	RemoteClientPictureFeed(RemoteClientHostHolderPtr hostHolder, RemoteClientInvitationId invitationId);

	// Each receiver is a reader from its construction to its destruction
	int addReader();
	void removeReader(int readerId);

	// Whether the invitation is open. The picture is let go when it is not.
	bool isOpen();
	// Takes a newer picture when the rule allows. False while the invitation is not open.
	bool refresh();
	// Whether a picture is held that the reader has not consumed
	bool hasUnconsumedPicture(int readerId) const;
	// The reader has copied the picture, or let it go
	void markConsumed(int readerId);
	const RemoteClientPicture& getPicture() const { return m_picture; }
	// Whether the client's pictures say the index they were published under. False until the
	// first picture that does.
	bool carriesPublishedIndex() const { return m_bCarriesPublishedIndex; }

private:
	bool canTakeNewerPicture() const;
	// Takes the next picture in order, or the newest, into m_picture. False when there is none.
	bool takePicture(IRemoteClientHost& host);
	// The host while the invitation is open, else empty
	IRemoteClientHostPtr getOpenInvitationHost();

	RemoteClientHostHolderPtr m_hostHolder;
	RemoteClientInvitationId m_invitationId= k_invalidRemoteClientInvitationId;

	// The picture taken from the host. Its buffers are reused by the next take.
	RemoteClientPicture m_picture;
	bool m_bHoldsPicture= false;
	// Counts the pictures taken, so each reader's last consumed picture is told from the current one
	uint64_t m_pictureSerial= 0;
	// When the held picture was taken, and the longest it is held for readers yet to consume it
	std::chrono::steady_clock::time_point m_pictureTakenTime;
	static constexpr std::chrono::milliseconds k_longestPictureHold{100};

	// The frame index of the last picture taken, so only a newer one is taken next
	bool m_bHasTakenPicture= false;
	uint32_t m_lastTakenFrameIndex= 0;
	bool m_bCarriesPublishedIndex= false;

	// The serial of the picture each reader last consumed, 0 for none
	std::map<int, uint64_t> m_consumedSerials;
	int m_nextReaderId= 0;
};
using RemoteClientPictureFeedPtr= std::shared_ptr<RemoteClientPictureFeed>;

// One buffer of a remote client's render target: one plane of the feed's picture, copied into
// the texture the accessor asks for. Color is the picture's size, and depth and shadow are its
// aux size, each 8-bit RGBA. A picture that says the index it was published under is announced
// under that index and read as that frame alone. A picture that says none is read whatever
// index a call names. Once the invitation is closed, or the host is gone, every call answers
// false.
class RemoteVideoTextureReceiver : public ISharedTextureReceiver
{
public:
	RemoteVideoTextureReceiver(RemoteClientPictureFeedPtr feed, eRemoteClientPicturePlane plane);
	~RemoteVideoTextureReceiver() override;

	bool getFrameSize(uint32_t& outWidth, uint32_t& outHeight) override;
	bool hasFrame(int64_t frameIndex) override;
	bool receiveFrame(int64_t frameIndex, uint32_t glTextureId) override;
	void discardFrame(int64_t frameIndex) override;
	bool announcesFrames() override;
	bool peekArrivedFrame(int64_t& outFrameIndex) override;

private:
	// The plane's pixels and size in the feed's picture. False when the picture holds no whole plane.
	bool getPlane(const uint8_t*& outPixels, uint32_t& outWidth, uint32_t& outHeight) const;

	RemoteClientPictureFeedPtr m_feed;
	eRemoteClientPicturePlane m_plane= eRemoteClientPicturePlane::color;
	int m_readerId= 0;

	// The size of the last whole plane, which stands while no picture is held
	uint32_t m_lastWidth= 0;
	uint32_t m_lastHeight= 0;
};
