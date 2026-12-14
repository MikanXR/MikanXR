#version 330 core
uniform sampler2D rgbaTexture;

in vec2 vTexCoords;

out vec4 FragColor;

void main()
{
	vec4 t0 = texture(rgbaTexture, vTexCoords);
	vec3 t1 = t0.xyz;
	vec3 t2 = mix(t1 / 12.92, pow((t1 + 0.055) / 1.055, vec3(2.4)), greaterThan(t1, vec3(0.04045)));
	vec4 t3 = vec4(t2, t0.w);
	FragColor = t3;
}
