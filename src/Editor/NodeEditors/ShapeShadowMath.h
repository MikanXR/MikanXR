// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

// The math of the compositor's shape shadow pass that needs no GL or ECS: each light's frustum, a working buffer
// pixel's world position from its depth, and how the lights share the darkening.
namespace ShapeShadowMath
{
// At most this many lights draw a shadow map, the brightest first
constexpr size_t k_maxShadowLights= 4;

// The lighting estimate's l1/l0 under which its dominant direction casts no shadow. The near-ambient office plate
// measures 0.23 to 0.31 across seeds with a direction that moves 8 to 17 degrees between them and 21 to 44 degrees
// between image halves, and the directional still life measures 1.06 to 1.13. 0.5 sits clear of both.
constexpr float k_minEstimateDirectionality= 0.5f;

// The view and projection one light's shadow map is drawn and read through
struct ShadowLightFrustum
{
	glm::mat4 view= glm::mat4(1.f);
	glm::mat4 projection= glm::mat4(1.f);
	float zNear= 0.f;
	float zFar= 0.f;
	bool bOrthographic= false;
};

// A spot light's perspective map: from the light's position along its local -Z with its local +Y up, the full cone
// angle as the field of view, square. Its far plane is the cone's range or, when the casters' axis aligned world box
// reaches farther, the box's farthest corner with a margin, so every caster inside the cone lands in the map. An empty
// box (a min above its max) leaves the range alone. False for a transform with no axes or a far plane too short to
// hold the near plane.
bool computeSpotLightFrustum(const glm::mat4& lightWorldTransform, float coneAngleDegrees, float coneRangeMeters,
							 const glm::vec3& casterBoundsMin, const glm::vec3& casterBoundsMax,
							 ShadowLightFrustum& outFrustum);

// An orthographic map looking along travelDirection, the way the light goes, fitted around an axis aligned world box
// with a margin. False for a zero direction or an empty box.
bool computeDirectionalFrustum(const glm::vec3& travelDirection, const glm::vec3& boundsMin, const glm::vec3& boundsMax,
							   ShadowLightFrustum& outFrustum);

// The world position of a working buffer pixel: uv in [0, 1] over the buffer, the hardware depth stored there, and the
// inverse of the view projection the depth was written through
glm::vec3 computeWorldPositionFromDepth(const glm::vec2& uv, float hardwareDepth,
										const glm::mat4& inverseViewProjection);

// The hardware depth the linear to hardware depth material writes for a linear [0, 1] depth measured between the near
// and far planes of the given projection, as WriteDepthNode stores a stencil or client depth
float computeHardwareDepthFromLinearDepth(float linearDepth, const glm::mat4& projection);

// A spot light's brightness: its largest color byte as a fraction of full output, times its maximum wattage
float computeSpotLightBrightness(uint8_t red, uint8_t green, uint8_t blue, float maxWattage);

// The lights that cast, brightest first and at most k_maxShadowLights of them, skipping any with no brightness, each
// with its brightness over the sum of the chosen ones' brightness. A light that cannot cast (no map) is passed in with
// no brightness, so the shares spread over the lights that do.
void selectShadowLights(const std::vector<float>& brightness, std::vector<size_t>& outIndices,
						std::vector<float>& outShares);

// Whether a lighting estimate's dominant direction is firm enough to cast a shadow along
bool isEstimateDirectionMeaningful(float directionality);
} // namespace ShapeShadowMath
