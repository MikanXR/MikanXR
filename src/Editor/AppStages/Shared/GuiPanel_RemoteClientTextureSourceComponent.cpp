// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "Shared/GuiPanel_RemoteClientTextureSourceComponent.h"
#include "IconsForkAwesome.h"
#include "LocText.h"
#include "MkGuiDrawUtils.h"
#include "RemoteClientTextureSourceComponent.h"

#include "imgui.h"

namespace
{
const ImVec4 k_queueWarnColor(1.f, 0.6f, 0.f, 1.f);
} // namespace

bool GuiPanel_RemoteClientTextureSourceComponent::init()
{
	return initTypedPropertyInterface<RemoteClientTextureSourceComponent>();
}

void GuiPanel_RemoteClientTextureSourceComponent::drawConnectedRows(
	const RemoteInvitationTextureSourceComponentPtr& component)
{
	const RemoteClientTextureSourceComponentPtr clientComponent=
		std::static_pointer_cast<RemoteClientTextureSourceComponent>(component);
	const RemoteClientPairingReadout readout= clientComponent->getPairingReadout();

	MkGui::drawStaticTextProperty(m_defaultGuiStyle, locText("remoteClients.labelFrameSync"),
								  readout.bIsPaired ? locText("remoteClients.frameSyncPaired")
													: locText("remoteClients.frameSyncFreeRunning"));

	// The lag and the queue it takes mean something only for frames that land under a video frame
	if (!readout.bIsPaired || readout.frameLag < 0)
	{
		return;
	}

	ImGui::TextUnformatted(locText("remoteClients.labelFrameLag"));
	beginRowValue();
	ImGui::Text(locText("remoteClients.frameLagFmt"), readout.frameLag, readout.neededQueueSize,
				readout.cameraQueueSize);
	if (readout.cameraQueueSize > 0 && readout.neededQueueSize > readout.cameraQueueSize)
	{
		ImGui::SameLine();
		ImGui::TextColored(k_queueWarnColor, "%s %s", ICON_FK_EXCLAMATION_TRIANGLE,
						   locText("remoteClients.queueTooShort"));
		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("%s", locText("remoteClients.queueTooShortTip"));
		}
	}

	MkGui::drawStaticTextProperty(m_defaultGuiStyle, locText("remoteClients.labelMissedFrames"),
								  locFormat("remoteClients.missedFramesFmt", (unsigned long long)readout.missedFrames));
}
