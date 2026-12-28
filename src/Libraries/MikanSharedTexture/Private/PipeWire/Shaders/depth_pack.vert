// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#version 450

// A triangle that covers the target, from the vertex index alone

layout(location = 0) out vec2 uv;

void main()
{
	uv = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
	gl_Position = vec4(uv * 2.0 - 1.0, 0.0, 1.0);
}
