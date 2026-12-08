#include "AppStage.h"
#include "Shared/GuiPanel_RemoteSpoutTextureSourceComponent.h"
#include "IconsForkAwesome.h"
#include "LocText.h"
#include "MkGuiDrawUtils.h"
#include "RemoteSpoutTextureSourceComponent.h"

#include "imgui.h"

#include <algorithm>

namespace
{
const ImVec4 k_warnColor(1.f, 0.6f, 0.f, 1.f);

const char* getStateText(const RemoteSpoutTextureSourceComponentPtr& component)
{
	if (!component->hasInvitation())
	{
		return locText("remoteClients.stateNone");
	}

	switch (component->getInvitationStatus().state)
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

// Moves the cursor to the value column of a name and value row, and returns the width a
// field there should fill
float beginValueColumn(MkGuiStyleConstPtr style)
{
	ImGui::SameLine((float)style->getLabelWidth());
	return std::max((float)style->getValueWidth(), ImGui::GetContentRegionAvail().x);
}
} // namespace

bool GuiPanel_RemoteSpoutTextureSourceComponent::init()
{
	return initTypedPropertyInterface<RemoteSpoutTextureSourceComponent>();
}

void GuiPanel_RemoteSpoutTextureSourceComponent::onConstruct()
{
	GuiPanel_MikanComponent::onConstruct();

	m_entityAccessor->setPropertyRenderer(RemoteSpoutTextureSourceDefinition::k_maxBitrateKbpsPropertyId,
										  [this](const PropertyDescriptorConstPtr& /*desc*/) -> bool
										  {
											  auto component= getRemoteSpoutTextureSourceComponent();
											  if (!component)
												  return false;

											  drawMaxBitrate(component);
											  return true;
										  });

	m_entityAccessor->setPropertyRenderer(RemoteSpoutTextureSourceDefinition::k_keepInvitationOpenPropertyId,
										  [this](const PropertyDescriptorConstPtr& /*desc*/) -> bool
										  {
											  auto component= getRemoteSpoutTextureSourceComponent();
											  if (!component)
												  return false;

											  drawKeepInvitationOpen(component);
											  return true;
										  });

	// The whole invitation is drawn from the state's row: what it shows and which buttons
	// it offers both follow the state
	m_entityAccessor->setPropertyRenderer(RemoteSpoutTextureSourceComponent::k_invitationStatePropertyId,
										  [this](const PropertyDescriptorConstPtr& /*desc*/) -> bool
										  {
											  auto component= getRemoteSpoutTextureSourceComponent();
											  if (!component)
												  return false;

											  drawInvitation(component);
											  return true;
										  });
}

void GuiPanel_RemoteSpoutTextureSourceComponent::drawMaxBitrate(const RemoteSpoutTextureSourceComponentPtr& component)
{
	RemoteSpoutTextureSourceDefinitionPtr definition= component->getRemoteSpoutTextureSourceDefinition();

	// Commits on Enter, since the value is clamped and a half-typed number would be too
	int maxBitrateKbps= definition->getMaxBitrateKbps();
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted(locText("properties.max_bitrate_kbps"));
	ImGui::SetNextItemWidth(beginValueColumn(m_defaultGuiStyle));
	const std::string inputId=
		"##" + component->makePropertyUIIdentifier(RemoteSpoutTextureSourceDefinition::k_maxBitrateKbpsPropertyId);
	if (ImGui::InputInt(inputId.c_str(), &maxBitrateKbps, 100, 1000, ImGuiInputTextFlags_EnterReturnsTrue))
	{
		addDeferredGuiEvent([definition, maxBitrateKbps]() { definition->setMaxBitrateKbps(maxBitrateKbps); });
	}
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("%s", locText("remoteClients.settingsApplyLater"));
	}
}

void GuiPanel_RemoteSpoutTextureSourceComponent::drawKeepInvitationOpen(
	const RemoteSpoutTextureSourceComponentPtr& component)
{
	RemoteSpoutTextureSourceDefinitionPtr definition= component->getRemoteSpoutTextureSourceDefinition();

	bool bKeepInvitationOpen= definition->getKeepInvitationOpen();
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted(locText("properties.keep_invitation_open"));
	beginValueColumn(m_defaultGuiStyle);
	const std::string checkboxId=
		"##" + component->makePropertyUIIdentifier(RemoteSpoutTextureSourceDefinition::k_keepInvitationOpenPropertyId);
	if (ImGui::Checkbox(checkboxId.c_str(), &bKeepInvitationOpen))
	{
		addDeferredGuiEvent([definition, bKeepInvitationOpen]()
							{ definition->setKeepInvitationOpen(bKeepInvitationOpen); });
	}
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("%s", locText("remoteClients.keepInvitationOpenTip"));
	}
}

void GuiPanel_RemoteSpoutTextureSourceComponent::drawFunctionButton(
	const RemoteSpoutTextureSourceComponentPtr& component, const char* label, const std::string& functionName)
{
	if (ImGui::Button(label))
	{
		addDeferredGuiEvent([component, functionName]() { component->invokeFunction(functionName); });
	}
}

void GuiPanel_RemoteSpoutTextureSourceComponent::drawInvitation(const RemoteSpoutTextureSourceComponentPtr& component)
{
	const RemoteClientStatus& status= component->getInvitationStatus();
	const bool bHasInvitation= component->hasInvitation();
	const bool bIsConnected= bHasInvitation && status.state == eRemoteClientState::connected;
	const bool bIsEnded= bHasInvitation && status.state == eRemoteClientState::ended;

	ImGui::PushID(component->getComponentId());

	if (bHasInvitation && !status.lobbyCode.empty())
	{
		ImGui::TextUnformatted(locText("remoteClients.labelCode"));
		beginValueColumn(m_defaultGuiStyle);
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
		// A code the relay holds is the one the next invitation has too
		if (status.bIsCodeHeld)
		{
			ImGui::SameLine();
			ImGui::TextDisabled("%s", locText("remoteClients.codeHeld"));
			if (ImGui::IsItemHovered())
			{
				ImGui::SetTooltip("%s", locText("remoteClients.codeHeldTip"));
			}
		}
	}

	ImGui::TextUnformatted(locText("remoteClients.labelState"));
	beginValueColumn(m_defaultGuiStyle);
	ImGui::TextUnformatted(getStateText(component));
	if (bIsEnded && !status.endReason.empty())
	{
		ImGui::SameLine();
		ImGui::TextDisabled(locText("remoteClients.endReasonFmt"), status.endReason.c_str());
	}

	if (bHasInvitation && !status.clientName.empty())
	{
		MkGui::drawStaticTextProperty(m_defaultGuiStyle, locText("remoteClients.labelClient"), status.clientName);
	}

	// The link's figures mean something only while there is a link
	if (bIsConnected)
	{
		MkGui::drawStaticTextProperty(m_defaultGuiStyle, locText("remoteClients.labelPath"),
									  status.bIsRelayed ? locText("remoteClients.pathRelayed")
														: locText("remoteClients.pathDirect"));

		ImGui::TextUnformatted(locText("remoteClients.labelBitrate"));
		beginValueColumn(m_defaultGuiStyle);
		ImGui::Text(locText("remoteClients.bitrateFmt"), status.actualBitrateKbps, status.targetBitrateKbps);
		if (status.bIsLinkTooSlow)
		{
			ImGui::SameLine();
			ImGui::TextColored(k_warnColor, "%s %s", ICON_FK_EXCLAMATION_TRIANGLE,
							   locText("remoteClients.linkTooSlow"));
		}

		MkGui::drawStaticTextProperty(m_defaultGuiStyle, locText("remoteClients.labelRoundTrip"),
									  locFormat("remoteClients.roundTripFmt", status.roundTripMs));

		if (status.pictureWidth > 0 && status.pictureHeight > 0)
		{
			MkGui::drawStaticTextProperty(
				m_defaultGuiStyle, locText("remoteClients.labelPicture"),
				locFormat("remoteClients.pictureSizeFmt", status.pictureWidth, status.pictureHeight));
		}

		MkGui::drawStaticTextProperty(m_defaultGuiStyle, locText("remoteClients.labelFrames"),
									  locFormat("remoteClients.framesFmt", (unsigned long long)status.framesReceived,
												(unsigned long long)status.framesUnshowable));
	}

	// Asked without loading the plugin, so a panel that is only looked at never loads it
	std::string unavailableReason;
	const bool bIsUnavailable= component->isRemoteClientServiceUnavailable(unavailableReason);
	if (bIsUnavailable)
	{
		ImGui::TextWrapped(locText("remoteClients.unavailableFmt"), unavailableReason.c_str());
	}
	else if (!bHasInvitation && !component->getInvitationError().empty())
	{
		ImGui::TextWrapped(locText("remoteClients.inviteFailedFmt"), component->getInvitationError().c_str());
	}

	// An invitation serves one client, so an ended one is replaced by inviting again
	if (!bHasInvitation || bIsEnded)
	{
		ImGui::BeginDisabled(bIsUnavailable);
		drawFunctionButton(component, locLabel("remoteClients.invite"),
						   RemoteSpoutTextureSourceComponent::k_openInvitationFunctionId);
		ImGui::EndDisabled();
	}

	if (component->isClientAwaitingAnswer())
	{
		drawFunctionButton(component, locLabel("remoteClients.accept"),
						   RemoteSpoutTextureSourceComponent::k_acceptClientFunctionId);
		ImGui::SameLine();
		drawFunctionButton(component, locLabel("remoteClients.reject"),
						   RemoteSpoutTextureSourceComponent::k_rejectClientFunctionId);
	}

	if (bHasInvitation)
	{
		if (bIsEnded || component->isClientAwaitingAnswer())
		{
			ImGui::SameLine();
		}
		drawFunctionButton(component, locLabel("remoteClients.close"),
						   RemoteSpoutTextureSourceComponent::k_closeInvitationFunctionId);
	}

	ImGui::PopID();
}

RemoteSpoutTextureSourceComponentPtr GuiPanel_RemoteSpoutTextureSourceComponent::getRemoteSpoutTextureSourceComponent()
	const
{
	MikanComponentPtr component= m_component.lock();
	if (component)
	{
		return std::static_pointer_cast<RemoteSpoutTextureSourceComponent>(component);
	}
	return nullptr;
}
