#include "AppStage.h"
#include "Shared/GuiPanel_ClientTextureSourceComponent.h"
#include "ClientTextureSourceComponent.h"

bool GuiPanel_ClientTextureSourceComponent::init()
{
	return initTypedPropertyInterface<ClientTextureSourceComponent>();
}
