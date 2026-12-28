// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "ViewportOverlayTests.h"
#include "unit_test.h"

#include "ViewportIcons.h"
#include "WorldGridRenderer.h"

#include "glm/ext/matrix_clip_space.hpp"
#include "glm/ext/matrix_transform.hpp"
#include "glm/geometric.hpp"

#include <cmath>

namespace
{
const glm::vec2 k_viewportSize(1600.f, 900.f);
const float k_aspect= 1600.f / 900.f;
const float k_pixelTolerance= 0.01f;

glm::mat4 makePerspective() { return glm::perspective(glm::radians(50.f), k_aspect, 0.1f, 1000.f); }

glm::mat4 makeOrthographic() { return glm::ortho(-5.f * k_aspect, 5.f * k_aspect, -5.f, 5.f, 0.1f, 1000.f); }

// How many pixels apart a position and the same position moved sideways land
float measurePixels(const glm::mat4& projection, const glm::mat4& view, const glm::vec3& position, float worldLength)
{
	const glm::vec3 right(view[0][0], view[1][0], view[2][0]);
	glm::vec2 pixel0, pixel1;
	if (!ViewportIcons::projectToPixel(projection * view, k_viewportSize, position, pixel0)
		|| !ViewportIcons::projectToPixel(projection * view, k_viewportSize, position + right * worldLength, pixel1))
		return -1.f;

	return glm::length(pixel1 - pixel0);
}
} // namespace

bool viewport_overlay_test_icon_projection();
bool viewport_overlay_test_icon_pick_radius();
bool viewport_overlay_test_grid_plane();

bool run_viewport_overlay_tests()
{
	UNIT_TEST_MODULE_BEGIN("viewport_overlay")
	UNIT_TEST_MODULE_CALL_TEST(viewport_overlay_test_icon_projection);
	UNIT_TEST_MODULE_CALL_TEST(viewport_overlay_test_icon_pick_radius);
	UNIT_TEST_MODULE_CALL_TEST(viewport_overlay_test_grid_plane);
	UNIT_TEST_MODULE_END()
}

bool viewport_overlay_test_icon_projection()
{
	UNIT_TEST_BEGIN("icon projection")

	const glm::vec3 eye(0.f, 0.f, 5.f);
	const glm::mat4 view= glm::lookAt(eye, glm::vec3(0.f), glm::vec3(0.f, 1.f, 0.f));
	const glm::mat4 viewProjection= makePerspective() * view;

	glm::vec2 pixel(0.f);
	success&= UNIT_TEST_CHECK(ViewportIcons::projectToPixel(viewProjection, k_viewportSize, glm::vec3(0.f), pixel));
	success&= UNIT_TEST_CHECK(glm::length(pixel - k_viewportSize * 0.5f) < k_pixelTolerance);

	// Pixels run down from the top left
	success&=
		UNIT_TEST_CHECK(ViewportIcons::projectToPixel(viewProjection, k_viewportSize, glm::vec3(1.f, 1.f, 0.f), pixel));
	success&= UNIT_TEST_CHECK(pixel.x > k_viewportSize.x * 0.5f && pixel.y < k_viewportSize.y * 0.5f);

	success&= UNIT_TEST_CHECK(
		!ViewportIcons::projectToPixel(viewProjection, k_viewportSize, glm::vec3(0.f, 0.f, 8.f), pixel));
	success&= UNIT_TEST_CHECK(!ViewportIcons::projectToPixel(viewProjection, k_viewportSize, eye, pixel));
	success&= UNIT_TEST_CHECK(
		!ViewportIcons::projectToPixel(viewProjection, k_viewportSize, glm::vec3(50.f, 0.f, 0.f), pixel));

	UNIT_TEST_COMPLETE()
}

bool viewport_overlay_test_icon_pick_radius()
{
	UNIT_TEST_BEGIN("icon pick radius")

	const float k_iconRadiusPixels= 14.f;
	const glm::vec3 eye(1.f, 2.f, 6.f);
	const glm::mat4 view= glm::lookAt(eye, glm::vec3(0.f), glm::vec3(0.f, 1.f, 0.f));
	const glm::vec3 forward= glm::normalize(-eye);

	for (const glm::mat4& projection : {makePerspective(), makeOrthographic()})
	{
		for (const float distance : {0.5f, 5.f, 40.f})
		{
			const glm::vec3 position= eye + forward * distance;
			const float radius=
				ViewportIcons::computeWorldLength(projection, view, k_viewportSize.y, position, k_iconRadiusPixels);

			success&= UNIT_TEST_CHECK(std::fabs(measurePixels(projection, view, position, radius) - k_iconRadiusPixels)
									  < k_pixelTolerance);
		}
	}

	// Nothing to click behind the eye or right at it
	success&= UNIT_TEST_CHECK(
		ViewportIcons::computeWorldLength(makePerspective(), view, k_viewportSize.y, eye, k_iconRadiusPixels) == 0.f);
	success&= UNIT_TEST_CHECK(
		ViewportIcons::computeWorldLength(makePerspective(), view, k_viewportSize.y, eye - forward, k_iconRadiusPixels)
		== 0.f);

	// The ray test takes a hit inside the radius, ahead of the origin only
	const glm::vec3 rayDirection(0.f, 0.f, -2.f);
	float distance= 0.f;
	success&= UNIT_TEST_CHECK(
		ViewportIcons::intersectRay(glm::vec3(0.f), rayDirection, glm::vec3(0.1f, 0.f, -3.f), 0.2f, distance));
	success&= UNIT_TEST_CHECK(std::fabs(distance - 3.f) < 1e-5f);
	success&= UNIT_TEST_CHECK(
		!ViewportIcons::intersectRay(glm::vec3(0.f), rayDirection, glm::vec3(0.3f, 0.f, -3.f), 0.2f, distance));
	success&= UNIT_TEST_CHECK(
		!ViewportIcons::intersectRay(glm::vec3(0.f), rayDirection, glm::vec3(0.f, 0.f, 3.f), 0.2f, distance));
	success&= UNIT_TEST_CHECK(
		!ViewportIcons::intersectRay(glm::vec3(0.f), rayDirection, glm::vec3(0.f, 0.f, -3.f), 0.f, distance));

	UNIT_TEST_COMPLETE()
}

bool viewport_overlay_test_grid_plane()
{
	UNIT_TEST_BEGIN("grid plane")

	const glm::vec3 xAxis(1.f, 0.f, 0.f), yAxis(0.f, 1.f, 0.f), zAxis(0.f, 0.f, 1.f);
	auto isPlane= [](const WorldGridPlane& plane, const glm::vec3& uAxis, const glm::vec3& vAxis, bool bBackdrop)
	{ return plane.uAxis == uAxis && plane.vAxis == vAxis && plane.bBackdrop == bBackdrop; };

	// A perspective view keeps the floor whichever way it looks
	success&= UNIT_TEST_CHECK(isPlane(WorldGridPlane::choose(-zAxis, false), xAxis, zAxis, false));
	success&= UNIT_TEST_CHECK(isPlane(WorldGridPlane::choose(-yAxis, false), xAxis, zAxis, false));

	success&= UNIT_TEST_CHECK(isPlane(WorldGridPlane::choose(-yAxis, true), xAxis, zAxis, false));
	success&= UNIT_TEST_CHECK(isPlane(WorldGridPlane::choose(zAxis, true), xAxis, yAxis, true));
	success&= UNIT_TEST_CHECK(isPlane(WorldGridPlane::choose(-zAxis, true), xAxis, yAxis, true));
	success&= UNIT_TEST_CHECK(isPlane(WorldGridPlane::choose(xAxis, true), zAxis, yAxis, true));
	success&= UNIT_TEST_CHECK(isPlane(WorldGridPlane::choose(-xAxis, true), zAxis, yAxis, true));

	// A tilted orthographic view sees the floor
	success&= UNIT_TEST_CHECK(
		isPlane(WorldGridPlane::choose(glm::normalize(glm::vec3(1.f, -1.f, 1.f)), true), xAxis, zAxis, false));

	UNIT_TEST_COMPLETE()
}
