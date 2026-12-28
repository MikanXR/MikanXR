// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "VRDevicePoseHoldTests.h"
#include "VRObject/VRDevicePoseHold.h"
#include "unit_test.h"

#include "glm/ext/matrix_transform.hpp"

namespace
{
// A device whose tracking comes and goes, feeding a hold the way a pose view does
struct TestPoseSource
{
	bool bIsTracked= false;
	glm::mat4 pose= glm::mat4(1.f);

	void feed(VRDevicePoseHold& hold) const
	{
		if (bIsTracked)
			hold.setTrackedPose(pose);
		else
			hold.setTrackingLost();
	}
};
} // namespace

bool run_vr_device_pose_hold_tests()
{
	UNIT_TEST_MODULE_BEGIN("vr_device_pose_hold")
	UNIT_TEST_MODULE_CALL_TEST(vr_device_pose_hold_test_tracking_loss);
	UNIT_TEST_MODULE_END()
}

bool vr_device_pose_hold_test_tracking_loss()
{
	UNIT_TEST_BEGIN("a lost device keeps its last tracked pose")

	const glm::mat4 firstPose= glm::translate(glm::mat4(1.f), glm::vec3(1.f, 2.f, 3.f));
	const glm::mat4 secondPose= glm::translate(glm::mat4(1.f), glm::vec3(4.f, 5.f, 6.f));

	TestPoseSource source;
	VRDevicePoseHold hold;

	// Never tracked: there is nothing to hold
	source.feed(hold);
	success&= !hold.hasPose() && !hold.isTracked();

	source.bIsTracked= true;
	source.pose= firstPose;
	source.feed(hold);
	success&= hold.hasPose() && hold.isTracked() && hold.getPose() == firstPose;

	// Tracking drops, and the source's pose goes to garbage the hold must not take
	source.bIsTracked= false;
	source.pose= glm::mat4(0.f);
	source.feed(hold);
	source.feed(hold);
	success&= hold.hasPose() && !hold.isTracked() && hold.getPose() == firstPose;

	source.bIsTracked= true;
	source.pose= secondPose;
	source.feed(hold);
	success&= hold.hasPose() && hold.isTracked() && hold.getPose() == secondPose;

	UNIT_TEST_COMPLETE()
}
