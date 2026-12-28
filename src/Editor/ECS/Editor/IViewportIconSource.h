// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "glm/ext/vector_float3.hpp"

enum class eViewportIconKind : int
{
	spotLight,
	camera,
};

struct ViewportIcon
{
	eViewportIconKind kind= eViewportIconKind::spotLight;
	glm::vec3 worldPosition= glm::vec3(0.f);
	glm::vec3 color= glm::vec3(1.f);
	float alpha= 1.f;
};

// Implemented by a component the scene view marks with a screen-facing icon of a constant pixel
// size. The object also needs an IconColliderComponent for the icon to be clickable.
class IViewportIconSource
{
public:
	virtual ~IViewportIconSource() {}

	// False when the component has no icon to show right now
	virtual bool getViewportIcon(ViewportIcon& outIcon) const= 0;
};
