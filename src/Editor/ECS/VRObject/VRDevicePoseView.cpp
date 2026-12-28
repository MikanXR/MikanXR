// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#include "CameraComponent.h"
#include "MathGLM.h"
#include "MathTypeConversion.h"
#include "VRDeviceTypeConversion.h"
#include "StageComponent.h"
#include "StringUtils.h"
#include "VRDeviceComponent.h"
#include "VRObjectSystem.h"
#include "VRDeviceMath.h"
#include "VRTrackingVolumeComponent.h"

// -- VRDevicePoseView -----
VRDevicePoseView::VRDevicePoseView()
	: m_deviceComponent()
	, m_poseSpace(eVRDevicePoseSpace::INVALID)
	, m_socketName("")
{
}

VRDevicePoseView::VRDevicePoseView(const VRDeviceComponent* deviceComponent, eVRDevicePoseSpace space,
								   const std::string& socketName)
	: m_deviceComponent(deviceComponent->getSelfWeakPtr<const VRDeviceComponent>())
	, m_poseSpace(space)
	, m_socketName(socketName)
{
}

VRDevicePoseViewPtr VRDevicePoseView::makePoseView(const VRDeviceComponent* deviceComponent, eVRDevicePoseSpace space,
												   const std::string& socketName)
{
	return std::make_shared<VRDevicePoseView>(deviceComponent, space, socketName);
}

VRDevicePoseViewPtr VRDevicePoseView::makeInvalidPoseView() { return std::make_shared<VRDevicePoseView>(); }

const VRDeviceComponent* VRDevicePoseView::getDeviceComponent() const { return m_deviceComponent.lock().get(); }

bool VRDevicePoseView::getPose(CameraComponentConstPtr cameraContext, glm::mat4& outXformInSpace) const
{
	glm::mat4 vrTrackingSpaceXform;
	return getTrackedPoseInVRSpace(cameraContext, vrTrackingSpaceXform)
		   && convertVRSpaceToPoseSpace(cameraContext, vrTrackingSpaceXform, outXformInSpace);
}

bool VRDevicePoseView::getPoseOrLastTracked(CameraComponentConstPtr cameraContext, glm::mat4& outXformInSpace) const
{
	glm::mat4 vrTrackingSpaceXform;
	if (getTrackedPoseInVRSpace(cameraContext, vrTrackingSpaceXform))
	{
		m_poseHold.setTrackedPose(vrTrackingSpaceXform);
	}
	else
	{
		m_poseHold.setTrackingLost();
	}

	return m_poseHold.hasPose() && convertVRSpaceToPoseSpace(cameraContext, m_poseHold.getPose(), outXformInSpace);
}

bool VRDevicePoseView::getTrackedPoseInVRSpace(CameraComponentConstPtr cameraContext, glm::mat4& outPoseInVRSpace) const
{
	// Use the tracking delay from the camera context
	const VRDeviceComponent* deviceComponent= getDeviceComponent();
	const double delaySeconds= cameraContext->getCameraDefinition()->getTrackingDelaySeconds();

	VRDevicePose vrDevicePose;
	if (deviceComponent != nullptr && deviceComponent->getDevicePose(delaySeconds, vrDevicePose))
	{
		// Get the VR Tracking Space transform of the device
		glm::mat4 vrDeviceXform= VRDevicePose_to_GlmTransform(vrDevicePose).getMat4();

		// Get the relative socket pose (default to identity xform if unavailable)
		glm::mat4 relativeSocketXform= glm::mat4(1.f);
		if (!m_socketName.empty())
		{
			deviceComponent->getSocketRelativePoseByName(m_socketName, relativeSocketXform);
		}

		// Compute the vr tracking space transform of the socket
		outPoseInVRSpace= glm_composite_xform(relativeSocketXform, vrDeviceXform);

		return true;
	}

	return false;
}

bool VRDevicePoseView::convertVRSpaceToPoseSpace(CameraComponentConstPtr cameraContext, const glm::mat4& poseInVRSpace,
												 glm::mat4& outPoseInSpace) const
{
	if (m_poseSpace == eVRDevicePoseSpace::MikanTrackingVolumePose)
	{
		// A camera on no stage, or on a stage with no VR tracking volume, has no stage space to convert into
		const VRTrackingVolumeComponentConstPtr trackingVolume= cameraContext->getVRTrackingVolumeComponent();
		if (trackingVolume == nullptr)
		{
			return false;
		}

		// Convert the vr tracking space pose to Mikan scene space
		outPoseInSpace= glm_composite_xform(poseInVRSpace, trackingVolume->getVRSpaceToStageSpace());
		return true;
	}

	outPoseInSpace= poseInVRSpace;
	return true;
}

bool VRDevicePoseView::getPose(CameraComponentConstPtr cameraContext, glm::dmat4& outPoseInSpace) const
{
	glm::mat4 poseInSpace;

	if (getPose(cameraContext, poseInSpace))
	{
		outPoseInSpace= glm::dmat4(poseInSpace);
		return true;
	}

	return false;
}