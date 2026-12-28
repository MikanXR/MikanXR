// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include "ComponentFwd.h"
#include "MikanTypeFwd.h"
#include "VRDevicePoseHold.h"

#include <map>
#include <memory>
#include <string>

#include "glm/ext/matrix_float4x4.hpp"

class VRDevicePoseView;
using VRDevicePoseViewPtr= std::shared_ptr<VRDevicePoseView>;

// -- constants -----
enum class eVRDevicePoseSpace : int
{
	INVALID,

	VRTrackingSystemPose,
	MikanTrackingVolumePose,

	COUNT,
};

// -- VRDevicePoseView -----
class VRDevicePoseView
{
public:
	VRDevicePoseView();
	VRDevicePoseView(const VRDeviceComponent* deviceComponent, eVRDevicePoseSpace space,
					 const std::string& socketName= "");

	static VRDevicePoseViewPtr makePoseView(const VRDeviceComponent* deviceComponent, eVRDevicePoseSpace space,
											const std::string& socketName= "");
	static VRDevicePoseViewPtr makeInvalidPoseView();

	inline eVRDevicePoseSpace getPoseSpace() const { return m_poseSpace; }

	const VRDeviceComponent* getDeviceComponent() const;
	// The pose the device is tracked at, false while it is not tracked. Calibration samples
	// through this, so a held pose is never measured.
	bool getPose(CameraComponentConstPtr cameraContext, glm::mat4& outPoseInSpace) const;
	bool getPose(CameraComponentConstPtr cameraContext, glm::dmat4& outPoseInSpace) const;
	// The tracked pose, or the last one this view read while the device is not tracked.
	// False only when the device has never been tracked through this view.
	bool getPoseOrLastTracked(CameraComponentConstPtr cameraContext, glm::mat4& outPoseInSpace) const;

private:
	bool getTrackedPoseInVRSpace(CameraComponentConstPtr cameraContext, glm::mat4& outPoseInVRSpace) const;
	bool convertVRSpaceToPoseSpace(CameraComponentConstPtr cameraContext, const glm::mat4& poseInVRSpace,
								   glm::mat4& outPoseInSpace) const;

	// Held in VR tracking space, so a volume realigned while the device is lost still applies
	mutable VRDevicePoseHold m_poseHold;
	VRDeviceComponentConstWeakPtr m_deviceComponent;
	eVRDevicePoseSpace m_poseSpace;
	std::string m_socketName;
};