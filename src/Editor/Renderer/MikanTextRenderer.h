// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include "IMkGraphicsContext.h"
#include "MikanRendererFwd.h"
#include "TextStyle.h"

#include <vector>

#include "glm/ext/vector_float2.hpp"

//-- drawing methods -----
void drawTextAtWorldPosition(IMkGraphicsContext* graphicsContext, const TextStyle& style, const glm::vec3& position,
							 const wchar_t* format, ...);
// The same, moved down the screen by a pixel distance, to clear an icon drawn at the position
void drawTextBelowWorldPosition(IMkGraphicsContext* graphicsContext, const TextStyle& style, const glm::vec3& position,
								float pixelsBelow, const wchar_t* format, ...);
void drawTextAtScreenPosition(IMkGraphicsContext* graphicsContext, const TextStyle& style,
							  const glm::vec2& screenCoords, const wchar_t* format, ...);
void drawTextAtCameraPosition(IMkGraphicsContext* graphicsContext, const TextStyle& style, const float cameraWidth,
							  const float cameraHeight, const glm::vec2& cameraCoords, const wchar_t* format, ...);
void drawTextAtTrackerPosition(IMkGraphicsContext* graphicsContext, const TextStyle& style, const float trackerWidth,
							   const float trackerHeight, const glm::vec2& trackerCoords, const wchar_t* format, ...);