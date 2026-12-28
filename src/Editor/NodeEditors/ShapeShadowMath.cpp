// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "ShapeShadowMath.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace ShapeShadowMathLocal
{
// The cone angle a perspective map can take: a full angle near 180 degrees has no finite frustum
constexpr float k_minConeAngleDegrees= 1.f;
constexpr float k_maxConeAngleDegrees= 170.f;

// The spot map's near plane is a fraction of its far plane, kept off zero for depth precision
constexpr float k_spotNearFraction= 0.005f;
constexpr float k_minSpotNearMeters= 0.01f;

// The margin past the farthest caster corner a spot map's far plane takes, as a fraction of that distance and a floor
// in meters, so the farthest caster's depth stays inside the map
constexpr float k_spotFarMarginFraction= 0.05f;
constexpr float k_minSpotFarMarginMeters= 0.05f;

// The orthographic fit's margin around the casters, as a fraction of their extent and a floor in meters, so a caster
// at the edge of the box still has a filtered neighborhood inside the map and a flat caster has depth to it
constexpr float k_orthoMarginFraction= 0.05f;
constexpr float k_minOrthoMarginMeters= 0.05f;

glm::mat4 lookAlong(const glm::vec3& eye, const glm::vec3& forward, const glm::vec3& up)
{
	return glm::lookAt(eye, eye + forward, up);
}
} // namespace ShapeShadowMathLocal

using namespace ShapeShadowMathLocal;

namespace ShapeShadowMath
{
bool computeSpotLightFrustum(const glm::mat4& lightWorldTransform, float coneAngleDegrees, float coneRangeMeters,
							 const glm::vec3& casterBoundsMin, const glm::vec3& casterBoundsMax,
							 ShadowLightFrustum& outFrustum)
{
	const glm::vec3 backAxis(lightWorldTransform[2]);
	const glm::vec3 upAxis(lightWorldTransform[1]);
	if (glm::length(backAxis) < 1e-6f || glm::length(upAxis) < 1e-6f)
		return false;

	const glm::vec3 position(lightWorldTransform[3]);

	// The cone's range says how far the fixture lights, not how far its shadow reaches
	float zFar= coneRangeMeters;
	const bool bHasCasters= casterBoundsMin.x <= casterBoundsMax.x && casterBoundsMin.y <= casterBoundsMax.y
							&& casterBoundsMin.z <= casterBoundsMax.z;
	if (bHasCasters)
	{
		float farthestCorner= 0.f;
		for (int corner= 0; corner < 8; ++corner)
		{
			const glm::vec3 worldCorner((corner & 1) ? casterBoundsMax.x : casterBoundsMin.x,
										(corner & 2) ? casterBoundsMax.y : casterBoundsMin.y,
										(corner & 4) ? casterBoundsMax.z : casterBoundsMin.z);
			farthestCorner= std::max(farthestCorner, glm::length(worldCorner - position));
		}
		const float margin= std::max(k_minSpotFarMarginMeters, farthestCorner * k_spotFarMarginFraction);
		zFar= std::max(zFar, farthestCorner + margin);
	}

	const float zNear= std::max(k_minSpotNearMeters, zFar * k_spotNearFraction);
	if (!(zFar > 2.f * zNear))
		return false;

	const glm::vec3 forward= -glm::normalize(backAxis);
	const glm::vec3 up= glm::normalize(upAxis);
	const float fovDegrees= std::clamp(coneAngleDegrees, k_minConeAngleDegrees, k_maxConeAngleDegrees);

	outFrustum.view= lookAlong(position, forward, up);
	outFrustum.projection= glm::perspective(glm::radians(fovDegrees), 1.f, zNear, zFar);
	outFrustum.zNear= zNear;
	outFrustum.zFar= zFar;
	outFrustum.bOrthographic= false;
	return true;
}

bool computeDirectionalFrustum(const glm::vec3& travelDirection, const glm::vec3& boundsMin, const glm::vec3& boundsMax,
							   ShadowLightFrustum& outFrustum)
{
	if (glm::length(travelDirection) < 1e-6f)
		return false;
	if (boundsMin.x > boundsMax.x || boundsMin.y > boundsMax.y || boundsMin.z > boundsMax.z)
		return false;

	const glm::vec3 forward= glm::normalize(travelDirection);
	// World up, unless the light falls nearly straight down or up it
	const glm::vec3 up= (std::fabs(forward.y) > 0.99f) ? glm::vec3(0.f, 0.f, -1.f) : glm::vec3(0.f, 1.f, 0.f);

	const glm::vec3 center= 0.5f * (boundsMin + boundsMax);
	const float radius= 0.5f * glm::length(boundsMax - boundsMin);
	const float margin= std::max(k_minOrthoMarginMeters, 2.f * radius * k_orthoMarginFraction);
	// Back from the box far enough that every corner lies in front of the eye
	const glm::vec3 eye= center - forward * (radius + 2.f * margin);
	const glm::mat4 view= lookAlong(eye, forward, up);

	glm::vec3 viewMin(std::numeric_limits<float>::max());
	glm::vec3 viewMax(-std::numeric_limits<float>::max());
	for (int corner= 0; corner < 8; ++corner)
	{
		const glm::vec3 worldCorner((corner & 1) ? boundsMax.x : boundsMin.x, (corner & 2) ? boundsMax.y : boundsMin.y,
									(corner & 4) ? boundsMax.z : boundsMin.z);
		const glm::vec3 viewCorner(view * glm::vec4(worldCorner, 1.f));
		viewMin= glm::min(viewMin, viewCorner);
		viewMax= glm::max(viewMax, viewCorner);
	}

	// View space looks down -Z, so the nearest corner has the largest z
	const float zNear= std::max(0.f, -viewMax.z - margin);
	const float zFar= -viewMin.z + margin;

	outFrustum.view= view;
	outFrustum.projection=
		glm::ortho(viewMin.x - margin, viewMax.x + margin, viewMin.y - margin, viewMax.y + margin, zNear, zFar);
	outFrustum.zNear= zNear;
	outFrustum.zFar= zFar;
	outFrustum.bOrthographic= true;
	return true;
}

glm::vec3 computeWorldPositionFromDepth(const glm::vec2& uv, float hardwareDepth,
										const glm::mat4& inverseViewProjection)
{
	const glm::vec4 ndc(uv * 2.f - 1.f, hardwareDepth * 2.f - 1.f, 1.f);
	const glm::vec4 world= inverseViewProjection * ndc;
	return glm::vec3(world) / world.w;
}

float computeHardwareDepthFromLinearDepth(float linearDepth, const glm::mat4& projection)
{
	if (linearDepth >= 1.f)
		return 1.f;

	// The near and far planes recovered from the projection, as the linear depth materials do
	const float a= projection[2][2];
	const float b= projection[3][2];
	const float zNear= -b / (1.f - a);
	const float zFar= b / (1.f + a);

	const float eyeDepth= zNear + linearDepth * (zFar - zNear);
	const float zNdc= (zFar + zNear - 2.f * zNear * zFar / eyeDepth) / (zFar - zNear);
	return std::clamp(zNdc * 0.5f + 0.5f, 0.f, 1.f);
}

float computeSpotLightBrightness(uint8_t red, uint8_t green, uint8_t blue, float maxWattage)
{
	const uint8_t largest= std::max({red, green, blue});
	return ((float)largest / 255.f) * std::max(maxWattage, 0.f);
}

void selectShadowLights(const std::vector<float>& brightness, std::vector<size_t>& outIndices,
						std::vector<float>& outShares)
{
	outIndices.clear();
	outShares.clear();

	for (size_t index= 0; index < brightness.size(); ++index)
	{
		if (brightness[index] > 0.f)
			outIndices.push_back(index);
	}

	// Stable, so lights of equal brightness keep their order
	std::stable_sort(outIndices.begin(), outIndices.end(),
					 [&brightness](size_t a, size_t b) { return brightness[a] > brightness[b]; });
	if (outIndices.size() > k_maxShadowLights)
		outIndices.resize(k_maxShadowLights);

	float total= 0.f;
	for (size_t index : outIndices)
	{
		total+= brightness[index];
	}
	for (size_t index : outIndices)
	{
		outShares.push_back(brightness[index] / total);
	}
}

bool isEstimateDirectionMeaningful(float directionality) { return directionality >= k_minEstimateDirectionality; }
} // namespace ShapeShadowMath
