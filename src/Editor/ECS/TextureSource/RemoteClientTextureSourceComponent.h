// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include "RemoteInvitationTextureSourceComponent.h"

class RemoteClientTextureSourceDefinition : public RemoteInvitationTextureSourceDefinition
{
public:
	RemoteClientTextureSourceDefinition();
	RemoteClientTextureSourceDefinition(MikanTextureSourceID TextureSourceId);
};

// How a remote client's frames stand against the video, for sizing the video frame queue
struct RemoteClientPairingReadout
{
	// The client's frames say which video frame they were rendered for, and land under it
	bool bIsPaired= false;
	// The worst count of video frames a frame landed behind the newest queued one, lately. -1
	// when not paired.
	int frameLag= -1;
	// The shortest video frame queue that covers that lag. 0 when not paired.
	int neededQueueSize= 0;
	// The queue the client's camera's video source has. 0 when unknown.
	int cameraQueueSize= 0;
	// Composites that found no frame of the client's for their video frame
	uint64_t missedFrames= 0;
};

// A Mikan client on another machine. The source's invitation is of the client kind: once
// connected the client is a client connection, and the color, depth and shadow it renders
// reach the client sources under the client id it gave, which is not the name its sender goes
// by. This source reads them from there for the camera it is asked about, and holds no texture
// of its own.
class RemoteClientTextureSourceComponent : public RemoteInvitationTextureSourceComponent
{
public:
	RemoteClientTextureSourceComponent(MikanObjectWeakPtr owner);
	virtual ~RemoteClientTextureSourceComponent();

	inline RemoteClientTextureSourceDefinitionPtr getRemoteClientTextureSourceDefinition() const
	{
		return std::static_pointer_cast<RemoteClientTextureSourceDefinition>(m_definition);
	}

	inline static const std::string k_componentClassName= "RemoteClientTextureSourceComponent";
	virtual std::string getComponentClassName() const override { return k_componentClassName; }

	// The connected client's id. Empty until a client is connected and has said who it is.
	std::string getConnectedClientId() const;
	// The client sources hold a color texture for the connected client, for any camera
	virtual bool getIsReceiving() const override;
	// Read for the first camera the connected client renders
	RemoteClientPairingReadout getPairingReadout() const;

	// -- IPropertyInterface ----
	static const std::string k_isPairedPropertyId;
	static const std::string k_frameLagPropertyId;
	static const std::string k_neededQueueSizePropertyId;
	static const std::string k_cameraQueueSizePropertyId;
	static const std::string k_missedFramesPropertyId;

	static void getPropertyDescriptors(std::vector<PropertyDescriptorConstPtr>& outDescriptors);
	virtual bool getPropertyValue(const std::string& propertyName, MikanVariant& outValue) const override;

	// Texture Source Interface
	virtual IMkTexturePtr getClientColorSourceTexture(MikanCameraID cameraId,
													  eTextureSourceColorType textureSourceColorType,
													  int64_t frameIndex= -1) const override;
	virtual IMkTexturePtr getClientDepthSourceTexture(MikanCameraID cameraId,
													  eTextureSourceDepthType textureSourceDepthType,
													  int64_t frameIndex= -1) const override;
	virtual bool getHasDepthAndShadowSources() const override { return true; }
	// The first camera the connected client renders
	virtual MikanCameraID getPreviewCameraId() const override;

protected:
	virtual eRemoteClientInvitationKind getInvitationKind() const override;

private:
	class ClientSourceManager* getClientSourceManager() const;
};
