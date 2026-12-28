// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "IRtpVideoSender.h"
#include "MikanCoreTypes.h"
#include "MikanClientTypes.h"
#include "MikanPropertyTypes.h"
#include "MikanTypeFwd.h"
#include "SharedTextureReader.h"

#include <chrono>
#include <map>
#include <set>
#include <string>

class PropertyNotifyDatabase;
using PropertyNotifyDatabasePtr= std::shared_ptr<class PropertyNotifyDatabase>;

// What one connection is sent of a camera's frames. A connection that takes frame events is sent
// each one. One that takes none, a client rendering on its own clock, is sent the camera's
// properties event in place of a frame event when they changed since the last properties event
// it was sent for that camera, and nothing when they did not. A connection may also be held to
// a pace of frame events for each camera, and is sent nothing for the frames over it.
class ClientCameraEventGate
{
public:
	bool getTakesFrameEvents() const { return m_bTakesFrameEvents; }
	void setTakesFrameEvents(bool bTakesFrameEvents) { m_bTakesFrameEvents= bTakesFrameEvents; }

	// Holds each camera's frame events to one an interval over any stretch of time. A frame
	// may come as much as the slack ahead of its turn, so frames at that pace whose timing
	// wanders all pass. An interval of zero, the default, sends every frame event.
	void setFrameEventPace(std::chrono::microseconds interval, std::chrono::microseconds slack)
	{
		m_frameEventInterval= interval;
		m_frameEventSlack= slack;
	}
	// Whether the camera's frame event at this time goes out, which takes its turn
	bool admitFrameEvent(MikanCameraID cameraId, std::chrono::steady_clock::time_point now);

	// Whether the camera's properties event goes out in place of a frame event. True when it
	// differs from the last one sent for that camera, which it then becomes.
	bool admitPropertiesEvent(MikanCameraID cameraId, const std::string& propertiesEventJson);
	// A properties event the connection was sent, whatever it was sent for
	void notePropertiesEventSent(MikanCameraID cameraId, const std::string& propertiesEventJson);

private:
	bool m_bTakesFrameEvents= true;
	std::map<MikanCameraID, std::string> m_lastPropertiesEvents;
	std::chrono::microseconds m_frameEventInterval{0};
	std::chrono::microseconds m_frameEventSlack{0};
	// When each camera's next frame event is due
	std::map<MikanCameraID, std::chrono::steady_clock::time_point> m_frameEventDueTimes;
};

class MikanClientConnectionState
{
public:
	MikanClientConnectionState(class MikanServer* ownerServer, const std::string& connectionId);
	virtual ~MikanClientConnectionState();

	inline class MikanServer* getOwnerServer() const { return m_ownerServer; }
	inline const std::string& getConnectionId() const { return m_connectionId; }
	inline const struct MikanClientInfo& getMikanClientInfo() const { return m_clientInfo; }
	const char* getClientId() const;
	bool isClientInfoValid() const;
	inline class RenderTargetClientState* getRenderTargetClientState() const { return m_renderTargetClientState; }

	void setMikanClientInfo(const struct MikanClientInfo& clientInfo);
	void clearMikanClientInfo();

	// Event Publishing
	void publishMikanJsonEvent(const std::string& mikanJsonEvent);

	// Camera Events. A connection whose transport delivers a free-running client takes no frame events.
	void setTakesFrameEvents(bool bTakesFrameEvents) { m_cameraEventGate.setTakesFrameEvents(bTakesFrameEvents); }
	bool getTakesFrameEvents() const { return m_cameraEventGate.getTakesFrameEvents(); }
	void setFrameEventPace(std::chrono::microseconds interval, std::chrono::microseconds slack)
	{
		m_cameraEventGate.setFrameEventPace(interval, slack);
	}
	// The frame event, or for a connection that takes none, the camera's properties event when they changed
	void publishCameraNewFrameEvent(MikanCameraID cameraId, const std::string& frameEventJson,
									const std::string& propertiesEventJson);
	void publishCameraNewPropertiesEvent(MikanCameraID cameraId, const std::string& propertiesEventJson);

	// Property Events
	bool setPropertyNotifyMode(const std::string& systemFilter, const std::string& componentFilter,
							   const std::string& propertyFilter, MikanPropertyNotifyMode notifyMode);
	void publishPropertyChangedEvent(const MikanPropertyValue& propertyValue);

	// Video sources this connection asked the editor to watch for the origin marker
	void addAlignmentWatch(MikanVideoSourceID videoSourceId) { m_alignmentWatches.insert(videoSourceId); }
	void removeAlignmentWatch(MikanVideoSourceID videoSourceId) { m_alignmentWatches.erase(videoSourceId); }
	bool hasAlignmentWatch(MikanVideoSourceID videoSourceId) const
	{
		return m_alignmentWatches.count(videoSourceId) > 0;
	}

	// Where this connection receives a compositor's RTP output, keyed by compositor id,
	// INVALID_MIKAN_ID meaning whichever compositor publishes output
	void setReturnFeed(MikanCompositorID compositorId, const RtpDestination& destination)
	{
		m_returnFeeds[compositorId]= destination;
	}
	void clearReturnFeed(MikanCompositorID compositorId) { m_returnFeeds.erase(compositorId); }
	const std::map<MikanCompositorID, RtpDestination>& getReturnFeeds() const { return m_returnFeeds; }

	// Where this connection's render target textures come from in place of a local sender,
	// for a transport that delivers the client's frames itself. Empty for a local client.
	void setTextureReceiverFactory(const SharedTextureReceiverFactory& factory) { m_textureReceiverFactory= factory; }
	const SharedTextureReceiverFactory& getTextureReceiverFactory() const { return m_textureReceiverFactory; }

private:
	class MikanServer* m_ownerServer;
	std::string m_connectionId;
	MikanClientInfo m_clientInfo;
	class RenderTargetClientState* m_renderTargetClientState= nullptr;
	PropertyNotifyDatabasePtr m_propertyNotifyDatabase;
	std::set<MikanVideoSourceID> m_alignmentWatches;
	std::map<MikanCompositorID, RtpDestination> m_returnFeeds;
	SharedTextureReceiverFactory m_textureReceiverFactory;
	ClientCameraEventGate m_cameraEventGate;
};
