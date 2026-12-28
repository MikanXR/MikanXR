// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "glm/ext/matrix_float4x4.hpp"

/// Keeps the last pose a device was tracked at, for something that has to stay where it was
/// while tracking is lost. It has no pose until the device has been tracked once.
class VRDevicePoseHold
{
public:
	inline void setTrackedPose(const glm::mat4& pose)
	{
		m_pose= pose;
		m_bHasPose= true;
		m_bIsTracked= true;
	}
	inline void setTrackingLost() { m_bIsTracked= false; }

	inline bool hasPose() const { return m_bHasPose; }
	// Whether the pose is the one last set, as opposed to one being held
	inline bool isTracked() const { return m_bIsTracked; }
	inline const glm::mat4& getPose() const { return m_pose; }

private:
	glm::mat4 m_pose= glm::mat4(1.f);
	bool m_bHasPose= false;
	bool m_bIsTracked= false;
};
