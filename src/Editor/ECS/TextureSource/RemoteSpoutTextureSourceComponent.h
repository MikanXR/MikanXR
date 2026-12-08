#pragma once

#include "IRemoteClientHost.h"
#include "RemoteInvitationTextureSourceComponent.h"

class RemoteSpoutTextureSourceDefinition : public RemoteInvitationTextureSourceDefinition
{
public:
	RemoteSpoutTextureSourceDefinition();
	RemoteSpoutTextureSourceDefinition(MikanTextureSourceID TextureSourceId);
};

// A Spout sender on another machine, sent by MikanTap. The source's invitation is of the
// picture kind. While its client is connected its newest picture is this source's texture.
class RemoteSpoutTextureSourceComponent : public RemoteInvitationTextureSourceComponent
{
public:
	RemoteSpoutTextureSourceComponent(MikanObjectWeakPtr owner);
	virtual ~RemoteSpoutTextureSourceComponent();

	inline RemoteSpoutTextureSourceDefinitionPtr getRemoteSpoutTextureSourceDefinition() const
	{
		return std::static_pointer_cast<RemoteSpoutTextureSourceDefinition>(m_definition);
	}
	virtual void update(float deltaSeconds) override;

	inline static const std::string k_componentClassName= "RemoteSpoutTextureSourceComponent";
	virtual std::string getComponentClassName() const override { return k_componentClassName; }

	// A picture has arrived and is this source's texture
	virtual bool getIsReceiving() const override { return m_colorTexture != nullptr; }

	// Texture Source Interface
	virtual IMkTexturePtr getClientColorSourceTexture(MikanCameraID cameraId,
													  eTextureSourceColorType textureSourceColorType,
													  int64_t frameIndex= -1) const override;

protected:
	virtual eRemoteClientInvitationKind getInvitationKind() const override;
	virtual void onInvitationReleased() override;

private:
	void freeColorTexture();

	// The picture taken from the invitation, whose buffer the next take reuses
	RemoteClientPicture m_stagingPicture;
	IMkTexturePtr m_colorTexture;
};
