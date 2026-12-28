// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#version 450

// Packs a float depth image into RGBA8 as linear eye depth normalized between the near and
// far planes, the encoding every depth sender carries

layout(set = 0, binding = 0) uniform sampler2D inputDepth;

layout(push_constant) uniform PackParameters
{
	float zNear;
	float zFar;
	// 0 for device depth in [0, 1], 1 for linear scene depth
	int bIsSceneDepth;
} parameters;

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 packedDepth;

void main()
{
	float eyeDepth = texture(inputDepth, uv).r;
	if (parameters.bIsSceneDepth == 0)
	{
		eyeDepth = parameters.zNear * parameters.zFar / (parameters.zFar - eyeDepth * (parameters.zFar - parameters.zNear));
	}

	// 1.0 does not survive the encoding, so the far plane is clamped just under it
	float zNorm = min((eyeDepth - parameters.zNear) / (parameters.zFar - parameters.zNear), 0.999999);

	vec4 encodedValue = fract(vec4(1.0, 255.0, 65025.0, 16581375.0) * zNorm);
	encodedValue -= encodedValue.yzww * vec4(1.0 / 255.0, 1.0 / 255.0, 1.0 / 255.0, 0.0);

	packedDepth = encodedValue;
}
