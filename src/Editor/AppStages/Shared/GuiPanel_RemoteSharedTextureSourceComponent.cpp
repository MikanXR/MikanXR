#include "Shared/GuiPanel_RemoteSharedTextureSourceComponent.h"
#include "RemoteSharedTextureSourceComponent.h"

bool GuiPanel_RemoteSharedTextureSourceComponent::init()
{
	return initTypedPropertyInterface<RemoteSharedTextureSourceComponent>();
}
