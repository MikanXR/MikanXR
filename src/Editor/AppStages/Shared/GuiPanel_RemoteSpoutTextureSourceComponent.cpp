#include "Shared/GuiPanel_RemoteSpoutTextureSourceComponent.h"
#include "RemoteSpoutTextureSourceComponent.h"

bool GuiPanel_RemoteSpoutTextureSourceComponent::init()
{
	return initTypedPropertyInterface<RemoteSpoutTextureSourceComponent>();
}
