#version 330 core
uniform sampler2D rgbaTexture;
uniform float alphaCutoff;

in vec2 vTexCoords;

out vec4 FragColor;

void main()
{
	vec4 t0 = texture(rgbaTexture, vTexCoords);
	vec3 t1 = t0.xyz;
	vec3 t2 = mix(vec3(0.0), t1 / vec3(t0.w), notEqual(vec3(t0.w), vec3(0.0)));
	vec3 t3 = mix(t2 / 12.92, pow((t2 + 0.055) / 1.055, vec3(2.4)), greaterThan(t2, vec3(0.04045)));
	vec4 t4 = vec4(t3, 1.0);
	if (alphaCutoff > 0.0 && t0.w < alphaCutoff)
		discard;
	FragColor = t4;
}
