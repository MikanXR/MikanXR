// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "IRemoteClientHost.h"
#include "RemoteInvitationKeeper.h"
#include "TextureSourceComponent.h"

#include <memory>

class RemoteClientInvitation;
class RemoteClientService;
struct RemoteClientInvitationRequest;
enum class eRemoteClientInvitationKind;

// The saved settings of a texture source that owns an invitation on the remote client service
class RemoteInvitationTextureSourceDefinition : public TextureSourceDefinition
{
public:
	RemoteInvitationTextureSourceDefinition();
	RemoteInvitationTextureSourceDefinition(MikanTextureSourceID TextureSourceId);

	virtual configuru::Config writeToJSON();
	virtual void readFromJSON(const configuru::Config& pt);

	static constexpr int k_minBitrateKbps= 300;
	static constexpr int k_maxBitrateKbps= 50000;

	// The most the client's video may use. Read when an invitation is opened.
	static const std::string k_maxBitrateKbpsPropertyId;
	inline int getMaxBitrateKbps() const { return m_maxBitrateKbps; }
	void setMaxBitrateKbps(int bitrateKbps);

	// Take only a relayed path. For testing the relay. Read when an invitation is opened.
	static const std::string k_forceRelayPropertyId;
	inline bool getForceRelay() const { return m_bForceRelay; }
	void setForceRelay(bool bForceRelay);

	// Open the invitation when the project loads and again after one ends, with no one
	// pressing Invite
	static const std::string k_keepInvitationOpenPropertyId;
	inline bool getKeepInvitationOpen() const { return m_bKeepInvitationOpen; }
	void setKeepInvitationOpen(bool bKeepInvitationOpen);

	// The code the relay last held for this source, which the next invitation asks for
	// again. Written by the source when a lobby opens under another code, never by a person.
	static const std::string k_heldLobbyCodePropertyId;
	inline const std::string& getHeldLobbyCode() const { return m_heldLobbyCode; }
	void setHeldLobbyCode(const std::string& lobbyCode);

	// What proves to the relay that the held code is this source's: 64 hexadecimal
	// characters, drawn once. Whoever has it can open the code, so it is shown nowhere and
	// is no property. It is saved with the project, and so travels with it.
	inline const std::string& getLobbySecret() const { return m_lobbySecret; }
	// Returns the secret, drawing it first when there is none
	const std::string& ensureLobbySecret();

private:
	int m_maxBitrateKbps= 8000;
	bool m_bForceRelay= false;
	bool m_bKeepInvitationOpen= false;
	std::string m_heldLobbyCode;
	std::string m_lobbySecret;
};

// Where a remote source stands, from no invitation to pictures arriving
enum class eRemoteSourceStanding : int
{
	notInvited= 0,
	waitingForClient,
	// A client has joined and a person has yet to accept it
	clientWaiting,
	connecting,
	// Connected, and no picture has arrived yet
	noPicture,
	// Pictures arrive, over a link too slow to be of use
	linkTooSlow,
	receiving,
	ended,
};

// The standing of a source with or without an invitation, whose status is the one given, and
// whose textures have or have not arrived
eRemoteSourceStanding getRemoteSourceStanding(bool bHasInvitation, const RemoteClientStatus& status, bool bIsReceiving);
// The untranslated name a command reports a standing by
const char* getRemoteSourceStandingName(eRemoteSourceStanding standing);

// The rate pictures arrive at, measured from the count of them over a window of a second
class RemoteFrameRateMeter
{
public:
	// Called each tick with the invitation's count of frames received. A client that is not
	// connected has no rate, and the next one starts a new window.
	void update(bool bIsConnected, uint64_t framesReceived, float deltaSeconds);
	inline float getFramesPerSecond() const { return m_framesPerSecond; }

	static constexpr float k_windowSeconds= 1.f;

private:
	bool m_bHasWindow= false;
	uint64_t m_windowStartFrames= 0;
	float m_windowSeconds= 0.f;
	float m_framesPerSecond= 0.f;
};

// A texture source that holds one invitation on the remote client service: a person at the
// other machine joins it with its lobby code and is accepted here. A derived source names the
// kind of invitation it opens and says where its textures come from once the client is
// connected.
//
// The invitation itself is not saved with the project. Its lobby code is one the relay
// holds for this source, so each session's invitation has the code the last one had, and a
// source set to keep its invitation open opens one without being asked.
class RemoteInvitationTextureSourceComponent : public TextureSourceComponent
{
public:
	RemoteInvitationTextureSourceComponent(MikanObjectWeakPtr owner);
	virtual ~RemoteInvitationTextureSourceComponent();

	inline RemoteInvitationTextureSourceDefinitionPtr getRemoteInvitationTextureSourceDefinition() const
	{
		return std::static_pointer_cast<RemoteInvitationTextureSourceDefinition>(m_definition);
	}
	virtual void update(float deltaSeconds) override;
	virtual void dispose() override;

	inline static const std::string k_componentClassName= "RemoteInvitationTextureSourceComponent";
	virtual std::string getComponentClassName() const override { return k_componentClassName; }

	// -- The invitation ----
	// The request the next invitation is opened with: this source's kind and saved settings.
	// Draws the lobby secret when there is none yet.
	RemoteClientInvitationRequest makeInvitationRequest();
	// Opens an invitation, closing an ended one first. False while one is still open, or when
	// none could be opened, which getInvitationError then explains.
	bool openInvitation();
	// Answer the client that waits on the invitation. False when none does.
	bool acceptClient();
	bool rejectClient();
	// Ends the invitation and its client's connection. A source that keeps its invitation
	// open stops keeping it, since it would otherwise open another at once.
	void closeInvitation();

	bool hasInvitation() const;
	// The invitation's status as of this tick. A default status when there is none.
	const RemoteClientStatus& getInvitationStatus() const;
	bool isClientAwaitingAnswer() const;
	// Why the last invitation could not be opened. Empty after one that could.
	const std::string& getInvitationError() const;
	// The state as a property value: "none" with no invitation, else the service's name for it
	std::string getInvitationStateName() const;
	// True, with the reason, when remote clients are known to be unavailable to this
	// component. Never loads the plugin.
	bool isRemoteClientServiceUnavailable(std::string& outReason) const;
	// The connected client's textures have arrived and are this source's
	virtual bool getIsReceiving() const= 0;
	eRemoteSourceStanding getStanding() const;
	// Pictures received a second, lately. 0 while no client is connected.
	inline float getFramesPerSecond() const { return m_frameRateMeter.getFramesPerSecond(); }

	// -- IPropertyInterface ----
	static const std::string k_invitationStatePropertyId;
	static const std::string k_lobbyCodePropertyId;
	static const std::string k_isCodeHeldPropertyId;
	static const std::string k_clientNamePropertyId;
	static const std::string k_endReasonPropertyId;
	static const std::string k_invitationErrorPropertyId;
	static const std::string k_isRelayedPropertyId;
	static const std::string k_isLinkTooSlowPropertyId;
	static const std::string k_roundTripMsPropertyId;
	static const std::string k_targetBitrateKbpsPropertyId;
	static const std::string k_actualBitrateKbpsPropertyId;
	static const std::string k_pictureWidthPropertyId;
	static const std::string k_pictureHeightPropertyId;
	static const std::string k_framesReceivedPropertyId;
	static const std::string k_framesUnshowablePropertyId;
	static const std::string k_framesPerSecondPropertyId;

	static void getPropertyDescriptors(std::vector<PropertyDescriptorConstPtr>& outDescriptors);
	virtual bool getPropertyValue(const std::string& propertyName, MikanVariant& outValue) const override;
	virtual bool setPropertyValue(const std::string& propertyName, const MikanVariant& inValue) override;

	// -- IFunctionInterface ----
	static const std::string k_openInvitationFunctionId;
	static const std::string k_acceptClientFunctionId;
	static const std::string k_rejectClientFunctionId;
	static const std::string k_closeInvitationFunctionId;

	static void getFunctionDescriptors(std::vector<FunctionDescriptorConstPtr>& outDescriptors);
	virtual bool invokeFunction(const std::string& functionName) override;

	// Opens the settings stage on this source. It names no camera: the stage draws whatever
	// the source gives for any.
	virtual void showTextureSourceSettings() override;

protected:
	// The kind of invitation this source opens
	virtual eRemoteClientInvitationKind getInvitationKind() const= 0;
	// The last invitation is being replaced or has ended at this source's wish, so whatever
	// it gave the source is let go
	virtual void onInvitationReleased() {}

	inline RemoteClientInvitation& getInvitation() { return *m_invitation; }
	inline const RemoteClientInvitation& getInvitation() const { return *m_invitation; }
	RemoteClientService* getRemoteClientService() const;

private:
	void keepInvitationOpen(float deltaSeconds);
	void rememberHeldCode();

	std::unique_ptr<RemoteClientInvitation> m_invitation;
	// Opens the invitation for a source that keeps it open, on the clock beside it, which
	// counts this component's own ticks
	RemoteInvitationKeeper m_invitationKeeper;
	double m_keeperSeconds= 0.0;
	RemoteFrameRateMeter m_frameRateMeter;
};
