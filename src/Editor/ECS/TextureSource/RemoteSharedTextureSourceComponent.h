// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include "IRemoteClientHost.h"
#include "RemoteInvitationTextureSourceComponent.h"

class RemoteSharedTextureSourceDefinition : public RemoteInvitationTextureSourceDefinition
{
public:
	RemoteSharedTextureSourceDefinition();
	RemoteSharedTextureSourceDefinition(MikanTextureSourceID TextureSourceId);
};

// A shared texture on another machine (a Spout sender, a PipeWire node or a Syphon server),
// sent by MikanTap. The source's invitation is of the picture kind. While its client is
// connected its newest picture is this source's texture.
class RemoteSharedTextureSourceComponent : public RemoteInvitationTextureSourceComponent
{
public:
	RemoteSharedTextureSourceComponent(MikanObjectWeakPtr owner);
	virtual ~RemoteSharedTextureSourceComponent();

	inline RemoteSharedTextureSourceDefinitionPtr getRemoteSharedTextureSourceDefinition() const
	{
		return std::static_pointer_cast<RemoteSharedTextureSourceDefinition>(m_definition);
	}
	virtual void update(float deltaSeconds) override;

	inline static const std::string k_componentClassName= "RemoteSharedTextureSourceComponent";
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
