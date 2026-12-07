#pragma once

#include "IRemoteClientHost.h"
#include "SharedTextureReceiver.h"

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

// The color buffer of a remote client's render target: the host's newest picture for one
// invitation, copied into the texture the accessor asks for. A remote client publishes free
// running, so the frame index a call names is not the picture's own and every index is read
// the same. Once the invitation is closed, or the host is gone, every call answers false.
class RemoteVideoTextureReceiver : public ISharedTextureReceiver
{
public:
	RemoteVideoTextureReceiver(RemoteClientHostHolderPtr hostHolder, RemoteClientInvitationId invitationId);

	bool getFrameSize(uint32_t& outWidth, uint32_t& outHeight) override;
	bool hasFrame(int64_t frameIndex) override;
	bool receiveFrame(int64_t frameIndex, uint32_t glTextureId) override;
	void discardFrame(int64_t frameIndex) override;

private:
	// The host while the invitation is still open. Otherwise empty, and the held picture is let go.
	IRemoteClientHostPtr getOpenInvitationHost();

	RemoteClientHostHolderPtr m_hostHolder;
	RemoteClientInvitationId m_invitationId= k_invalidRemoteClientInvitationId;

	// The picture taken from the host and not yet copied. Its buffer is reused by the next take.
	RemoteClientPicture m_heldPicture;
	bool m_bHoldsPicture= false;

	// The frame index of the last picture taken, so only a newer one is taken next
	bool m_bHasTakenPicture= false;
	uint32_t m_lastTakenFrameIndex= 0;

	// The size of the last picture taken, which stands while no picture is held
	uint32_t m_lastWidth= 0;
	uint32_t m_lastHeight= 0;
};
