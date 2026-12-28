// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "RemoteClientTextureSourceComponent.h"
#include "ClientSourceManager.h"
#include "IEditorWindow.h"
#include "RemoteClientInvitation.h"
#include "RemoteClientService.h"
#include "SharedTextureReader.h"

#include <algorithm>
#include <chrono>
#include <limits>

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

MikanCameraID RemoteClientTextureSourceComponent::getPreviewCameraId() const
{
	const std::string clientId= getConnectedClientId();
	ClientSourceManager* clientSourceManager= getClientSourceManager();
	ClientSourceManager::ClientSource* clientSource= !clientId.empty() && clientSourceManager != nullptr
														 ? clientSourceManager->getFirstClientSourceForClient(clientId)
														 : nullptr;

	return clientSource != nullptr && clientSource->readAccessor != nullptr ? clientSource->readAccessor->getCameraId()
																			: INVALID_MIKAN_ID;
}

RemoteClientPairingReadout RemoteClientTextureSourceComponent::getPairingReadout() const
{
	RemoteClientPairingReadout readout;
	const std::string clientId= getConnectedClientId();
	ClientSourceManager* clientSourceManager= getClientSourceManager();
	ClientSourceManager::ClientSource* clientSource= !clientId.empty() && clientSourceManager != nullptr
														 ? clientSourceManager->getFirstClientSourceForClient(clientId)
														 : nullptr;
	if (clientSource == nullptr)
	{
		return readout;
	}

	if (clientSource->textureQueue != nullptr)
	{
		readout.missedFrames= clientSource->textureQueue->getFrameIndexMissCount();
	}

	if (clientSource->readAccessor != nullptr)
	{
		readout.cameraQueueSize= clientSourceManager->getCameraQueueSize(clientSource->readAccessor->getCameraId());
	}

	if (clientSource->frameLag.hasFrame())
	{
		const auto now= std::chrono::steady_clock::now();

		readout.bIsPaired= true;
		readout.frameLag= clientSource->frameLag.getRecentWorstLagFrames(now);
		readout.neededQueueSize= clientSource->frameLag.getNeededQueueSize(now);
	}

	return readout;
}

// -- IPropertyInterface ----
const std::string RemoteClientTextureSourceComponent::k_isPairedPropertyId= "is_paired";
const std::string RemoteClientTextureSourceComponent::k_frameLagPropertyId= "frame_lag";
const std::string RemoteClientTextureSourceComponent::k_neededQueueSizePropertyId= "needed_queue_size";
const std::string RemoteClientTextureSourceComponent::k_cameraQueueSizePropertyId= "camera_queue_size";
const std::string RemoteClientTextureSourceComponent::k_missedFramesPropertyId= "missed_frames";

void RemoteClientTextureSourceComponent::getPropertyDescriptors(std::vector<PropertyDescriptorConstPtr>& outDescriptors)
{
	RemoteInvitationTextureSourceComponent::getPropertyDescriptors(outDescriptors);

	// The pairing as it stands this tick, which means nothing to a client application. The
	// panel draws it from the invitation's rows.
	const auto addReadout= [&outDescriptors](const std::string& propertyId, MikanVariantType type)
	{
		outDescriptors.push_back(
			std::make_shared<PropertyDescriptor>(propertyId, type)->setReadOnly()->setClientAPIHidden()->setUIHidden());
	};

	addReadout(k_isPairedPropertyId, MikanVariantType::BOOL);
	addReadout(k_frameLagPropertyId, MikanVariantType::INT);
	addReadout(k_neededQueueSizePropertyId, MikanVariantType::INT);
	addReadout(k_cameraQueueSizePropertyId, MikanVariantType::INT);
	addReadout(k_missedFramesPropertyId, MikanVariantType::INT);
}

bool RemoteClientTextureSourceComponent::getPropertyValue(const std::string& propertyName, MikanVariant& outValue) const
{
	if (propertyName == k_isPairedPropertyId)
	{
		outValue= getPairingReadout().bIsPaired;
	}
	else if (propertyName == k_frameLagPropertyId)
	{
		outValue= getPairingReadout().frameLag;
	}
	else if (propertyName == k_neededQueueSizePropertyId)
	{
		outValue= getPairingReadout().neededQueueSize;
	}
	else if (propertyName == k_cameraQueueSizePropertyId)
	{
		outValue= getPairingReadout().cameraQueueSize;
	}
	else if (propertyName == k_missedFramesPropertyId)
	{
		outValue= (int)std::min<uint64_t>(getPairingReadout().missedFrames, (uint64_t)std::numeric_limits<int>::max());
	}
	else
	{
		return RemoteInvitationTextureSourceComponent::getPropertyValue(propertyName, outValue);
	}

	return true;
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
