// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "ViewportIcons.h"
#include "Colors.h"

#include "imgui.h"

#include "glm/ext/vector_float4.hpp"
#include "glm/geometric.hpp"

#include <algorithm>

namespace
{
// The eye depth an icon needs to show. An orthographic projection's w is always 1.
const float k_minEyeDepth= 0.1f;

ImU32 toImColor(const glm::vec3& color, float alpha)
{
	return ImGui::ColorConvertFloat4ToU32(ImVec4(color.r, color.g, color.b, alpha));
}

glm::vec3 getHighlightColor(eSelectionOutlineState state)
{
	switch (state)
	{
	case eSelectionOutlineState::transformGizmoBound:
		return Colors::GreenYellow;
	case eSelectionOutlineState::selected:
		return Colors::Yellow;
	case eSelectionOutlineState::hovered:
	default:
		return Colors::LightGray;
	}
}

// A side-on camera: a rounded body with the lens hood flaring out of its right side
void drawCameraShape(ImDrawList* drawList, const ImVec2& topLeft, float size, ImU32 color)
{
	auto at= [&](float x, float y) { return ImVec2(topLeft.x + size * x, topLeft.y + size * y); };

	drawList->AddRectFilled(at(0.f, 0.2f), at(0.64f, 0.8f), color, size * 0.1f);
	drawList->AddTriangleFilled(at(0.6f, 0.5f), at(1.f, 0.24f), at(1.f, 0.76f), color);
}

// A stage lamp aimed down and to the right: a filled hood with an open beam widening out of it
void drawSpotLightShape(ImDrawList* drawList, const ImVec2& topLeft, float size, ImU32 color)
{
	const float k_diagonal= 0.70710678f;
	// The point a distance along the aim and to its side from the hood's center, in icon sizes
	auto at= [&](float along, float side)
	{
		return ImVec2(topLeft.x + size * (0.3f + k_diagonal * (along + side)),
					  topLeft.y + size * (0.3f + k_diagonal * (along - side)));
	};

	drawList->AddQuadFilled(at(-0.2f, 0.19f), at(0.2f, 0.19f), at(0.2f, -0.19f), at(-0.2f, -0.19f), color);

	const ImVec2 beam[4]= {at(0.2f, -0.19f), at(0.7f, -0.36f), at(0.7f, 0.36f), at(0.2f, 0.19f)};
	drawList->AddPolyline(beam, 4, color, ImDrawFlags_None, std::max(size * 0.1f, 1.f));
}
} // namespace

namespace ViewportIcons
{
bool projectToPixel(const glm::mat4& viewProjection, const glm::vec2& viewportSize, const glm::vec3& worldPosition,
					glm::vec2& outPixel)
{
	const glm::vec4 clip= viewProjection * glm::vec4(worldPosition, 1.f);
	if (clip.w < k_minEyeDepth)
		return false;

	const glm::vec2 ndc= glm::vec2(clip) / clip.w;
	if (glm::any(glm::greaterThan(glm::abs(ndc), glm::vec2(1.f))))
		return false;

	outPixel= glm::vec2((ndc.x + 1.f) * 0.5f, (1.f - ndc.y) * 0.5f) * viewportSize;
	return true;
}

float computeWorldLength(const glm::mat4& projection, const glm::mat4& view, float viewportHeight,
						 const glm::vec3& worldPosition, float pixelLength)
{
	const float clipW= (projection * view * glm::vec4(worldPosition, 1.f)).w;
	const float pixelsPerMeterAtUnitDepth= projection[1][1] * viewportHeight * 0.5f;
	if (clipW < k_minEyeDepth || pixelsPerMeterAtUnitDepth <= 0.f)
		return 0.f;

	return pixelLength * clipW / pixelsPerMeterAtUnitDepth;
}

bool intersectRay(const glm::vec3& rayOrigin, const glm::vec3& rayDirection, const glm::vec3& center, float radius,
				  float& outDistance)
{
	const glm::vec3 direction= glm::normalize(rayDirection);
	const float distance= glm::dot(center - rayOrigin, direction);
	if (radius <= 0.f || distance < 0.f || glm::length(rayOrigin + direction * distance - center) > radius)
		return false;

	outDistance= distance;
	return true;
}

void draw(ImDrawList* drawList, const ImVec2& center, float size, const ViewportIconTarget& target)
{
	const float halfSize= size * 0.5f;
	const ImVec2 topLeft(center.x - halfSize, center.y - halfSize);

	if (target.bHighlighted)
	{
		const float margin= size * 0.2f;
		drawList->AddRect(ImVec2(topLeft.x - margin, topLeft.y - margin),
						  ImVec2(topLeft.x + size + margin, topLeft.y + size + margin),
						  toImColor(getHighlightColor(target.state), 1.f), size * 0.2f, ImDrawFlags_None,
						  std::max(size * 0.08f, 1.f));
	}

	const ImU32 color= toImColor(target.icon.color, target.icon.alpha);
	switch (target.icon.kind)
	{
	case eViewportIconKind::spotLight:
		drawSpotLightShape(drawList, topLeft, size, color);
		break;
	case eViewportIconKind::camera:
		drawCameraShape(drawList, topLeft, size, color);
		break;
	}
}
} // namespace ViewportIcons
