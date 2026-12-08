#include "RemoteClientTextureSourceComponent.h"
#include "ClientSourceManager.h"
#include "IEditorWindow.h"
#include "RemoteClientInvitation.h"
#include "RemoteClientService.h"

// -- RemoteClientTextureSourceDefinition ------
RemoteClientTextureSourceDefinition::RemoteClientTextureSourceDefinition()
	: RemoteInvitationTextureSourceDefinition()
{
}

RemoteClientTextureSourceDefinition::RemoteClientTextureSourceDefinition(MikanTextureSourceID textureSourceId)
	: RemoteInvitationTextureSourceDefinition(textureSourceId)
{
}

// -- RemoteClientTextureSourceComponent -----
RemoteClientTextureSourceComponent::RemoteClientTextureSourceComponent(MikanObjectWeakPtr owner)
	: RemoteInvitationTextureSourceComponent(owner)
{
}

RemoteClientTextureSourceComponent::~RemoteClientTextureSourceComponent()= default;

eRemoteClientInvitationKind RemoteClientTextureSourceComponent::getInvitationKind() const
{
	return eRemoteClientInvitationKind::client;
}

std::string RemoteClientTextureSourceComponent::getConnectedClientId() const
{
	RemoteClientService* service= getRemoteClientService();
	if (service != nullptr && hasInvitation() && getInvitationStatus().state == eRemoteClientState::connected)
	{
		return service->getConnectedClientId(getInvitation().getInvitationId());
	}

	return std::string();
}

bool RemoteClientTextureSourceComponent::getIsReceiving() const
{
	return getClientColorSourceTexture(INVALID_MIKAN_ID, eTextureSourceColorType::colorRGBA) != nullptr;
}

ClientSourceManager* RemoteClientTextureSourceComponent::getClientSourceManager() const
{
	IEditorWindow* ownerWindow= getOwnerEditorWindow();
	return ownerWindow != nullptr ? ownerWindow->getClientSourceManager() : nullptr;
}

// -- Texture Source Interface ---
IMkTexturePtr RemoteClientTextureSourceComponent::getClientColorSourceTexture(
	MikanCameraID cameraId, eTextureSourceColorType textureSourceColorType, int64_t frameIndex) const
{
	const std::string clientId= getConnectedClientId();
	auto* clientSourceManager= getClientSourceManager();

	if (!clientId.empty() && clientSourceManager != nullptr)
	{
		return clientSourceManager->getClientColorSourceTexture(clientId, cameraId, textureSourceColorType, frameIndex);
	}

	return IMkTexturePtr();
}

IMkTexturePtr RemoteClientTextureSourceComponent::getClientDepthSourceTexture(
	MikanCameraID cameraId, eTextureSourceDepthType textureSourceDepthType, int64_t frameIndex) const
{
	const std::string clientId= getConnectedClientId();
	auto* clientSourceManager= getClientSourceManager();

	if (!clientId.empty() && clientSourceManager != nullptr)
	{
		return clientSourceManager->getClientDepthSourceTexture(clientId, cameraId, textureSourceDepthType, frameIndex);
	}

	return IMkTexturePtr();
}
