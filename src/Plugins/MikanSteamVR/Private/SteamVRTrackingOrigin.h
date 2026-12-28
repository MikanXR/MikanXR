// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include <glm/glm.hpp>

/// The arithmetic of moving SteamVR's standing space onto a wanted origin. SteamVR places
/// its standing space by a pose in raw tracking space, the standing zero pose, and keeps
/// only that pose's position and heading. Whatever else the wanted origin has, a tilt
/// against SteamVR's floor, stays with the caller as a remainder.
///
/// Matrices are named to-from: rawFromStanding takes a point in standing space to raw space.
namespace SteamVRTrackingOrigin
{
/// The standing zero pose to send, for an origin given in standing space as it is now
glm::mat4 computeRawFromOrigin(const glm::mat4& rawFromStandingNow, const glm::mat4& standingNowFromOrigin);

/// What is left once SteamVR has kept what it can of the pose that was sent: the transform
/// from the standing space it ended with to the origin that was asked for
glm::mat4 computeOriginFromStandingKept(const glm::mat4& rawFromOriginSent, const glm::mat4& rawFromStandingKept);
} // namespace SteamVRTrackingOrigin
