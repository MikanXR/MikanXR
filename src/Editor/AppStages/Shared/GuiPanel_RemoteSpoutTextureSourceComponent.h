#pragma once

#include "RemoteSpoutTextureSourceComponent.h"
#include "Shared/GuiPanel_MikanComponent.h"

// The property panel of a Remote Spout texture source: its saved settings, then its
// invitation as name and value rows with the buttons its state calls for.
class GuiPanel_RemoteSpoutTextureSourceComponent : public GuiPanel_MikanComponent
{
public:
	GuiPanel_RemoteSpoutTextureSourceComponent(AppStage* ownerAppStage)
		: GuiPanel_MikanComponent(ownerAppStage)
	{
	}

	// -- IGuiPanel
	virtual bool init() override;
	virtual void onConstruct() override;

protected:
	RemoteSpoutTextureSourceComponentPtr getRemoteSpoutTextureSourceComponent() const;

private:
	void drawMaxBitrate(const RemoteSpoutTextureSourceComponentPtr& component);
	void drawKeepInvitationOpen(const RemoteSpoutTextureSourceComponentPtr& component);
	void drawInvitation(const RemoteSpoutTextureSourceComponentPtr& component);
	// A button that invokes one of the component's functions once this frame's drawing is done
	void drawFunctionButton(const RemoteSpoutTextureSourceComponentPtr& component, const char* label,
							const std::string& functionName);
};
