// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "MkRendererFwd.h"

#include <string>

// Scales a texture into this object's own 8-bit RGBA framebuffer through a fullscreen
// quad. Every call runs on the main thread with the GL context current.
class OutputFrameBlit
{
public:
	// A vFlipped quad reverses the rows, for a texture that holds image row 0 at v=1. With bKeepAlpha the texture's
	// alpha is copied unblended into the framebuffer's, which otherwise comes out opaque.
	OutputFrameBlit(class IMkGraphicsContext* graphicsContext, const std::string& frameBufferName,
					const std::string& scopeName, bool bVFlipped, bool bKeepAlpha= false);

	// Creates the framebuffer, or resizes it, which discards what was drawn into it
	bool ensureFrameBuffer(int width, int height);
	void release();
	bool isValid() const { return m_frameBuffer && m_quadMesh; }

	int getWidth() const { return m_width; }
	int getHeight() const { return m_height; }

	// Draws the texture into the framebuffer. False when the framebuffer could not be bound.
	bool blitTexture(IMkTexturePtr texture);
	// The framebuffer's texture, which holds the last blit. Null before the framebuffer is created.
	IMkTexturePtr getColorTexture() const;

private:
	class IMkGraphicsContext* m_graphicsContext= nullptr;
	std::string m_frameBufferName;
	std::string m_scopeName;
	bool m_bVFlipped= false;
	bool m_bKeepAlpha= false;
	int m_width= 0;
	int m_height= 0;

	IMkFrameBufferPtr m_frameBuffer;
	IMkTriangulatedMeshPtr m_quadMesh;
};
