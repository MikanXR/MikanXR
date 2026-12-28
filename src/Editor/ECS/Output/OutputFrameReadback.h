// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "MkRendererFwd.h"

#include <cstdint>
#include <string>
#include <vector>

// Reads a texture back to the CPU without stalling the GPU. Each frame is drawn
// into this object's own 8-bit RGBA framebuffer through a fullscreen quad,
// scaling it to the framebuffer's size, and the framebuffer's color texture
// streams back through its double pixel buffer object, so the pixels handed back
// are always the previous blit's. Every call runs on the main thread with the GL
// context current.
class OutputFrameReadback
{
public:
	// A vFlipped quad reverses the rows, for a texture that holds image row 0 at v=1. With bKeepAlpha the texture's
	// alpha is copied unblended into the framebuffer's, which otherwise reads back opaque.
	OutputFrameReadback(class IMkGraphicsContext* graphicsContext, const std::string& frameBufferName,
						const std::string& scopeName, bool bVFlipped, bool bKeepAlpha= false);

	// Creates the framebuffer, or resizes it, which leaves nothing to read back
	// until the next blit after the resize
	bool ensureFrameBuffer(int width, int height);
	void release();
	bool isValid() const { return m_frameBuffer && m_quadMesh; }

	int getWidth() const { return m_width; }
	int getHeight() const { return m_height; }

	// Draws the texture into the framebuffer. False when the framebuffer could not be bound.
	bool blitTexture(IMkTexturePtr texture);
	// Copies the previous blit's pixels into the pixel buffer, rows from the
	// framebuffer's bottom row up. False on the first call after the framebuffer
	// is created, when there is no previous blit yet.
	bool copyPreviousPixels();

	const uint8_t* getPixels() const { return m_pixels.data(); }
	size_t getPixelByteCount() const { return m_pixels.size(); }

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
	std::vector<uint8_t> m_pixels;
};
