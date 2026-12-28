// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "MkGL.h"

class SharedTextureLogger;

/// Draws an OpenGL client's half float color texture into an 8-bit one with the sRGB
/// transfer applied. A surface carries 8 bits a channel, and 8-bit color is sRGB encoded
/// where half float color is linear.
class SyphonGlColorEncoder
{
public:
	SyphonGlColorEncoder(SharedTextureLogger& logger);
	~SyphonGlColorEncoder();

	bool init();

	/// The 8-bit texture holding the encoded picture, row for row. 0 when the pass could
	/// not be drawn.
	GLuint encodeTexture(GLuint linearTexture);

private:
	bool ensureTarget(GLsizei width, GLsizei height);
	void dispose();

	SharedTextureLogger& m_logger;

	GLuint m_program= 0;
	GLuint m_vertexArray= 0;
	GLuint m_framebuffer= 0;
	GLuint m_targetTexture= 0;
	GLsizei m_targetWidth= 0;
	GLsizei m_targetHeight= 0;
};
