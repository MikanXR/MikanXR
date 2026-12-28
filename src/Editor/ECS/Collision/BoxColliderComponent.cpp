// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#include "BoxColliderComponent.h"
#include "MikanObject.h"
#include "MathGLM.h"

BoxColliderComponent::BoxColliderComponent(MikanObjectWeakPtr owner)
	: ColliderComponent(owner)
{
}

bool BoxColliderComponent::computeRayIntersection(const ColliderRaycastHitRequest& request,
												  ColliderRaycastHitResult& outResult) const
{
	outResult.hitValid= false;
	outResult.hitLocation= glm::vec3(0.f);
	outResult.hitNormal= glm::vec3(0.f);
	outResult.hitDistance= -1.f;
	outResult.hitPriority= m_priority;
	outResult.hitComponent.reset();

	if (!m_bEnabled)
		return false;

	// Min then max. The slab test's parallel-ray branch reads the bounds by
	// name, so swapping them rejects every ray that runs along a face, which is
	// every ray in an axis-aligned orthographic view.
	outResult.hitValid= glm_intersect_obb_with_ray(request.rayOrigin, request.rayDirection, m_halfExtents * -1.f,
												   m_halfExtents, getWorldTransform(), outResult.hitDistance,
												   outResult.hitLocation, outResult.hitNormal);

	if (outResult.hitValid)
	{
		outResult.hitComponent= std::const_pointer_cast<ColliderComponent>(getSelfPtr<const ColliderComponent>());
	}

	return outResult.hitValid;
}