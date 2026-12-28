// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "VRDeviceMath.h"
#include <glm/glm.hpp>

namespace vr
{
struct HmdMatrix34_t;
struct TrackedDevicePose_t;
}; // namespace vr

// Whether a pose is one the device is tracked at. A device that is disconnected, still
// calibrating, or out of range keeps reporting a pose, which is zero or a drifting estimate.
bool vr_TrackedDevicePose_isTracked(const vr::TrackedDevicePose_t& in);

// SteamVR types to GLM types
glm::mat4 vr_HmdMatrix34_to_glm_mat4(const vr::HmdMatrix34_t& in);
void glm_mat4_to_vr_HmdMatrix34(const glm::mat4& in, vr::HmdMatrix34_t& out);

// GLM types to Mikan VR Interface Types
VRDevicePose glm_mat4_to_VRDevicePose(const glm::mat4& in);
glm::mat4 VRDevicePose_to_glm_mat4(const VRDevicePose& in);