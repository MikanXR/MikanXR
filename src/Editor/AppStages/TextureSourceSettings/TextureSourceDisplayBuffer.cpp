// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "TextureSourceSettings/TextureSourceDisplayBuffer.h"

#include <algorithm>

std::vector<eTextureSourceDisplayBufferType> getOfferedDisplayBuffers(bool bHasDepthAndShadowSources)
{
	std::vector<eTextureSourceDisplayBufferType> buffers= {eTextureSourceDisplayBufferType::Color,
														   eTextureSourceDisplayBufferType::Alpha};

	if (bHasDepthAndShadowSources)
	{
		buffers.push_back(eTextureSourceDisplayBufferType::Depth);
		buffers.push_back(eTextureSourceDisplayBufferType::Shadow);
	}

	return buffers;
}

bool isDisplayBufferOffered(eTextureSourceDisplayBufferType bufferType, bool bHasDepthAndShadowSources)
{
	const std::vector<eTextureSourceDisplayBufferType> buffers= getOfferedDisplayBuffers(bHasDepthAndShadowSources);

	return std::find(buffers.begin(), buffers.end(), bufferType) != buffers.end();
}

const char* getDisplayBufferName(eTextureSourceDisplayBufferType bufferType)
{
	switch (bufferType)
	{
	case eTextureSourceDisplayBufferType::Color:
		return "color";
	case eTextureSourceDisplayBufferType::Alpha:
		return "alpha";
	case eTextureSourceDisplayBufferType::Depth:
		return "depth";
	case eTextureSourceDisplayBufferType::Shadow:
		return "shadow";
	}

	return "color";
}

bool tryParseDisplayBufferName(const std::string& name, eTextureSourceDisplayBufferType& outBufferType)
{
	for (eTextureSourceDisplayBufferType bufferType :
		 {eTextureSourceDisplayBufferType::Color, eTextureSourceDisplayBufferType::Alpha,
		  eTextureSourceDisplayBufferType::Depth, eTextureSourceDisplayBufferType::Shadow})
	{
		if (name == getDisplayBufferName(bufferType))
		{
			outBufferType= bufferType;
			return true;
		}
	}

	return false;
}
