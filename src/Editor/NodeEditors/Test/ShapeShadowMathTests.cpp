// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "ShapeShadowMathTests.h"
#include "MikanCoreTypes.h"
#include "RGBSpotLightComponent.h"
#include "RGBSpotLightSystem.h"
#include "ShapeShadowMath.h"
#include "unit_test.h"

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>
#include <vector>

namespace ShapeShadowMathTestsLocal
{
glm::vec3 toNdc(const ShapeShadowMath::ShadowLightFrustum& frustum, const glm::vec3& world)
{
	const glm::vec4 clip= frustum.projection * frustum.view * glm::vec4(world, 1.f);
	return glm::vec3(clip) / clip.w;
}

bool isInsideNdcBox(const glm::vec3& ndc)
{
	return std::fabs(ndc.x) < 1.f && std::fabs(ndc.y) < 1.f && std::fabs(ndc.z) < 1.f;
}

// A light at (1, 3, 2) tipped down 60 degrees and turned 30 degrees about world up
glm::mat4 makeTippedLightTransform()
{
	glm::mat4 transform= glm::translate(glm::mat4(1.f), glm::vec3(1.f, 3.f, 2.f));
	transform= glm::rotate(transform, glm::radians(30.f), glm::vec3(0.f, 1.f, 0.f));
	transform= glm::rotate(transform, glm::radians(-60.f), glm::vec3(1.f, 0.f, 0.f));
	return transform;
}
} // namespace ShapeShadowMathTestsLocal

using namespace ShapeShadowMathTestsLocal;

bool shape_shadow_math_test_spot_frustum()
{
	UNIT_TEST_BEGIN("a spot light's map is centered on its -Z axis, spans its cone, and reaches past its range to the "
					"farthest caster")

	const glm::mat4 lightTransform= makeTippedLightTransform();
	const float coneAngle= 40.f;
	const float coneRange= 5.f;
	// A min above its max: no casters, so the map ends at the range
	const glm::vec3 noCastersMin(1.f);
	const glm::vec3 noCastersMax(-1.f);
	ShapeShadowMath::ShadowLightFrustum frustum;
	success&= UNIT_TEST_CHECK(ShapeShadowMath::computeSpotLightFrustum(lightTransform, coneAngle, coneRange,
																	   noCastersMin, noCastersMax, frustum));
	success&= UNIT_TEST_CHECK(!frustum.bOrthographic && frustum.zFar == coneRange && frustum.zNear > 0.f);

	const glm::vec3 position(lightTransform[3]);
	const glm::vec3 forward= -glm::normalize(glm::vec3(lightTransform[2]));
	const glm::vec3 up= glm::normalize(glm::vec3(lightTransform[1]));

	// On the axis: the map's center, in front of the far plane
	const glm::vec3 onAxis= toNdc(frustum, position + forward * 2.5f);
	success&= UNIT_TEST_CHECK(std::fabs(onAxis.x) < 1e-4f && std::fabs(onAxis.y) < 1e-4f);
	success&= UNIT_TEST_CHECK(onAxis.z > -1.f && onAxis.z < 1.f);

	// On the cone's edge toward the light's up: the map's top edge
	const float halfAngle= glm::radians(coneAngle * 0.5f);
	const glm::vec3 onEdge=
		toNdc(frustum, position + (forward * std::cos(halfAngle) + up * std::sin(halfAngle)) * 2.5f);
	success&= UNIT_TEST_CHECK(std::fabs(onEdge.x) < 1e-4f && std::fabs(onEdge.y - 1.f) < 1e-3f);

	// Past the range with no casters: past the far plane
	success&= UNIT_TEST_CHECK(toNdc(frustum, position + forward * (coneRange + 0.5f)).z > 1.f);

	// A caster on the axis twice the range away still lands inside the map, at any depth across its box
	const glm::vec3 farCaster= position + forward * (2.f * coneRange);
	const glm::vec3 casterMin= farCaster - glm::vec3(0.3f);
	const glm::vec3 casterMax= farCaster + glm::vec3(0.3f);
	success&= UNIT_TEST_CHECK(
		ShapeShadowMath::computeSpotLightFrustum(lightTransform, coneAngle, coneRange, casterMin, casterMax, frustum));
	success&= UNIT_TEST_CHECK(frustum.zFar > 2.f * coneRange);
	for (int corner= 0; corner < 8; ++corner)
	{
		const glm::vec3 worldCorner((corner & 1) ? casterMax.x : casterMin.x, (corner & 2) ? casterMax.y : casterMin.y,
									(corner & 4) ? casterMax.z : casterMin.z);
		success&= UNIT_TEST_CHECK(isInsideNdcBox(toNdc(frustum, worldCorner)));
	}

	// Casters nearer than the range leave the far plane at the range
	success&= UNIT_TEST_CHECK(ShapeShadowMath::computeSpotLightFrustum(lightTransform, coneAngle, coneRange,
																	   position + forward - glm::vec3(0.1f),
																	   position + forward + glm::vec3(0.1f), frustum));
	success&= UNIT_TEST_CHECK(frustum.zFar == coneRange);

	// A range that cannot hold the near plane, with no casters, has no map
	success&= UNIT_TEST_CHECK(!ShapeShadowMath::computeSpotLightFrustum(lightTransform, coneAngle, 0.01f, noCastersMin,
																		noCastersMax, frustum));

	UNIT_TEST_COMPLETE()
}

bool shape_shadow_math_test_directional_fit()
{
	UNIT_TEST_BEGIN("an orthographic map along a direction holds every corner of the casters' box")

	const glm::vec3 boundsMin(-0.5f, 0.f, -0.2f);
	const glm::vec3 boundsMax(0.4f, 1.6f, 0.3f);
	const std::vector<glm::vec3> directions= {glm::vec3(0.3f, -1.f, 0.2f), glm::vec3(0.f, -1.f, 0.f),
											  glm::vec3(1.f, 0.f, 0.f), glm::vec3(-0.6f, -0.4f, -0.7f)};
	for (const glm::vec3& direction : directions)
	{
		ShapeShadowMath::ShadowLightFrustum frustum;
		success&= UNIT_TEST_CHECK(ShapeShadowMath::computeDirectionalFrustum(direction, boundsMin, boundsMax, frustum));
		success&= UNIT_TEST_CHECK(frustum.bOrthographic && frustum.zNear >= 0.f && frustum.zFar > frustum.zNear);

		for (int corner= 0; corner < 8; ++corner)
		{
			const glm::vec3 worldCorner((corner & 1) ? boundsMax.x : boundsMin.x,
										(corner & 2) ? boundsMax.y : boundsMin.y,
										(corner & 4) ? boundsMax.z : boundsMin.z);
			success&= UNIT_TEST_CHECK(isInsideNdcBox(toNdc(frustum, worldCorner)));
		}

		// The box's center is the map's center, and a point beyond the box along the light lies past the far plane
		const glm::vec3 center= 0.5f * (boundsMin + boundsMax);
		const glm::vec3 centerNdc= toNdc(frustum, center);
		success&= UNIT_TEST_CHECK(std::fabs(centerNdc.x) < 1e-4f && std::fabs(centerNdc.y) < 1e-4f);
		success&= UNIT_TEST_CHECK(toNdc(frustum, center + glm::normalize(direction) * 10.f).z > 1.f);
	}

	ShapeShadowMath::ShadowLightFrustum frustum;
	success&=
		UNIT_TEST_CHECK(!ShapeShadowMath::computeDirectionalFrustum(glm::vec3(0.f), boundsMin, boundsMax, frustum));
	success&= UNIT_TEST_CHECK(
		!ShapeShadowMath::computeDirectionalFrustum(glm::vec3(0.f, -1.f, 0.f), boundsMax, boundsMin, frustum));

	UNIT_TEST_COMPLETE()
}

bool shape_shadow_math_test_depth_round_trip()
{
	UNIT_TEST_BEGIN("a world point written as linear depth comes back from its hardware depth and pixel")

	// The compositor's camera: an aperture projection with the working buffer's vertical flip, as the shapes draw
	const glm::mat4 view= glm::lookAt(glm::vec3(0.2f, 1.5f, 3.f), glm::vec3(0.f, 0.5f, 0.f), glm::vec3(0.f, 1.f, 0.f));
	const float zNear= 0.1f;
	const float zFar= 20.f;
	const glm::mat4 projection= glm::perspective(glm::radians(50.f), 16.f / 9.f, zNear, zFar);
	const glm::mat4 flippedProjection= glm::scale(glm::mat4(1.f), glm::vec3(1.f, -1.f, 1.f)) * projection;
	const glm::mat4 inverseViewProjection= glm::inverse(flippedProjection * view);

	const std::vector<glm::vec3> points= {glm::vec3(0.3f, 0.4f, -0.5f), glm::vec3(-1.f, 0.f, -2.f),
										  glm::vec3(0.f, 1.2f, 1.5f)};
	for (const glm::vec3& point : points)
	{
		// The linear depth the depth mask material writes, then the hardware depth the depth write stores for it
		const float eyeDepth= -(view * glm::vec4(point, 1.f)).z;
		const float linearDepth= (eyeDepth - zNear) / (zFar - zNear);
		const float hardwareDepth= ShapeShadowMath::computeHardwareDepthFromLinearDepth(linearDepth, flippedProjection);

		// The pixel the shapes would draw the point at, and the depth the rasterizer would give it there
		const glm::vec4 clip= flippedProjection * view * glm::vec4(point, 1.f);
		const glm::vec3 ndc= glm::vec3(clip) / clip.w;
		success&= UNIT_TEST_CHECK(std::fabs(hardwareDepth - (ndc.z * 0.5f + 0.5f)) < 1e-5f);

		const glm::vec2 uv= glm::vec2(ndc) * 0.5f + 0.5f;
		const glm::vec3 rebuilt=
			ShapeShadowMath::computeWorldPositionFromDepth(uv, hardwareDepth, inverseViewProjection);
		success&= UNIT_TEST_CHECK(glm::length(rebuilt - point) < 1e-3f);
	}

	success&= UNIT_TEST_CHECK(ShapeShadowMath::computeHardwareDepthFromLinearDepth(1.f, flippedProjection) == 1.f);

	UNIT_TEST_COMPLETE()
}

bool shape_shadow_math_test_light_shares()
{
	UNIT_TEST_BEGIN("lights share the darkening by brightness, brightest first, capped, and a black light casts none")

	success&= UNIT_TEST_CHECK(std::fabs(ShapeShadowMath::computeSpotLightBrightness(255, 0, 0, 2.f) - 2.f) < 1e-6f);
	success&= UNIT_TEST_CHECK(
		std::fabs(ShapeShadowMath::computeSpotLightBrightness(60, 128, 0, 4.f) - 4.f * 128.f / 255.f) < 1e-6f);
	success&= UNIT_TEST_CHECK(ShapeShadowMath::computeSpotLightBrightness(0, 0, 0, 10.f) == 0.f);

	std::vector<size_t> indices;
	std::vector<float> shares;
	ShapeShadowMath::selectShadowLights({1.f, 0.f, 3.f, 2.f, 5.f, 4.f}, indices, shares);
	success&= UNIT_TEST_CHECK(indices.size() == ShapeShadowMath::k_maxShadowLights && shares.size() == indices.size());
	if (indices.size() != 4)
	{
		UNIT_TEST_COMPLETE()
	}

	success&= UNIT_TEST_CHECK(indices[0] == 4 && indices[1] == 5 && indices[2] == 2 && indices[3] == 3);
	success&= UNIT_TEST_CHECK(std::fabs(shares[0] - 5.f / 14.f) < 1e-6f && std::fabs(shares[3] - 2.f / 14.f) < 1e-6f);
	success&= UNIT_TEST_CHECK(std::fabs(shares[0] + shares[1] + shares[2] + shares[3] - 1.f) < 1e-6f);

	ShapeShadowMath::selectShadowLights({0.f, 0.f}, indices, shares);
	success&= UNIT_TEST_CHECK(indices.empty() && shares.empty());

	ShapeShadowMath::selectShadowLights({0.f, 2.f}, indices, shares);
	success&= UNIT_TEST_CHECK(indices.size() == 1 && indices[0] == 1 && shares[0] == 1.f);

	UNIT_TEST_COMPLETE()
}

bool shape_shadow_math_test_estimate_direction()
{
	UNIT_TEST_BEGIN("a near-ambient estimate casts no shadow and a directional one does")

	success&= UNIT_TEST_CHECK(!ShapeShadowMath::isEstimateDirectionMeaningful(0.31f));
	success&= UNIT_TEST_CHECK(ShapeShadowMath::isEstimateDirectionMeaningful(1.06f));

	UNIT_TEST_COMPLETE()
}

bool shape_shadow_math_test_stage_light_filter()
{
	UNIT_TEST_BEGIN("a spot light casts for a stage only while it is enabled and that stage owns it")

	RGBSpotLightDefinition light(1);
	light.setOwnerStageId(7);
	success&= UNIT_TEST_CHECK(RGBSpotLightSystem::isEnabledStageLight(light, 7));
	success&= UNIT_TEST_CHECK(!RGBSpotLightSystem::isEnabledStageLight(light, 8));
	success&= UNIT_TEST_CHECK(!RGBSpotLightSystem::isEnabledStageLight(light, INVALID_MIKAN_ID));

	light.setIsDisabled(true);
	success&= UNIT_TEST_CHECK(!RGBSpotLightSystem::isEnabledStageLight(light, 7));

	// A light with no stage belongs to no scene's set, not to every one
	RGBSpotLightDefinition unowned(2);
	unowned.setOwnerStageId(INVALID_MIKAN_ID);
	success&= UNIT_TEST_CHECK(!RGBSpotLightSystem::isEnabledStageLight(unowned, INVALID_MIKAN_ID));

	UNIT_TEST_COMPLETE()
}

bool run_shape_shadow_math_tests()
{
	UNIT_TEST_MODULE_BEGIN("shape_shadow_math")
	UNIT_TEST_MODULE_CALL_TEST(shape_shadow_math_test_spot_frustum);
	UNIT_TEST_MODULE_CALL_TEST(shape_shadow_math_test_directional_fit);
	UNIT_TEST_MODULE_CALL_TEST(shape_shadow_math_test_depth_round_trip);
	UNIT_TEST_MODULE_CALL_TEST(shape_shadow_math_test_light_shares);
	UNIT_TEST_MODULE_CALL_TEST(shape_shadow_math_test_estimate_direction);
	UNIT_TEST_MODULE_CALL_TEST(shape_shadow_math_test_stage_light_filter);
	UNIT_TEST_MODULE_END()
}
