#pragma once

#include "glm/ext/matrix_float4x4.hpp"

#include <cstdint>

struct MikanVideoSourceIntrinsics;

// Implemented by video sources that deliver camera pose coupled to each video
// frame (currently just ARKitVideoSourceComponent - an iPhone's ARKit session
// reports pose alongside each captured frame, riding inside the video RTP
// stream's own header extension - see ARKitRTPHeaderExtension.h), as opposed to
// every other video source type, whose camera pose comes from polling a separate SteamVR-style
// tracked puck once per engine tick (CameraComponent::updateAperturePoseFromTrackingMount)
// independent of when a video frame actually arrives (ticket E4).
//
// Deliberately NOT a MikanComponent - a stateless mixin interface, the same shape
// as IARKitVideoDeviceListener (which ARKitVideoSourceComponent already multiply-
// inherits alongside VideoSourceComponent), so implementing it doesn't introduce
// any new component/entity plumbing.
class IFrameCoupledPoseProvider
{
public:
	virtual ~IFrameCoupledPoseProvider() {}

	// Returns the most recently received frame-coupled pose/intrinsics, or false if
	// none have arrived yet (e.g. the device hasn't opened, or no pose packet has
	// been received since). outFrameSeq lets the caller correlate this pose with
	// the video frame it corresponds to (see VideoSourceComponent::getDirectFrameIndex()).
	// outTransform is camera-to-stage: the pose offset below has already been
	// applied, so this is directly what CameraComponent::setRelativeTransform wants.
	virtual bool getLatestFrameCoupledPose(glm::mat4& outTransform, MikanVideoSourceIntrinsics& outIntrinsics,
										   uint32_t& outFrameSeq) const= 0;

	// The same pose before the offset, in the source's own world space.
	//
	// Solving for the offset needs this one, not the one above. Feeding an
	// already-offset pose back into the solve folds the previous alignment into
	// the new one, so re-aligning would compound rather than replace it.
	virtual bool getLatestSourceWorldPose(glm::mat4& outTransform, uint32_t& outFrameSeq) const= 0;

	// The transform taking this source's own world space into stage space,
	// applied to every incoming pose. A frame-coupled camera moves, so it cannot
	// be placed with a static CameraComponent::setRelativeTransform the way a
	// tripod-mounted camera is; alignment instead solves for this offset once and
	// leaves the per-frame poses to flow through it (AppStage_AlignCameraByOriginMarker).
	//
	// Identity means poses are passed through in the source's own world space.
	virtual void setPoseOffset(const glm::mat4& worldToStageXform)= 0;
	virtual glm::mat4 getPoseOffset() const= 0;
	virtual bool hasPoseOffset() const= 0;

	// The lens the media was recorded with on the frame shown, for a source whose
	// media carries one. outLensSerial changes only when the media does, and is never
	// reused across sources. A camera applies the first lens offered under a serial
	// as an edit an undo reverts. The lens may change while the serial holds, as the
	// frame shown moves through the media, and the camera applies each such change
	// as derived per frame state that records no edit. An edit made after either
	// stands until the offered lens next changes.
	virtual bool getFrameCoupledLens(float& outFocusDistance, float& outApertureDiameterMM,
									 uint32_t& outLensSerial) const
	{
		return false;
	}
};
