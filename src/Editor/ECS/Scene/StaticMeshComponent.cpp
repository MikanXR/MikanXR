// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#include "IMkStaticMeshInstance.h"
#include "StaticMeshComponent.h"
#include "MikanObject.h"

StaticMeshComponent::StaticMeshComponent(MikanObjectWeakPtr owner)
	: TransformComponent(owner)
{
}

IMkStaticMeshInstancePtr StaticMeshComponent::getStaticMesh() const
{
	return std::dynamic_pointer_cast<IMkStaticMeshInstance>(m_sceneRenderable);
}

void StaticMeshComponent::setStaticMesh(IMkStaticMeshInstancePtr meshInstance)
{
	m_sceneRenderable= meshInstance;
	// A mesh set on a component already placed takes its transform now, not at the component's next move
	refreshSceneRenderableModelMatrix();

	if (OnMeshChanged)
	{
		StaticMeshComponentWeakPtr meshComponent= getSelfWeakPtr<StaticMeshComponent>();

		OnMeshChanged(meshComponent);
	}
}
