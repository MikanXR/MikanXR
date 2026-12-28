// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include <string>
#include <vector>

// Which of a texture source's buffers the settings stage draws
enum class eTextureSourceDisplayBufferType : int
{
	Color= 0,
	// The color buffer's alpha, as a gray
	Alpha,
	Depth,
	Shadow,
};

// The buffers the stage offers for a source: color and alpha for any, and depth and shadow
// for one that carries a client's
std::vector<eTextureSourceDisplayBufferType> getOfferedDisplayBuffers(bool bHasDepthAndShadowSources);
bool isDisplayBufferOffered(eTextureSourceDisplayBufferType bufferType, bool bHasDepthAndShadowSources);

// The untranslated name a command gives or is given a buffer by
const char* getDisplayBufferName(eTextureSourceDisplayBufferType bufferType);
bool tryParseDisplayBufferName(const std::string& name, eTextureSourceDisplayBufferType& outBufferType);
