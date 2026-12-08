#include "Shared/GuiPanel_RemoteClientTextureSourceComponent.h"
#include "RemoteClientTextureSourceComponent.h"

bool GuiPanel_RemoteClientTextureSourceComponent::init()
{
	return initTypedPropertyInterface<RemoteClientTextureSourceComponent>();
}
