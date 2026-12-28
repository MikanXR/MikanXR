// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

// The shadow shader of the Vulkan test harness, compiled to SPIR-V by dxc at build time.
// A full-screen triangle made from the vertex index, and a pixel shader that writes the share of
// the light each pixel of the picture keeps. The constants arrive as the GLM memory of
// TestShadowConstants, so worldToBox is applied column-vector style (mul(M, v)) as in cube.hlsl.

struct PS_INPUT
{
	float4 pos : SV_POSITION;
	[[vk::location(0)]] float2 uv : TEXCOORD0;
};

struct ShadowConstants
{
	float4x4 worldToBox;
	float4 boxHalfExtents;
	float4 cameraPosition;
	float4 rayTopLeft;
	float4 rayAcross;
	float4 rayDown;
	float4 floorPoint;
	float4 floorNormal;
	float4 wallPoint;
	float4 wallNormal;
	float4 lightDirection;
};
[[vk::binding(0, 0)]] ConstantBuffer<ShadowConstants> constants;

// One triangle covering the target. Vulkan's NDC y points down and the viewport maps y= -1 to the
// target's first row, which is the top of the picture, so a uv of (0, 0) is the picture's top left.
PS_INPUT vs_main(uint vertexId : SV_VertexID)
{
	const float2 uv= float2((vertexId << 1) & 2, vertexId & 2);

	PS_INPUT output= (PS_INPUT)0;
	output.pos= float4(uv * 2.0 - 1.0, 0.0, 1.0);
	output.uv= uv;

	return output;
}

// segShadow and boxSoftShadow are from "Analytic fake soft shadow for boxes" by Inigo Quilez.
//
// The MIT License
// Copyright (c) 2018 Inigo Quilez
// Permission is hereby granted, free of charge, to any person obtaining a copy of this software
// and associated documentation files (the "Software"), to deal in the Software without
// restriction, including without limitation the rights to use, copy, modify, merge, publish,
// distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the
// Software is furnished to do so, subject to the following conditions: The above copyright
// notice and this permission notice shall be included in all copies or substantial portions of
// the Software. THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A
// PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE
// LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
// OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
// DEALINGS IN THE SOFTWARE.
float dot2(float3 v) { return dot(v, v); }

float segShadow(float3 ro, float3 rd, float3 pa, float sh)
{
	const float dm= dot(rd.yz, rd.yz);
	const float k1= (ro.x - pa.x) * dm;
	const float k2= (ro.x + pa.x) * dm;
	const float2 k5= (ro.yz + pa.yz) * dm;
	const float k3= dot(ro.yz + pa.yz, rd.yz);
	const float2 k4= (pa.yz + pa.yz) * rd.yz;
	const float2 k6= (pa.yz + pa.yz) * dm;

	for (int i= 0; i < 4; i++)
	{
		const float2 s= float2(i & 1, i >> 1);
		const float t= dot(s, k4) - k3;

		if (t > 0.0)
			sh= min(sh, dot2(float3(clamp(-rd.x * t, k1, k2), k5 - k6 * s) + rd * t) / (t * t));
	}

	return sh;
}

// The light that reaches ro from the direction rd past a box of half extents rad, 0 for none
// and 1 for all of it. txx takes world space to the box's space, and sk sharpens the edge.
float boxSoftShadow(float3 ro, float3 rd, float4x4 txx, float3 rad, float sk)
{
	const float3 rdd= mul(txx, float4(rd, 0.0)).xyz;
	const float3 roo= mul(txx, float4(ro, 1.0)).xyz;

	const float3 m= 1.0 / rdd;
	const float3 n= m * roo;
	const float3 k= abs(m) * rad;
	const float3 t1= -n - k;
	const float3 t2= -n + k;

	const float tN= max(max(t1.x, t1.y), t1.z);
	const float tF= min(min(t2.x, t2.y), t2.z);
	if (tN < tF && tF > 0.0)
		return 0.0;

	float sh= 1.0;
	sh= segShadow(roo.xyz, rdd.xyz, rad.xyz, sh);
	sh= segShadow(roo.yzx, rdd.yzx, rad.yzx, sh);
	sh= segShadow(roo.zxy, rdd.zxy, rad.zxy, sh);
	sh= clamp(sk * sqrt(sh), 0.0, 1.0);
	return sh * sh * (3.0 - 2.0 * sh);
}

// The distance along the ray to the front of a plane, negative when the ray does not reach it
float planeHit(float3 ro, float3 rd, float3 planePoint, float3 planeNormal)
{
	const float facing= dot(rd, planeNormal);
	if (facing > -0.00001)
		return -1.0;

	return dot(planePoint - ro, planeNormal) / facing;
}

// The share of the light each pixel of the picture keeps: white, but for where the pixel's view
// ray lands on the floor or the wall inside the box's shadow
float4 ps_main(PS_INPUT input) : SV_TARGET
{
	const float3 ro= constants.cameraPosition.xyz;
	const float3 rd= normalize(constants.rayTopLeft.xyz + input.uv.x * constants.rayAcross.xyz
							   + input.uv.y * constants.rayDown.xyz);

	const float floorDistance= planeHit(ro, rd, constants.floorPoint.xyz, constants.floorNormal.xyz);
	const float wallDistance= planeHit(ro, rd, constants.wallPoint.xyz, constants.wallNormal.xyz);

	// The nearer of the two is the one the camera sees
	float hitDistance= floorDistance;
	float3 hitNormal= constants.floorNormal.xyz;
	if (wallDistance > 0.0 && (floorDistance <= 0.0 || wallDistance < floorDistance))
	{
		hitDistance= wallDistance;
		hitNormal= constants.wallNormal.xyz;
	}

	float light= 1.0;
	if (hitDistance > 0.0)
	{
		const float3 hitPoint= ro + rd * hitDistance;
		const float lit= boxSoftShadow(hitPoint + 0.01 * hitNormal, constants.lightDirection.xyz,
									   constants.worldToBox, constants.boxHalfExtents.xyz, 4.0);

		light= lerp(constants.lightDirection.w, 1.0, lit);
	}

	return float4(light, light, light, 1.0);
}
