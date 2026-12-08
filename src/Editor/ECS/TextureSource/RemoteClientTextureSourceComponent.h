#pragma once

#include "RemoteInvitationTextureSourceComponent.h"

class RemoteClientTextureSourceDefinition : public RemoteInvitationTextureSourceDefinition
{
public:
	RemoteClientTextureSourceDefinition();
	RemoteClientTextureSourceDefinition(MikanTextureSourceID TextureSourceId);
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

	// Texture Source Interface
	virtual IMkTexturePtr getClientColorSourceTexture(MikanCameraID cameraId,
													  eTextureSourceColorType textureSourceColorType,
													  int64_t frameIndex= -1) const override;
	virtual IMkTexturePtr getClientDepthSourceTexture(MikanCameraID cameraId,
													  eTextureSourceDepthType textureSourceDepthType,
													  int64_t frameIndex= -1) const override;

protected:
	virtual eRemoteClientInvitationKind getInvitationKind() const override;

private:
	class ClientSourceManager* getClientSourceManager() const;
};
