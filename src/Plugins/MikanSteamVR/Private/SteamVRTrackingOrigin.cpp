// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "SteamVRTrackingOrigin.h"

namespace SteamVRTrackingOrigin
{
glm::mat4 computeRawFromOrigin(const glm::mat4& rawFromStandingNow, const glm::mat4& standingNowFromOrigin)
{
	return rawFromStandingNow * standingNowFromOrigin;
}

glm::mat4 computeOriginFromStandingKept(const glm::mat4& rawFromOriginSent, const glm::mat4& rawFromStandingKept)
{
	return glm::inverse(rawFromOriginSent) * rawFromStandingKept;
}
} // namespace SteamVRTrackingOrigin
