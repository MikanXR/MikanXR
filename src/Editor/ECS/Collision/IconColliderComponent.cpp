// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "IconColliderComponent.h"
#include "EditorObjectSystem.h"
#include "MikanObject.h"
#include "ViewportIcons.h"

namespace
{
// Icons draw over the scene, so they also win the pick over any geometry on the ray
const int k_iconColliderPriority= 1;
} // namespace

IconColliderComponent::IconColliderComponent(MikanObjectWeakPtr owner)
	: ColliderComponent(owner)
{
	setPriority(k_iconColliderPriority);
}

void IconColliderComponent::addToObject(MikanObjectPtr ownerObject)
{
	auto collider= ownerObject->addComponent<IconColliderComponent>();
	collider->attachToComponent(ownerObject->getRootComponent());
}

bool IconColliderComponent::computeRayIntersection(const ColliderRaycastHitRequest& request,
												   ColliderRaycastHitResult& outResult) const
{
	ColliderComponent::computeRayIntersection(request, outResult);

	auto editorSystem= getObjectSystemOfType<EditorObjectSystem>();
	if (!m_bEnabled || !editorSystem)
		return false;

	const glm::vec3 center= getWorldLocation();
	const float radius= editorSystem->getViewportIconWorldSize(center) * 0.5f;
	if (!ViewportIcons::intersectRay(request.rayOrigin, request.rayDirection, center, radius, outResult.hitDistance))
		return false;

	outResult.hitValid= true;
	outResult.hitLocation= center;
	outResult.hitNormal= -request.rayDirection;
	outResult.hitComponent= std::const_pointer_cast<ColliderComponent>(getSelfPtr<const ColliderComponent>());
	return true;
}
