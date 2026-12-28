// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "IViewportIconSource.h"
#include "SelectionOutlineRenderer.h"

#include "glm/ext/matrix_float4x4.hpp"
#include "glm/ext/vector_float2.hpp"

struct ImDrawList;
struct ImVec2;

// An icon ready to draw: what its component reported plus how its object is highlighted
struct ViewportIconTarget
{
	ViewportIcon icon;
	bool bHighlighted= false;
	// Only meaningful while highlighted
	eSelectionOutlineState state= eSelectionOutlineState::hovered;
};

namespace ViewportIcons
{
// The pixel a world position lands on, from the top left of the viewport. False when the position
// is behind the eye, right at it (the camera the viewport looks through), or off the viewport.
bool projectToPixel(const glm::mat4& viewProjection, const glm::vec2& viewportSize, const glm::vec3& worldPosition,
					glm::vec2& outPixel);

// The world size that covers pixelLength pixels at a world position, 0 where projectToPixel
// refuses the position for its depth
float computeWorldLength(const glm::mat4& projection, const glm::mat4& view, float viewportHeight,
						 const glm::vec3& worldPosition, float pixelLength);

// Whether a ray passes within radius of center, with the distance along the ray where it is closest
bool intersectRay(const glm::vec3& rayOrigin, const glm::vec3& rayDirection, const glm::vec3& center, float radius,
				  float& outDistance);

void draw(ImDrawList* drawList, const ImVec2& center, float size, const ViewportIconTarget& target);
} // namespace ViewportIcons
