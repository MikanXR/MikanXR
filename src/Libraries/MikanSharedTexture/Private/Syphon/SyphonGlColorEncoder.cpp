// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "SyphonGlColorEncoder.h"

#include "SharedTextureLogger.h"

#include <string>

namespace
{
// One triangle that covers the target
const char* k_encodeVertexShader= R"(
	#version 330 core

	void main()
	{
		vec2 corner= vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
		gl_Position= vec4(corner * 2.0 - 1.0, 0.0, 1.0);
	}
)";

const char* k_encodeFragmentShader= R"(
	#version 330 core

	uniform sampler2D InputTexture;

	out vec4 FragColor;

	void main()
	{
		vec4 linearColor= clamp(texelFetch(InputTexture, ivec2(gl_FragCoord.xy), 0), 0.0, 1.0);

		vec3 toe= linearColor.rgb * 12.92;
		vec3 curve= 1.055 * pow(linearColor.rgb, vec3(1.0 / 2.4)) - 0.055;
		FragColor= vec4(mix(toe, curve, step(vec3(0.0031308), linearColor.rgb)), linearColor.a);
	}
)";

GLuint compileShader(SharedTextureLogger& logger, GLenum shaderType, const char* source)
{
	const GLuint shader= glCreateShader(shaderType);
	glShaderSource(shader, 1, &source, nullptr);
	glCompileShader(shader);

	GLint bCompiled= GL_FALSE;
	glGetShaderiv(shader, GL_COMPILE_STATUS, &bCompiled);
	if (bCompiled != GL_TRUE)
	{
		GLchar infoLog[512]= {};
		glGetShaderInfoLog(shader, sizeof(infoLog), nullptr, infoLog);
		logger.log(SharedTextureLogLevel::error,
				   std::string("SyphonGlColorEncoder: the encode shader did not compile: ") + infoLog);
		glDeleteShader(shader);
		return 0;
	}

	return shader;
}

// The encode pass draws inside its host's context, so everything it changes is put back
class EncodePassStateGuard
{
public:
	EncodePassStateGuard()
	{
		glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &m_readFramebuffer);
		glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &m_drawFramebuffer);
		glGetIntegerv(GL_VIEWPORT, m_viewport);
		glGetIntegerv(GL_CURRENT_PROGRAM, &m_program);
		glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &m_vertexArray);
		glGetIntegerv(GL_ACTIVE_TEXTURE, &m_activeTexture);
		glActiveTexture(GL_TEXTURE0);
		glGetIntegerv(GL_TEXTURE_BINDING_2D, &m_texture2d);
		glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &m_unpackBuffer);
		glGetBooleanv(GL_COLOR_WRITEMASK, m_colorMask);

		// A bound unpack buffer would be read as the target's first contents, and a color
		// mask would cut what the pass writes
		glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

		for (int index= 0; index < k_capabilityCount; ++index)
		{
			m_bCapabilityEnabled[index]= glIsEnabled(k_capabilities[index]) == GL_TRUE;
			glDisable(k_capabilities[index]);
		}
	}

	~EncodePassStateGuard()
	{
		for (int index= 0; index < k_capabilityCount; ++index)
		{
			if (m_bCapabilityEnabled[index])
				glEnable(k_capabilities[index]);
		}

		glColorMask(m_colorMask[0], m_colorMask[1], m_colorMask[2], m_colorMask[3]);
		glBindBuffer(GL_PIXEL_UNPACK_BUFFER, (GLuint)m_unpackBuffer);
		glBindTexture(GL_TEXTURE_2D, (GLuint)m_texture2d);
		glActiveTexture((GLenum)m_activeTexture);
		glBindVertexArray((GLuint)m_vertexArray);
		glUseProgram((GLuint)m_program);
		glViewport(m_viewport[0], m_viewport[1], m_viewport[2], m_viewport[3]);
		glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)m_readFramebuffer);
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)m_drawFramebuffer);
	}

	EncodePassStateGuard(const EncodePassStateGuard&)= delete;
	EncodePassStateGuard& operator=(const EncodePassStateGuard&)= delete;

private:
	// Each of these would cut, mix or convert what the pass writes
	static constexpr int k_capabilityCount= 6;
	static constexpr GLenum k_capabilities[k_capabilityCount]= {GL_BLEND,        GL_DEPTH_TEST,   GL_CULL_FACE,
																GL_SCISSOR_TEST, GL_STENCIL_TEST, GL_FRAMEBUFFER_SRGB};

	GLint m_readFramebuffer= 0;
	GLint m_drawFramebuffer= 0;
	GLint m_viewport[4]= {};
	GLint m_program= 0;
	GLint m_vertexArray= 0;
	GLint m_activeTexture= 0;
	GLint m_texture2d= 0;
	GLint m_unpackBuffer= 0;
	GLboolean m_colorMask[4]= {};
	bool m_bCapabilityEnabled[k_capabilityCount]= {};
};
} // namespace

SyphonGlColorEncoder::SyphonGlColorEncoder(SharedTextureLogger& logger)
	: m_logger(logger)
{
}

SyphonGlColorEncoder::~SyphonGlColorEncoder() { dispose(); }

bool SyphonGlColorEncoder::init()
{
	const GLuint vertexShader= compileShader(m_logger, GL_VERTEX_SHADER, k_encodeVertexShader);
	const GLuint fragmentShader= compileShader(m_logger, GL_FRAGMENT_SHADER, k_encodeFragmentShader);
	if (vertexShader != 0 && fragmentShader != 0)
	{
		m_program= glCreateProgram();
		glAttachShader(m_program, vertexShader);
		glAttachShader(m_program, fragmentShader);
		glLinkProgram(m_program);

		GLint bLinked= GL_FALSE;
		glGetProgramiv(m_program, GL_LINK_STATUS, &bLinked);
		if (bLinked != GL_TRUE)
		{
			m_logger.log(SharedTextureLogLevel::error, "SyphonGlColorEncoder: the encode program did not link");
			glDeleteProgram(m_program);
			m_program= 0;
		}
	}
	if (vertexShader != 0)
		glDeleteShader(vertexShader);
	if (fragmentShader != 0)
		glDeleteShader(fragmentShader);
	if (m_program == 0)
		return false;

	// A core profile draws nothing without a vertex array bound, even one with no attributes
	glGenVertexArrays(1, &m_vertexArray);
	glGenFramebuffers(1, &m_framebuffer);

	return true;
}

GLuint SyphonGlColorEncoder::encodeTexture(GLuint linearTexture)
{
	if (m_program == 0 || linearTexture == 0)
		return 0;

	EncodePassStateGuard stateGuard;

	GLint width= 0;
	GLint height= 0;
	glBindTexture(GL_TEXTURE_2D, linearTexture);
	glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &width);
	glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &height);
	if (width <= 0 || height <= 0 || !ensureTarget(width, height))
		return 0;

	glBindFramebuffer(GL_FRAMEBUFFER, m_framebuffer);
	glViewport(0, 0, width, height);
	glUseProgram(m_program);
	glBindTexture(GL_TEXTURE_2D, linearTexture);
	glUniform1i(glGetUniformLocation(m_program, "InputTexture"), 0);
	glBindVertexArray(m_vertexArray);
	glDrawArrays(GL_TRIANGLES, 0, 3);

	return m_targetTexture;
}

bool SyphonGlColorEncoder::ensureTarget(GLsizei width, GLsizei height)
{
	if (m_targetTexture != 0 && m_targetWidth == width && m_targetHeight == height)
		return true;

	if (m_targetTexture != 0)
		glDeleteTextures(1, &m_targetTexture);

	glGenTextures(1, &m_targetTexture);
	glBindTexture(GL_TEXTURE_2D, m_targetTexture);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	m_targetWidth= width;
	m_targetHeight= height;

	glBindFramebuffer(GL_FRAMEBUFFER, m_framebuffer);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_targetTexture, 0);
	if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
	{
		m_logger.log(SharedTextureLogLevel::error, "SyphonGlColorEncoder: the encode target is not complete");
		return false;
	}

	return true;
}

void SyphonGlColorEncoder::dispose()
{
	if (m_targetTexture != 0)
		glDeleteTextures(1, &m_targetTexture);
	if (m_framebuffer != 0)
		glDeleteFramebuffers(1, &m_framebuffer);
	if (m_vertexArray != 0)
		glDeleteVertexArrays(1, &m_vertexArray);
	if (m_program != 0)
		glDeleteProgram(m_program);

	m_targetTexture= 0;
	m_framebuffer= 0;
	m_vertexArray= 0;
	m_program= 0;
}
