// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include "ComponentFwd.h"
#include "glm/ext/vector_float3.hpp"

struct ColliderRaycastHitRequest
{
	glm::vec3 rayOrigin;
	glm::vec3 rayDirection;
};

struct ColliderRaycastHitResult
{
	bool hitValid;
	float hitDistance;
	int hitPriority;
	glm::vec3 hitLocation= glm::vec3(0.f);
	glm::vec3 hitNormal= glm::vec3(0.f);
	ColliderComponentWeakPtr hitComponent;
	glm::vec3 closestVertexLocal= glm::vec3(0.f);
	glm::vec3 closestVertexWorld= glm::vec3(0.f);
	bool closestVertexValid;

	ColliderRaycastHitResult();
	const bool isHigherPriorityThan(const ColliderRaycastHitResult& other) const;
};
