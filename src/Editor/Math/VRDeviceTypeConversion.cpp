// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "VRDeviceTypeConversion.h"
#include "Transform.h"
#include "VRDeviceMath.h"

// VRDevicePose to GLM types
glm::vec3 VRDevicePosition_to_glm_vec3(const struct VRDevicePosition& in) { return glm::vec3(in.x, in.y, in.z); }

glm::quat VRDeviceQuat_to_glm_quat(const struct VRDeviceQuat& in) { return glm::quat(in.w, in.x, in.y, in.z); }

GlmTransform VRDevicePose_to_GlmTransform(const struct VRDevicePose& in)
{
	return GlmTransform(VRDevicePosition_to_glm_vec3(in.position), VRDeviceQuat_to_glm_quat(in.orientation));
}
