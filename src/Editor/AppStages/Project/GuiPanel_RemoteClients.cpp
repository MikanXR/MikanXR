#include "GuiPanel_RemoteClients.h"
#include "App.h"
#include "AppSettingsConfig.h"
#include "AppStage.h"
#include "IconsForkAwesome.h"
#include "IEditorWindow.h"
#include "LocText.h"
#include "ModalConfirm/ModalDialog_Confirm.h"
#include "MkGuiDrawUtils.h"
#include "MkGuiStyleManager.h"
#include "RemoteClientService.h"

#include "imgui.h"

#include <algorithm>
#include <string.h>
#include <vector>

namespace
{
constexpr size_t k_relayUrlBufferSize= 512;
constexpr int k_minBitrateKbps= 300;
constexpr int k_maxBitrateKbps= 50000;
const ImVec4 k_warnColor(1.f, 0.6f, 0.f, 1.f);

// Sent to the client on the other machine, whose language this editor does not
// know, so it stays untranslated like any other protocol text
const char* k_rejectReason= "The editor declined the connection.";

const char* getStateText(eRemoteClientState state)
{
	switch (state)
	{
	case eRemoteClientState::opening:
		return locText("remoteClients.stateOpening");
	case eRemoteClientState::waitingForClient:
		return locText("remoteClients.stateWaitingForClient");
	case eRemoteClientState::clientWaiting:
		return locText("remoteClients.stateClientWaiting");
	case eRemoteClientState::connecting:
		return locText("remoteClients.stateConnecting");
	case eRemoteClientState::connected:
		return locText("remoteClients.stateConnected");
	case eRemoteClientState::ended:
		return locText("remoteClients.stateEnded");
	}

	return "";
}

// Moves the cursor to the value column of a name and value row, and returns the
// width a field there should fill
float beginValueColumn(MkGuiStyleConstPtr style)
{
	ImGui::SameLine((float)style->getLabelWidth());
	return std::max((float)style->getValueWidth(), ImGui::GetContentRegionAvail().x);
}
} // namespace

RemoteClientService* GuiPanel_RemoteClients::getRemoteClientService() const
{
	IEditorWindow* ownerWindow= getOwnerAppStage()->getOwnerWindow();
	return ownerWindow != nullptr ? ownerWindow->getRemoteClientService() : nullptr;
}

void GuiPanel_RemoteClients::onGui()
{
	RemoteClientService* service= getRemoteClientService();
	if (service == nullptr)
	{
		ImGui::TextWrapped("%s", locText("remoteClients.noService"));
		return;
	}

	// Asks without loading the plugin, so an editor that never invites a remote
	// client never loads it
	std::string unavailableReason;
	if (service->isKnownUnavailable(unavailableReason))
	{
		ImGui::TextWrapped(locText("remoteClients.unavailableFmt"), unavailableReason.c_str());
		return;
	}

	if (m_guiStyle == nullptr)
	{
		m_guiStyle= getGuiStyleManager()->getStyle("default_component_panel");
	}

	drawSettings();

	if (ImGui::Button(locLabel("remoteClients.invite")))
	{
		addDeferredGuiEvent(
			[this, service]()
			{
				m_inviteError.clear();

				std::string error;
				if (service->openInvitation(false, error) == k_invalidRemoteClientInvitationId)
				{
					m_inviteError= error;
				}
			});
	}
	if (!m_inviteError.empty())
	{
		ImGui::TextWrapped(locText("remoteClients.inviteFailedFmt"), m_inviteError.c_str());
	}

	drawInvitations(service);
}

void GuiPanel_RemoteClients::update()
{
	RemoteClientService* service= getRemoteClientService();
	if (service == nullptr)
		return;

	const std::vector<RemoteClientInvitationId>& invitationIds= service->getInvitationIds();
	for (RemoteClientInvitationId invitationId : invitationIds)
	{
		RemoteClientStatus status;
		if (!service->getStatus(invitationId, status))
			continue;

		if (status.state == eRemoteClientState::clientWaiting
			&& m_promptedInvitationIds.find(invitationId) == m_promptedInvitationIds.end())
		{
			promptForClient(service, invitationId, status);
		}
	}

	// A closed invitation is never asked about again
	for (auto it= m_promptedInvitationIds.begin(); it != m_promptedInvitationIds.end();)
	{
		if (std::find(invitationIds.begin(), invitationIds.end(), *it) == invitationIds.end())
		{
			it= m_promptedInvitationIds.erase(it);
		}
		else
		{
			++it;
		}
	}
}

void GuiPanel_RemoteClients::drawSettings()
{
	if (!MkGui::drawPropertySheetHeader(m_guiStyle, locText("remoteClients.sectionSettings")))
		return;

	// Both settings apply to invitations opened afterwards, and commit on Enter
	// rather than per keystroke
	AppSettingsConfigPtr appSettings= App::getInstance()->getAppSettings();

	char relayUrl[k_relayUrlBufferSize];
	strncpy(relayUrl, appSettings->getRemoteClientRelayUrl().c_str(), k_relayUrlBufferSize - 1);
	relayUrl[k_relayUrlBufferSize - 1]= '\0';
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted(locText("remoteClients.relayUrl"));
	ImGui::SetNextItemWidth(beginValueColumn(m_guiStyle));
	if (ImGui::InputText("##relayUrl", relayUrl, k_relayUrlBufferSize, ImGuiInputTextFlags_EnterReturnsTrue))
	{
		const std::string newRelayUrl= relayUrl;
		addDeferredGuiEvent([appSettings, newRelayUrl]() { appSettings->setRemoteClientRelayUrl(newRelayUrl); });
	}
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("%s", locText("remoteClients.settingsApplyLater"));
	}

	int maxBitrateKbps= appSettings->getRemoteClientMaxBitrateKbps();
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted(locText("remoteClients.maxBitrate"));
	ImGui::SetNextItemWidth(beginValueColumn(m_guiStyle));
	if (ImGui::InputInt("##maxBitrate", &maxBitrateKbps, 100, 1000, ImGuiInputTextFlags_EnterReturnsTrue))
	{
		maxBitrateKbps= std::clamp(maxBitrateKbps, k_minBitrateKbps, k_maxBitrateKbps);
		addDeferredGuiEvent([appSettings, maxBitrateKbps]()
							{ appSettings->setRemoteClientMaxBitrateKbps(maxBitrateKbps); });
	}
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("%s", locText("remoteClients.settingsApplyLater"));
	}
}

void GuiPanel_RemoteClients::drawInvitations(RemoteClientService* service)
{
	// A copy, since a deferred close removes from the list
	const std::vector<RemoteClientInvitationId> invitationIds= service->getInvitationIds();

	bool bAnyConnected= false;
	for (RemoteClientInvitationId invitationId : invitationIds)
	{
		RemoteClientStatus status;
		if (!service->getStatus(invitationId, status))
			continue;

		bAnyConnected|= status.state == eRemoteClientState::connected;
		drawInvitation(service, invitationId, status);
	}

	if (bAnyConnected)
	{
		ImGui::TextWrapped("%s", locText("remoteClients.connectedHint"));
	}
}

void GuiPanel_RemoteClients::drawInvitation(RemoteClientService* service, RemoteClientInvitationId invitationId,
											const RemoteClientStatus& status)
{
	const bool bIsConnected= status.state == eRemoteClientState::connected;

	// The group is named for what is known of it so far: the client, else the
	// code, else the state. The part after ### keeps it open as that name changes.
	std::string headerText;
	if (!status.clientName.empty())
	{
		headerText= locFormat("remoteClients.invitationHeaderFmt", status.clientName.c_str(), status.lobbyCode.c_str());
	}
	else
	{
		headerText= status.lobbyCode.empty() ? getStateText(status.state) : status.lobbyCode;
	}
	headerText+= "###remote_invitation_" + std::to_string(invitationId);

	if (!MkGui::drawPropertySheetHeader(m_guiStyle, headerText))
		return;

	ImGui::PushID(invitationId);

	if (!status.lobbyCode.empty())
	{
		ImGui::TextUnformatted(locText("remoteClients.labelCode"));
		beginValueColumn(m_guiStyle);
		ImGui::TextUnformatted(status.lobbyCode.c_str());
		ImGui::SameLine();
		if (ImGui::SmallButton(ICON_FK_FILES_O))
		{
			ImGui::SetClipboardText(status.lobbyCode.c_str());
		}
		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("%s", locText("remoteClients.copyCode"));
		}
	}

	ImGui::TextUnformatted(locText("remoteClients.labelState"));
	beginValueColumn(m_guiStyle);
	ImGui::TextUnformatted(getStateText(status.state));
	if (status.state == eRemoteClientState::ended && !status.endReason.empty())
	{
		ImGui::SameLine();
		ImGui::TextDisabled(locText("remoteClients.endReasonFmt"), status.endReason.c_str());
	}

	if (!status.clientName.empty())
	{
		MkGui::drawStaticTextProperty(m_guiStyle, locText("remoteClients.labelClient"), status.clientName);
	}

	// The link's figures mean something only while there is a link
	if (bIsConnected)
	{
		MkGui::drawStaticTextProperty(m_guiStyle, locText("remoteClients.labelPath"),
									  status.bIsRelayed ? locText("remoteClients.pathRelayed")
														: locText("remoteClients.pathDirect"));

		ImGui::TextUnformatted(locText("remoteClients.labelBitrate"));
		beginValueColumn(m_guiStyle);
		ImGui::Text(locText("remoteClients.bitrateFmt"), status.actualBitrateKbps, status.targetBitrateKbps);
		if (status.bIsLinkTooSlow)
		{
			ImGui::SameLine();
			ImGui::TextColored(k_warnColor, "%s %s", ICON_FK_EXCLAMATION_TRIANGLE,
							   locText("remoteClients.linkTooSlow"));
		}

		MkGui::drawStaticTextProperty(m_guiStyle, locText("remoteClients.labelRoundTrip"),
									  locFormat("remoteClients.roundTripFmt", status.roundTripMs));
	}

	if (status.pictureWidth > 0 && status.pictureHeight > 0)
	{
		MkGui::drawStaticTextProperty(
			m_guiStyle, locText("remoteClients.labelPicture"),
			locFormat("remoteClients.pictureSizeFmt", status.pictureWidth, status.pictureHeight));
	}

	if (bIsConnected)
	{
		MkGui::drawStaticTextProperty(m_guiStyle, locText("remoteClients.labelFrames"),
									  locFormat("remoteClients.framesFmt", (unsigned long long)status.framesReceived,
												(unsigned long long)status.framesUnshowable));
	}

	// A failed call means the invitation ended or was closed meanwhile, which the
	// group then shows
	if (status.state == eRemoteClientState::clientWaiting)
	{
		if (ImGui::Button(locLabel("remoteClients.accept")))
		{
			addDeferredGuiEvent(
				[service, invitationId]()
				{
					std::string error;
					service->acceptClient(invitationId, error);
				});
		}
		ImGui::SameLine();
		if (ImGui::Button(locLabel("remoteClients.reject")))
		{
			addDeferredGuiEvent(
				[service, invitationId]()
				{
					std::string error;
					service->rejectClient(invitationId, k_rejectReason, error);
				});
		}
		ImGui::SameLine();
	}
	if (ImGui::Button(locLabel("remoteClients.close")))
	{
		addDeferredGuiEvent(
			[service, invitationId]()
			{
				std::string error;
				service->closeInvitation(invitationId, error);
			});
	}

	ImGui::PopID();
}

void GuiPanel_RemoteClients::promptForClient(RemoteClientService* service, RemoteClientInvitationId invitationId,
											 const RemoteClientStatus& status)
{
	const std::string clientName=
		status.clientName.empty() ? std::string(locText("remoteClients.unnamedClient")) : status.clientName;
	const std::string question=
		locFormat("remoteClients.acceptQuestionFmt", clientName.c_str(), status.lobbyCode.c_str());

	// The invitation can be answered from its row or by command, or end, while the
	// question is up. The question then closes itself.
	const bool bQuestionShown= ModalDialog_Confirm::confirmQuestion(
		getOwnerAppStage(), locText("remoteClients.acceptTitle"), question,
		[this, service, invitationId]()
		{
			addDeferredGuiEvent(
				[service, invitationId]()
				{
					std::string error;
					service->acceptClient(invitationId, error);
				});
		},
		[this, service, invitationId]()
		{
			addDeferredGuiEvent(
				[service, invitationId]()
				{
					std::string error;
					service->rejectClient(invitationId, k_rejectReason, error);
				});
		},
		[service, invitationId]()
		{
			RemoteClientStatus status;
			return service->getStatus(invitationId, status) && status.state == eRemoteClientState::clientWaiting;
		});

	if (bQuestionShown)
	{
		m_promptedInvitationIds.insert(invitationId);
	}
}
