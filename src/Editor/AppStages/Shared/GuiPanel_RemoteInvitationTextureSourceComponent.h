// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "RemoteInvitationTextureSourceComponent.h"
#include "Shared/GuiPanel_MikanComponent.h"

// The property panel of a texture source that owns a remote client invitation: its saved
// settings, then its invitation as name and value rows with the buttons its state calls for.
// A derived panel names the source type it draws.
class GuiPanel_RemoteInvitationTextureSourceComponent : public GuiPanel_MikanComponent
{
public:
	GuiPanel_RemoteInvitationTextureSourceComponent(AppStage* ownerAppStage)
		: GuiPanel_MikanComponent(ownerAppStage)
	{
	}

	// -- IGuiPanel
	virtual void onConstruct() override;

protected:
	RemoteInvitationTextureSourceComponentPtr getRemoteInvitationTextureSourceComponent() const;
	// More name and value rows under a connected invitation's own, for a derived panel
	virtual void drawConnectedRows(const RemoteInvitationTextureSourceComponentPtr& component) {}
	// Moves to the column the rows' values start in, and answers the width left for one
	float beginRowValue() const;

private:
	void drawMaxBitrate(const RemoteInvitationTextureSourceComponentPtr& component);
	void drawKeepInvitationOpen(const RemoteInvitationTextureSourceComponentPtr& component);
	void drawInvitation(const RemoteInvitationTextureSourceComponentPtr& component);
	// A button that invokes one of the component's functions once this frame's drawing is done
	void drawFunctionButton(const RemoteInvitationTextureSourceComponentPtr& component, const char* label,
							const std::string& functionName);
};
