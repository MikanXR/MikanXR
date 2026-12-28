// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#include "ColliderComponent.h"

ColliderComponent::ColliderComponent(MikanObjectWeakPtr owner)
	: TransformComponent(owner)
{
}

void ColliderComponent::setEnabled(bool bEnabled) { m_bEnabled= bEnabled; }

bool ColliderComponent::computeRayIntersection(const ColliderRaycastHitRequest& request,
											   ColliderRaycastHitResult& outResult) const
{
	outResult.hitValid= false;
	outResult.hitLocation= glm::vec3(0.f);
	outResult.hitNormal= glm::vec3(0.f);
	outResult.hitDistance= -1.f;
	outResult.hitPriority= m_priority;
	outResult.hitComponent.reset();

	return false;
}