// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "MikanMathTypes.h"

#include <glm/glm.hpp>

struct MikanCameraNewFrameEvent;

// What a backend's shadow pass uploads to its fragment shader. Every member is a float4 or a
// float4x4, so the block has the same layout in each shading language.
struct TestShadowConstants
{
	// World space to the cube's own space, where it is an axis aligned box about the origin
	glm::mat4 worldToBox;
	glm::vec4 boxHalfExtents;

	// The view ray through the picture at (u, v), from (0, 0) at its top left to (1, 1) at its
	// bottom right, is rayTopLeft + u * rayAcross + v * rayDown, from cameraPosition
	glm::vec4 cameraPosition;
	glm::vec4 rayTopLeft;
	glm::vec4 rayAcross;
	glm::vec4 rayDown;

	// The two planes that catch the shadow, each a point on it and its normal
	glm::vec4 floorPoint;
	glm::vec4 floorNormal;
	glm::vec4 wallPoint;
	glm::vec4 wallNormal;

	// xyz points at the light. w is the light a fully shadowed pixel keeps.
	glm::vec4 lightDirection;
};

// The backends hand the block to their shaders as it lies in memory: one float4x4, then ten float4
static_assert(sizeof(TestShadowConstants) == sizeof(float) * (16 + 10 * 4), "TestShadowConstants has padding");

// The shadow scene: the cube over a floor and in front of a wall that are never drawn, and only
// catch its shadow. The rig is placed in front of a camera once and then stays in the world, so
// the shadow of a tracked camera's take stays where it fell.
class TestShadowScene
{
public:
	inline bool isPlaced() const { return m_bIsPlaced; }
	inline void requestPlacement() { m_bIsPlaced= false; }

	// Puts the rig in front of the camera, level with the world's up axis
	void placeFromCamera(const MikanCameraNewFrameEvent& newFrameEvent);

	// The cube's world transform, the cube's offset being along the rig's right, up and forward
	glm::mat4 getCubeTransform(const MikanVector3f& cubeOffset, float timeSeconds) const;

	TestShadowConstants makeConstants(const MikanCameraNewFrameEvent& newFrameEvent, const MikanVector3f& cubeOffset,
									  float timeSeconds) const;

private:
	glm::mat4 getCubePose(const MikanVector3f& cubeOffset, float timeSeconds) const;

	bool m_bIsPlaced= false;
	glm::vec3 m_origin= glm::vec3(0.0f);
	glm::vec3 m_right= glm::vec3(1.0f, 0.0f, 0.0f);
	glm::vec3 m_up= glm::vec3(0.0f, 1.0f, 0.0f);
	glm::vec3 m_forward= glm::vec3(0.0f, 0.0f, -1.0f);
};
