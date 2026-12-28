// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

//-- includes -----
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

// pre-declarations
class GlmTransform;

//-- methods -----
// VRDevicePose to GLM types
glm::vec3 VRDevicePosition_to_glm_vec3(const struct VRDevicePosition& in);
glm::quat VRDeviceQuat_to_glm_quat(const struct VRDeviceQuat& in);
GlmTransform VRDevicePose_to_GlmTransform(const struct VRDevicePose& in);
