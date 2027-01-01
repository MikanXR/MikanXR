// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "OutputFrameReadback.h"
#include "IMkTexture.h"

OutputFrameReadback::OutputFrameReadback(IMkGraphicsContext* graphicsContext, const std::string& frameBufferName,
										 const std::string& scopeName, bool bVFlipped, bool bKeepAlpha)
	: m_blit(graphicsContext, frameBufferName, scopeName, bVFlipped, bKeepAlpha)
{
}

bool OutputFrameReadback::ensureFrameBuffer(int width, int height)
{
	if (!m_blit.ensureFrameBuffer(width, height))
		return false;

	m_pixels.resize(static_cast<size_t>(width) * height * 4);

	return true;
}

void OutputFrameReadback::release()
{
	m_blit.release();
	m_pixels.clear();
}

bool OutputFrameReadback::blitTexture(IMkTexturePtr texture) { return m_blit.blitTexture(texture); }

bool OutputFrameReadback::copyPreviousPixels()
{
	// Queues this blit's transfer and hands back the previous one's, which the GPU
	// has had a whole frame to finish, so the copy does not wait on it
	IMkTexturePtr colorTexture= m_blit.getColorTexture();
	return colorTexture && colorTexture->copyTextureIntoBuffer(m_pixels.data(), m_pixels.size());
}
