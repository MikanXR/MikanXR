#pragma once

#include "IRemoteClientHost.h"
#include "RemoteInvitationKeeper.h"
#include "TextureSourceComponent.h"

#include <memory>

class RemoteClientInvitation;
class RemoteClientService;

class RemoteSpoutTextureSourceDefinition : public TextureSourceDefinition
{
public:
	RemoteSpoutTextureSourceDefinition();
	RemoteSpoutTextureSourceDefinition(MikanTextureSourceID TextureSourceId);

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

// A Spout sender on another machine, sent by MikanTap. The component holds one invitation on
// the remote client service: a person at the other machine joins it with its lobby code and
// is accepted here. While that client is connected its newest picture is this source's
// texture.
//
// The invitation itself is not saved with the project. Its lobby code is one the relay
// holds for this source, so each session's invitation has the code the last one had, and a
// source set to keep its invitation open opens one without being asked.
class RemoteSpoutTextureSourceComponent : public TextureSourceComponent
{
public:
	RemoteSpoutTextureSourceComponent(MikanObjectWeakPtr owner);
	virtual ~RemoteSpoutTextureSourceComponent();

	inline RemoteSpoutTextureSourceDefinitionPtr getRemoteSpoutTextureSourceDefinition() const
	{
		return std::static_pointer_cast<RemoteSpoutTextureSourceDefinition>(m_definition);
	}
	virtual void update(float deltaSeconds) override;
	virtual void dispose() override;

	inline static const std::string k_componentClassName= "RemoteSpoutTextureSourceComponent";
	virtual std::string getComponentClassName() const override { return k_componentClassName; }

	// -- The invitation ----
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
	// A picture has arrived and is this source's texture
	inline bool getIsReceiving() const { return m_colorTexture != nullptr; }

	// Texture Source Interface
	virtual IMkTexturePtr getClientColorSourceTexture(MikanCameraID cameraId,
													  eTextureSourceColorType textureSourceColorType,
													  int64_t frameIndex= -1) const override;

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

private:
	RemoteClientService* getRemoteClientService() const;
	void freeColorTexture();
	void keepInvitationOpen(float deltaSeconds);
	void rememberHeldCode();

	std::unique_ptr<RemoteClientInvitation> m_invitation;
	// Opens the invitation for a source that keeps it open, on the clock beside it, which
	// counts this component's own ticks
	RemoteInvitationKeeper m_invitationKeeper;
	double m_keeperSeconds= 0.0;
	// The picture taken from the invitation, whose buffer the next take reuses
	RemoteClientPicture m_stagingPicture;
	IMkTexturePtr m_colorTexture;
};
