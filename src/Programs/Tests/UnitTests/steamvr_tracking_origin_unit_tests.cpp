// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

//-- includes -----
#include "unit_test.h"

#include "SteamVRTrackingOrigin.h"

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>

//-- private functions -----
namespace
{
bool isNearlyEqual(const glm::mat4& a, const glm::mat4& b)
{
	for (int column= 0; column < 4; ++column)
	{
		for (int row= 0; row < 4; ++row)
		{
			if (std::fabs(a[column][row] - b[column][row]) > 1e-4f)
				return false;
		}
	}
	return true;
}

glm::mat4 makePose(float yawDegrees, float tiltDegrees, const glm::vec3& position)
{
	glm::mat4 pose= glm::translate(glm::mat4(1.f), position);
	pose= glm::rotate(pose, glm::radians(yawDegrees), glm::vec3(0.f, 1.f, 0.f));
	pose= glm::rotate(pose, glm::radians(tiltDegrees), glm::vec3(1.f, 0.f, 0.f));
	return pose;
}

// What SteamVR keeps of a standing zero pose: where it is and which way it faces
glm::mat4 keepPositionAndHeading(const glm::mat4& pose)
{
	const float yawRadians= std::atan2(pose[2][0], pose[2][2]);
	glm::mat4 kept= glm::translate(glm::mat4(1.f), glm::vec3(pose[3]));
	return glm::rotate(kept, yawRadians, glm::vec3(0.f, 1.f, 0.f));
}
} // namespace

static bool steamvr_tracking_origin_test_level_origin()
{
	UNIT_TEST_BEGIN("an origin SteamVR can hold whole leaves nothing over")

	const glm::mat4 rawFromStandingNow= makePose(30.f, 0.f, glm::vec3(0.4f, -2.f, 1.1f));
	const glm::mat4 standingNowFromOrigin= makePose(-75.f, 0.f, glm::vec3(1.5f, 0.f, -0.7f));

	const glm::mat4 rawFromOrigin=
		SteamVRTrackingOrigin::computeRawFromOrigin(rawFromStandingNow, standingNowFromOrigin);
	const glm::mat4 remainder=
		SteamVRTrackingOrigin::computeOriginFromStandingKept(rawFromOrigin, keepPositionAndHeading(rawFromOrigin));

	success&= UNIT_TEST_CHECK(isNearlyEqual(remainder, glm::mat4(1.f)));

	UNIT_TEST_COMPLETE()
}

static bool steamvr_tracking_origin_test_tilted_origin()
{
	UNIT_TEST_BEGIN("a device lands where it did before, through the new standing space and the remainder")

	// A standing space already set by someone, and a stage origin that is turned, offset,
	// and tilted against SteamVR's floor
	const glm::mat4 rawFromStandingNow= makePose(30.f, 0.f, glm::vec3(0.4f, -2.f, 1.1f));
	const glm::mat4 standingNowFromOrigin= makePose(-75.f, 2.f, glm::vec3(1.5f, 0.05f, -0.7f));
	const glm::mat4 rawFromDevice= makePose(140.f, 20.f, glm::vec3(-0.3f, -0.8f, 0.6f));

	// Where the device is in the wanted space, by the transform the recenter solved
	const glm::mat4 originFromDevice_Before=
		glm::inverse(standingNowFromOrigin) * glm::inverse(rawFromStandingNow) * rawFromDevice;

	const glm::mat4 rawFromOrigin=
		SteamVRTrackingOrigin::computeRawFromOrigin(rawFromStandingNow, standingNowFromOrigin);
	const glm::mat4 rawFromStandingKept= keepPositionAndHeading(rawFromOrigin);
	const glm::mat4 remainder= SteamVRTrackingOrigin::computeOriginFromStandingKept(rawFromOrigin, rawFromStandingKept);

	// The same device read in the standing space SteamVR ended with, then through the remainder
	const glm::mat4 standingKeptFromDevice= glm::inverse(rawFromStandingKept) * rawFromDevice;
	success&= UNIT_TEST_CHECK(isNearlyEqual(remainder * standingKeptFromDevice, originFromDevice_Before));

	// The tilt is what stayed behind, and the position did not
	success&= UNIT_TEST_CHECK(!isNearlyEqual(remainder, glm::mat4(1.f)));
	success&= UNIT_TEST_CHECK(glm::length(glm::vec3(remainder[3])) < 1e-4f);

	UNIT_TEST_COMPLETE()
}

//-- public interface -----
bool run_steamvr_tracking_origin_unit_tests()
{
	UNIT_TEST_MODULE_BEGIN("steamvr_tracking_origin")
	UNIT_TEST_MODULE_CALL_TEST(steamvr_tracking_origin_test_level_origin);
	UNIT_TEST_MODULE_CALL_TEST(steamvr_tracking_origin_test_tilted_origin);
	UNIT_TEST_MODULE_END()
}
