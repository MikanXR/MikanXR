// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include "MkRendererFwd.h"
#include "MkRendererExport.h"

#include "glm/ext/vector_float2.hpp"
#include "glm/ext/vector_float3.hpp"
#include "glm/ext/vector_int2.hpp"

#include <string>

#define TEXT_STYLE_NORMAL 0x00
#define TEXT_STYLE_BOLD 0x01
#define TEXT_STYLE_ITALIC 0x02
#define TEXT_STYLE_UNDERLINE 0x04
#define TEXT_STYLE_STRIKETHROUGH 0x08

enum class eHorizontalTextAlignment : int
{
	Left,
	Middle,
	Right
};

enum class eVerticalTextAlignment : int
{
	Top,
	Middle,
	Bottom
};

struct TextStyle
{
	std::string fontName;
	int pointSize;
	unsigned int styleBitmask; // TEXT_STYLE_BOLD | TEXT_STYLE_ITALIC | ...
	eHorizontalTextAlignment horizontalAlignment;
	eVerticalTextAlignment verticalAlignment;
	glm::vec3 color;
	bool hasShadow;
	glm::vec3 shadowColor;
	glm::ivec2 shadowOffset; // pixels, positive = right/down
	float shadowOpacity;     // [0, 1]
};

class IMkFontManager
{
public:
	virtual ~IMkFontManager() {}

	virtual bool startup()= 0;
	virtual void garbageCollect()= 0;
	virtual void shutdown()= 0;

	virtual IMkTexturePtr fetchBakedText(const TextStyle& style, const std::wstring& text)= 0;
};

class IMkTextRenderer
{
public:
	virtual ~IMkTextRenderer() {}

	virtual bool startup()= 0;
	virtual void render()= 0;
	virtual void shutdown()= 0;

	virtual void addTextAtScreenPosition(const TextStyle& style, const glm::vec2& screenCoords,
										 const std::wstring& text)= 0;
};

MIKAN_RENDERER_FUNC(IMkTextRendererPtr) createMkTextRenderer(IMkGraphicsContext* ownerContext,
															 IMkFontManager* fontManager);