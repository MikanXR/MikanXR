// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#include "RemoteInvitationTextureSourceComponent.h"
#include "IEditorWindow.h"
#include "Logger.h"
#include "RemoteClientInvitation.h"
#include "RemoteClientService.h"
#include "TextureSourceSettings/AppStage_TextureSourceSettings.h"

#include <algorithm>
#include <cctype>
#include <limits>
#include <random>

namespace
{
// Sent to the client on the other machine, whose language this editor does not know, so it
// stays untranslated like any other protocol text
const char* k_rejectReason= "The editor declined the connection.";

const char* k_noInvitationStateName= "none";

int saturateToInt(uint64_t value) { return (int)std::min<uint64_t>(value, (uint64_t)std::numeric_limits<int>::max()); }

// The relay takes a secret of this many bytes, written as twice as many hexadecimal characters
constexpr size_t k_lobbySecretBytes= 32;

bool isLobbySecret(const std::string& text)
{
	return text.size() == k_lobbySecretBytes * 2
		   && std::all_of(text.begin(), text.end(), [](unsigned char character) { return std::isxdigit(character); });
}

std::string drawLobbySecret()
{
	const char* k_hexDigits= "0123456789abcdef";
	std::random_device device;
	std::string secret;

	for (size_t index= 0; index < k_lobbySecretBytes; index++)
	{
		const unsigned int byte= device() & 0xFF;

		secret+= k_hexDigits[byte >> 4];
		secret+= k_hexDigits[byte & 0x0F];
	}

	return secret;
}
} // namespace

// -- RemoteInvitationTextureSourceDefinition ------
const std::string RemoteInvitationTextureSourceDefinition::k_maxBitrateKbpsPropertyId= "max_bitrate_kbps";
const std::string RemoteInvitationTextureSourceDefinition::k_forceRelayPropertyId= "force_relay";
const std::string RemoteInvitationTextureSourceDefinition::k_keepInvitationOpenPropertyId= "keep_invitation_open";
const std::string RemoteInvitationTextureSourceDefinition::k_heldLobbyCodePropertyId= "held_lobby_code";

RemoteInvitationTextureSourceDefinition::RemoteInvitationTextureSourceDefinition()
	: TextureSourceDefinition()
{
}

RemoteInvitationTextureSourceDefinition::RemoteInvitationTextureSourceDefinition(MikanTextureSourceID textureSourceId)
	: TextureSourceDefinition(textureSourceId)
{
}

configuru::Config RemoteInvitationTextureSourceDefinition::writeToJSON()
{
	configuru::Config pt= TextureSourceDefinition::writeToJSON();

	pt["max_bitrate_kbps"]= m_maxBitrateKbps;
	pt["force_relay"]= m_bForceRelay;
	pt["keep_invitation_open"]= m_bKeepInvitationOpen;
	pt["held_lobby_code"]= m_heldLobbyCode;
	pt["lobby_secret"]= m_lobbySecret;

	return pt;
}

void RemoteInvitationTextureSourceDefinition::readFromJSON(const configuru::Config& pt)
{
	TextureSourceDefinition::readFromJSON(pt);

	m_maxBitrateKbps=
		std::clamp(pt.get_or<int>("max_bitrate_kbps", m_maxBitrateKbps), k_minBitrateKbps, k_maxBitrateKbps);
	m_bForceRelay= pt.get_or<bool>("force_relay", m_bForceRelay);
	m_bKeepInvitationOpen= pt.get_or<bool>("keep_invitation_open", m_bKeepInvitationOpen);
	m_lobbySecret= pt.get_or<std::string>("lobby_secret", std::string());
	m_heldLobbyCode= pt.get_or<std::string>("held_lobby_code", std::string());

	// A code is held for a secret, so one without the other is neither. A secret that is
	// not one is drawn again the next time an invitation is opened.
	if (!isLobbySecret(m_lobbySecret))
	{
		m_lobbySecret.clear();
		m_heldLobbyCode.clear();
	}
}

void RemoteInvitationTextureSourceDefinition::setMaxBitrateKbps(int bitrateKbps)
{
	const int clampedBitrateKbps= std::clamp(bitrateKbps, k_minBitrateKbps, k_maxBitrateKbps);

	if (clampedBitrateKbps != m_maxBitrateKbps)
	{
		m_maxBitrateKbps= clampedBitrateKbps;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_maxBitrateKbpsPropertyId));
	}
}

void RemoteInvitationTextureSourceDefinition::setForceRelay(bool bForceRelay)
{
	if (bForceRelay != m_bForceRelay)
	{
		m_bForceRelay= bForceRelay;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_forceRelayPropertyId));
	}
}

void RemoteInvitationTextureSourceDefinition::setKeepInvitationOpen(bool bKeepInvitationOpen)
{
	if (bKeepInvitationOpen != m_bKeepInvitationOpen)
	{
		m_bKeepInvitationOpen= bKeepInvitationOpen;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_keepInvitationOpenPropertyId));
	}
}

void RemoteInvitationTextureSourceDefinition::setHeldLobbyCode(const std::string& lobbyCode)
{
	if (lobbyCode != m_heldLobbyCode)
	{
		m_heldLobbyCode= lobbyCode;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_heldLobbyCodePropertyId));
	}
}

// The secret changes nothing anyone sees, so drawing it is told to no one. It is saved the
// next time the project is, which the held code's own change sees to once a lobby has opened.
const std::string& RemoteInvitationTextureSourceDefinition::ensureLobbySecret()
{
	if (m_lobbySecret.empty())
	{
		m_lobbySecret= drawLobbySecret();
		m_heldLobbyCode.clear();
	}

	return m_lobbySecret;
}

// -- Standing -----
eRemoteSourceStanding getRemoteSourceStanding(bool bHasInvitation, const RemoteClientStatus& status, bool bIsReceiving)
{
	if (!bHasInvitation)
	{
		return eRemoteSourceStanding::notInvited;
	}

	switch (status.state)
	{
	case eRemoteClientState::opening:
	case eRemoteClientState::waitingForClient:
		return eRemoteSourceStanding::waitingForClient;
	case eRemoteClientState::clientWaiting:
		return eRemoteSourceStanding::clientWaiting;
	case eRemoteClientState::connecting:
		return eRemoteSourceStanding::connecting;
	case eRemoteClientState::connected:
		if (!bIsReceiving)
		{
			return eRemoteSourceStanding::noPicture;
		}
		return status.bIsLinkTooSlow ? eRemoteSourceStanding::linkTooSlow : eRemoteSourceStanding::receiving;
	case eRemoteClientState::ended:
		break;
	}

	return eRemoteSourceStanding::ended;
}

const char* getRemoteSourceStandingName(eRemoteSourceStanding standing)
{
	switch (standing)
	{
	case eRemoteSourceStanding::notInvited:
		return "not_invited";
	case eRemoteSourceStanding::waitingForClient:
		return "waiting_for_client";
	case eRemoteSourceStanding::clientWaiting:
		return "client_waiting";
	case eRemoteSourceStanding::connecting:
		return "connecting";
	case eRemoteSourceStanding::noPicture:
		return "no_picture";
	case eRemoteSourceStanding::linkTooSlow:
		return "link_too_slow";
	case eRemoteSourceStanding::receiving:
		return "receiving";
	case eRemoteSourceStanding::ended:
		break;
	}

	return "ended";
}

// -- RemoteFrameRateMeter -----
void RemoteFrameRateMeter::update(bool bIsConnected, uint64_t framesReceived, float deltaSeconds)
{
	// A count that went backwards is another client's
	if (!bIsConnected || (m_bHasWindow && framesReceived < m_windowStartFrames))
	{
		m_bHasWindow= false;
		m_framesPerSecond= 0.f;
		return;
	}

	if (!m_bHasWindow)
	{
		m_bHasWindow= true;
		m_windowStartFrames= framesReceived;
		m_windowSeconds= 0.f;
		return;
	}

	m_windowSeconds+= deltaSeconds;
	if (m_windowSeconds >= k_windowSeconds)
	{
		m_framesPerSecond= (float)(framesReceived - m_windowStartFrames) / m_windowSeconds;
		m_windowStartFrames= framesReceived;
		m_windowSeconds= 0.f;
	}
}

// -- RemoteInvitationTextureSourceComponent -----
RemoteInvitationTextureSourceComponent::RemoteInvitationTextureSourceComponent(MikanObjectWeakPtr owner)
	: TextureSourceComponent(owner)
	, m_invitation(std::make_unique<RemoteClientInvitation>())
{
	m_bWantsUpdate= true;
}

RemoteInvitationTextureSourceComponent::~RemoteInvitationTextureSourceComponent()= default;

void RemoteInvitationTextureSourceComponent::update(float deltaSeconds)
{
	keepInvitationOpen(deltaSeconds);

	if (m_invitation->hasInvitation())
	{
		m_invitation->refresh();
		rememberHeldCode();
	}

	const RemoteClientStatus& status= m_invitation->getStatus();
	m_frameRateMeter.update(m_invitation->hasInvitation() && status.state == eRemoteClientState::connected,
							status.framesReceived, deltaSeconds);
}

// A source that keeps its invitation open has no project-loaded moment to open it at: the
// first project loads before the remote client service starts. So it asks each tick, and
// the keeper answers when. A source whose switch is off asks nothing of the service.
void RemoteInvitationTextureSourceComponent::keepInvitationOpen(float deltaSeconds)
{
	m_keeperSeconds+= (double)deltaSeconds;

	const bool bKeepOpen= getRemoteInvitationTextureSourceDefinition()->getKeepInvitationOpen();
	std::string unavailableReason;
	const bool bCanOpen= bKeepOpen && !isRemoteClientServiceUnavailable(unavailableReason);

	RemoteInvitationKeeper::Observation observed;
	observed.bHasInvitation= m_invitation->hasInvitation();
	observed.state= m_invitation->getStatus().state;

	if (m_invitationKeeper.wantsOpen(bKeepOpen, bCanOpen, observed, m_keeperSeconds) && !openInvitation())
	{
		m_invitationKeeper.noteOpenFailed(m_keeperSeconds);
	}
}

// The relay tells the code it holds once the lobby is open. It is kept for the next
// invitation to ask for, and changes only the first time and after a hold has run out.
void RemoteInvitationTextureSourceComponent::rememberHeldCode()
{
	const RemoteClientStatus& status= m_invitation->getStatus();

	if (m_invitation->hasInvitation() && status.bIsCodeHeld && !status.lobbyCode.empty())
	{
		getRemoteInvitationTextureSourceDefinition()->setHeldLobbyCode(status.lobbyCode);
	}
}

void RemoteInvitationTextureSourceComponent::dispose()
{
	m_invitation->close();
	onInvitationReleased();

	TextureSourceComponent::dispose();
}

RemoteClientService* RemoteInvitationTextureSourceComponent::getRemoteClientService() const
{
	IEditorWindow* ownerWindow= getOwnerEditorWindow();
	return ownerWindow != nullptr ? ownerWindow->getRemoteClientService() : nullptr;
}

// -- The invitation ----
RemoteClientInvitationRequest RemoteInvitationTextureSourceComponent::makeInvitationRequest()
{
	RemoteInvitationTextureSourceDefinitionPtr definition= getRemoteInvitationTextureSourceDefinition();

	RemoteClientInvitationRequest request;
	request.kind= getInvitationKind();
	request.maxBitrateKbps= definition->getMaxBitrateKbps();
	request.bForceRelay= definition->getForceRelay();
	// Every invitation of this source asks for the code the relay holds for it, so a
	// collaborator is given a code once
	request.holdSecret= definition->ensureLobbySecret();
	request.heldCode= definition->getHeldLobbyCode();

	return request;
}

bool RemoteInvitationTextureSourceComponent::openInvitation()
{
	if (m_invitation->hasInvitation() && m_invitation->getStatus().state != eRemoteClientState::ended)
	{
		MIKAN_LOG_INFO("RemoteInvitationTextureSourceComponent::openInvitation")
			<< getName() << " already has an open invitation";
		return false;
	}

	const RemoteClientInvitationRequest request= makeInvitationRequest();

	onInvitationReleased();

	if (!m_invitation->open(getRemoteClientService(), request))
	{
		MIKAN_LOG_WARNING("RemoteInvitationTextureSourceComponent::openInvitation")
			<< getName() << " could not open an invitation: " << m_invitation->getLastError();
		return false;
	}

	return true;
}

bool RemoteInvitationTextureSourceComponent::acceptClient() { return m_invitation->accept(); }

bool RemoteInvitationTextureSourceComponent::rejectClient() { return m_invitation->reject(k_rejectReason); }

void RemoteInvitationTextureSourceComponent::closeInvitation()
{
	// Closing is a person's or a script's wish to have no invitation, which a source that
	// keeps one open would undo at once
	getRemoteInvitationTextureSourceDefinition()->setKeepInvitationOpen(false);

	m_invitation->close();
	onInvitationReleased();
}

bool RemoteInvitationTextureSourceComponent::hasInvitation() const { return m_invitation->hasInvitation(); }

const RemoteClientStatus& RemoteInvitationTextureSourceComponent::getInvitationStatus() const
{
	return m_invitation->getStatus();
}

bool RemoteInvitationTextureSourceComponent::isClientAwaitingAnswer() const
{
	return m_invitation->isClientAwaitingAnswer();
}

const std::string& RemoteInvitationTextureSourceComponent::getInvitationError() const
{
	return m_invitation->getLastError();
}

std::string RemoteInvitationTextureSourceComponent::getInvitationStateName() const
{
	return m_invitation->hasInvitation() ? RemoteClientService::getStateName(m_invitation->getStatus().state)
										 : k_noInvitationStateName;
}

eRemoteSourceStanding RemoteInvitationTextureSourceComponent::getStanding() const
{
	return getRemoteSourceStanding(hasInvitation(), getInvitationStatus(), getIsReceiving());
}

bool RemoteInvitationTextureSourceComponent::isRemoteClientServiceUnavailable(std::string& outReason) const
{
	RemoteClientService* service= getRemoteClientService();
	if (service == nullptr)
	{
		outReason= "remote clients are not available in this window";
		return true;
	}

	return service->isKnownUnavailable(outReason);
}

// -- IPropertyInterface ----
const std::string RemoteInvitationTextureSourceComponent::k_invitationStatePropertyId= "invitation_state";
const std::string RemoteInvitationTextureSourceComponent::k_lobbyCodePropertyId= "lobby_code";
const std::string RemoteInvitationTextureSourceComponent::k_isCodeHeldPropertyId= "is_code_held";
const std::string RemoteInvitationTextureSourceComponent::k_clientNamePropertyId= "client_name";
const std::string RemoteInvitationTextureSourceComponent::k_endReasonPropertyId= "end_reason";
const std::string RemoteInvitationTextureSourceComponent::k_invitationErrorPropertyId= "invitation_error";
const std::string RemoteInvitationTextureSourceComponent::k_isRelayedPropertyId= "is_relayed";
const std::string RemoteInvitationTextureSourceComponent::k_isLinkTooSlowPropertyId= "is_link_too_slow";
const std::string RemoteInvitationTextureSourceComponent::k_roundTripMsPropertyId= "round_trip_ms";
const std::string RemoteInvitationTextureSourceComponent::k_targetBitrateKbpsPropertyId= "target_bitrate_kbps";
const std::string RemoteInvitationTextureSourceComponent::k_actualBitrateKbpsPropertyId= "actual_bitrate_kbps";
const std::string RemoteInvitationTextureSourceComponent::k_pictureWidthPropertyId= "picture_width";
const std::string RemoteInvitationTextureSourceComponent::k_pictureHeightPropertyId= "picture_height";
const std::string RemoteInvitationTextureSourceComponent::k_framesReceivedPropertyId= "frames_received";
const std::string RemoteInvitationTextureSourceComponent::k_framesUnshowablePropertyId= "frames_unshowable";
const std::string RemoteInvitationTextureSourceComponent::k_framesPerSecondPropertyId= "frames_per_second";

void RemoteInvitationTextureSourceComponent::getPropertyDescriptors(
	std::vector<PropertyDescriptorConstPtr>& outDescriptors)
{
	TextureSourceComponent::getPropertyDescriptors(outDescriptors);

	// None of this component's own properties means anything to a client application, so all
	// of them stay out of the client values struct
	outDescriptors.push_back(
		std::make_shared<PropertyDescriptor>(RemoteInvitationTextureSourceDefinition::k_maxBitrateKbpsPropertyId,
											 MikanVariantType::INT)
			->setClientAPIHidden());
	outDescriptors.push_back(
		std::make_shared<PropertyDescriptor>(RemoteInvitationTextureSourceDefinition::k_forceRelayPropertyId,
											 MikanVariantType::BOOL)
			->setDefaultValue(false)
			->setClientAPIHidden()
			->setUIHidden());
	outDescriptors.push_back(
		std::make_shared<PropertyDescriptor>(RemoteInvitationTextureSourceDefinition::k_keepInvitationOpenPropertyId,
											 MikanVariantType::BOOL)
			->setDefaultValue(false)
			->setClientAPIHidden());
	// Saved, and written by the source alone as the relay tells it the code, so no person
	// and no undo sets it
	outDescriptors.push_back(
		std::make_shared<PropertyDescriptor>(RemoteInvitationTextureSourceDefinition::k_heldLobbyCodePropertyId,
											 MikanVariantType::STRING)
			->setReadOnly()
			->setClientAPIHidden()
			->setUIHidden());

	// The invitation as it stands this tick. The panel draws all of it from the state's row.
	const auto addStatus= [&outDescriptors](const std::string& propertyId, MikanVariantType type)
	{
		outDescriptors.push_back(
			std::make_shared<PropertyDescriptor>(propertyId, type)->setReadOnly()->setClientAPIHidden()->setUIHidden());
	};

	addStatus(k_invitationStatePropertyId, MikanVariantType::STRING);
	addStatus(k_lobbyCodePropertyId, MikanVariantType::STRING);
	addStatus(k_isCodeHeldPropertyId, MikanVariantType::BOOL);
	addStatus(k_clientNamePropertyId, MikanVariantType::STRING);
	addStatus(k_endReasonPropertyId, MikanVariantType::STRING);
	addStatus(k_invitationErrorPropertyId, MikanVariantType::STRING);
	addStatus(k_isRelayedPropertyId, MikanVariantType::BOOL);
	addStatus(k_isLinkTooSlowPropertyId, MikanVariantType::BOOL);
	addStatus(k_roundTripMsPropertyId, MikanVariantType::FLOAT);
	addStatus(k_targetBitrateKbpsPropertyId, MikanVariantType::INT);
	addStatus(k_actualBitrateKbpsPropertyId, MikanVariantType::INT);
	addStatus(k_pictureWidthPropertyId, MikanVariantType::INT);
	addStatus(k_pictureHeightPropertyId, MikanVariantType::INT);
	addStatus(k_framesReceivedPropertyId, MikanVariantType::INT);
	addStatus(k_framesUnshowablePropertyId, MikanVariantType::INT);
	addStatus(k_framesPerSecondPropertyId, MikanVariantType::FLOAT);
}

bool RemoteInvitationTextureSourceComponent::getPropertyValue(const std::string& propertyName,
															  MikanVariant& outValue) const
{
	const RemoteInvitationTextureSourceDefinitionPtr definition= getRemoteInvitationTextureSourceDefinition();
	const RemoteClientStatus& status= m_invitation->getStatus();

	if (propertyName == RemoteInvitationTextureSourceDefinition::k_maxBitrateKbpsPropertyId)
	{
		outValue= definition->getMaxBitrateKbps();
	}
	else if (propertyName == RemoteInvitationTextureSourceDefinition::k_forceRelayPropertyId)
	{
		outValue= definition->getForceRelay();
	}
	else if (propertyName == RemoteInvitationTextureSourceDefinition::k_keepInvitationOpenPropertyId)
	{
		outValue= definition->getKeepInvitationOpen();
	}
	else if (propertyName == RemoteInvitationTextureSourceDefinition::k_heldLobbyCodePropertyId)
	{
		outValue= definition->getHeldLobbyCode();
	}
	else if (propertyName == k_isCodeHeldPropertyId)
	{
		outValue= status.bIsCodeHeld;
	}
	else if (propertyName == k_invitationStatePropertyId)
	{
		outValue= getInvitationStateName();
	}
	else if (propertyName == k_lobbyCodePropertyId)
	{
		outValue= status.lobbyCode;
	}
	else if (propertyName == k_clientNamePropertyId)
	{
		outValue= status.clientName;
	}
	else if (propertyName == k_endReasonPropertyId)
	{
		outValue= status.endReason;
	}
	else if (propertyName == k_invitationErrorPropertyId)
	{
		outValue= m_invitation->getLastError();
	}
	else if (propertyName == k_isRelayedPropertyId)
	{
		outValue= status.bIsRelayed;
	}
	else if (propertyName == k_isLinkTooSlowPropertyId)
	{
		outValue= status.bIsLinkTooSlow;
	}
	else if (propertyName == k_roundTripMsPropertyId)
	{
		outValue= (float)status.roundTripMs;
	}
	else if (propertyName == k_targetBitrateKbpsPropertyId)
	{
		outValue= status.targetBitrateKbps;
	}
	else if (propertyName == k_actualBitrateKbpsPropertyId)
	{
		outValue= status.actualBitrateKbps;
	}
	else if (propertyName == k_pictureWidthPropertyId)
	{
		outValue= (int)status.pictureWidth;
	}
	else if (propertyName == k_pictureHeightPropertyId)
	{
		outValue= (int)status.pictureHeight;
	}
	else if (propertyName == k_framesReceivedPropertyId)
	{
		outValue= saturateToInt(status.framesReceived);
	}
	else if (propertyName == k_framesUnshowablePropertyId)
	{
		outValue= saturateToInt(status.framesUnshowable);
	}
	else if (propertyName == k_framesPerSecondPropertyId)
	{
		outValue= getFramesPerSecond();
	}
	else
	{
		return TextureSourceComponent::getPropertyValue(propertyName, outValue);
	}

	return true;
}

bool RemoteInvitationTextureSourceComponent::setPropertyValue(const std::string& propertyName,
															  const MikanVariant& inValue)
{
	if (propertyName == RemoteInvitationTextureSourceDefinition::k_maxBitrateKbpsPropertyId)
	{
		getRemoteInvitationTextureSourceDefinition()->setMaxBitrateKbps(inValue.getIntValue());
		return true;
	}
	else if (propertyName == RemoteInvitationTextureSourceDefinition::k_forceRelayPropertyId)
	{
		getRemoteInvitationTextureSourceDefinition()->setForceRelay(inValue.getBoolValue());
		return true;
	}
	else if (propertyName == RemoteInvitationTextureSourceDefinition::k_keepInvitationOpenPropertyId)
	{
		getRemoteInvitationTextureSourceDefinition()->setKeepInvitationOpen(inValue.getBoolValue());
		return true;
	}

	return TextureSourceComponent::setPropertyValue(propertyName, inValue);
}

// -- IFunctionInterface ----
const std::string RemoteInvitationTextureSourceComponent::k_openInvitationFunctionId= "open_invitation";
const std::string RemoteInvitationTextureSourceComponent::k_acceptClientFunctionId= "accept_client";
const std::string RemoteInvitationTextureSourceComponent::k_rejectClientFunctionId= "reject_client";
const std::string RemoteInvitationTextureSourceComponent::k_closeInvitationFunctionId= "close_invitation";

void RemoteInvitationTextureSourceComponent::getFunctionDescriptors(
	std::vector<FunctionDescriptorConstPtr>& outDescriptors)
{
	TextureSourceComponent::getFunctionDescriptors(outDescriptors);

	// The panel draws these four as each state calls for them

	outDescriptors.push_back(
		std::make_shared<FunctionDescriptor>(k_openInvitationFunctionId, "Open Invitation")->setUIHidden());
	outDescriptors.push_back(
		std::make_shared<FunctionDescriptor>(k_acceptClientFunctionId, "Accept Client")->setUIHidden());
	outDescriptors.push_back(
		std::make_shared<FunctionDescriptor>(k_rejectClientFunctionId, "Reject Client")->setUIHidden());
	outDescriptors.push_back(
		std::make_shared<FunctionDescriptor>(k_closeInvitationFunctionId, "Close Invitation")->setUIHidden());
}

bool RemoteInvitationTextureSourceComponent::invokeFunction(const std::string& functionName)
{
	if (functionName == k_openInvitationFunctionId)
	{
		return openInvitation();
	}
	else if (functionName == k_acceptClientFunctionId)
	{
		return acceptClient();
	}
	else if (functionName == k_rejectClientFunctionId)
	{
		return rejectClient();
	}
	else if (functionName == k_closeInvitationFunctionId)
	{
		closeInvitation();
		return true;
	}

	return TextureSourceComponent::invokeFunction(functionName);
}

void RemoteInvitationTextureSourceComponent::showTextureSourceSettings()
{
	auto* appStage= getOwnerEditorWindow()->pushAppStageOfType<AppStage_TextureSourceSettings>();

	appStage->setSourceCameraId(INVALID_MIKAN_ID);
	appStage->setTextureSourceComponent(getSelfPtr<TextureSourceComponent>());
}
