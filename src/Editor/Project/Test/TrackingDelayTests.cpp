// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "TrackingDelayTests.h"
#include "CameraComponent.h"
#include "TimedSampleHistory.h"
#include "VRDeviceMath.h"
#include "unit_test.h"

#include <math.h>

namespace
{
const float k_epsilon= 1e-5f;

bool is_nearly_equal(double a, double b) { return fabs(a - b) < k_epsilon; }

// A history holding the value 10 * t at each of the times 1, 2, 3, ...
TimedSampleHistory<int> make_history(size_t capacity, int sampleCount)
{
	TimedSampleHistory<int> history(capacity);
	for (int i= 1; i <= sampleCount; ++i)
		history.addSample((double)i)= 10 * i;

	return history;
}

configuru::Config make_camera_json(const char* delayKey, const configuru::Config& delayValue)
{
	configuru::Config pt= CameraDefinition().writeToJSON();
	pt.erase(CameraDefinition::k_trackingDelaySecondsPropertyId);
	pt[delayKey]= delayValue;

	return pt;
}
} // namespace

bool run_tracking_delay_tests()
{
	UNIT_TEST_MODULE_BEGIN("tracking_delay")
	UNIT_TEST_MODULE_CALL_TEST(tracking_delay_test_history_bracket);
	UNIT_TEST_MODULE_CALL_TEST(tracking_delay_test_history_limits);
	UNIT_TEST_MODULE_CALL_TEST(tracking_delay_test_pose_interpolation);
	UNIT_TEST_MODULE_CALL_TEST(tracking_delay_test_camera_persistence);
	UNIT_TEST_MODULE_END()
}

bool tracking_delay_test_history_bracket()
{
	UNIT_TEST_BEGIN("a time between two samples gives both and how far between")

	const TimedSampleHistory<int> history= make_history(8, 4);
	TimedSampleHistory<int>::Bracket bracket;

	success&= UNIT_TEST_CHECK(history.findBracket(2.25, bracket));
	success&= UNIT_TEST_CHECK(*bracket.older == 20 && *bracket.newer == 30);
	success&= UNIT_TEST_CHECK(is_nearly_equal(bracket.blend, 0.25));

	// A time that lands on a sample is that sample, with none of the next one blended in
	success&= UNIT_TEST_CHECK(history.findBracket(3.0, bracket));
	success&= UNIT_TEST_CHECK(*bracket.older == 30);
	success&= UNIT_TEST_CHECK(is_nearly_equal(bracket.blend, 0.0));

	UNIT_TEST_COMPLETE()
}

bool tracking_delay_test_history_limits()
{
	UNIT_TEST_BEGIN("a time outside the history gives its nearest end")

	TimedSampleHistory<int>::Bracket bracket;

	const TimedSampleHistory<int> emptyHistory(8);
	success&= UNIT_TEST_CHECK(!emptyHistory.findBracket(1.0, bracket));

	// Ten samples through a ring of four leaves the times 7 to 10
	const TimedSampleHistory<int> history= make_history(4, 10);
	success&= UNIT_TEST_CHECK(history.size() == 4);
	success&= UNIT_TEST_CHECK(is_nearly_equal(history.getNewestTimeSeconds(), 10.0));

	success&= UNIT_TEST_CHECK(history.findBracket(12.0, bracket));
	success&= UNIT_TEST_CHECK(*bracket.older == 100 && bracket.older == bracket.newer);

	success&= UNIT_TEST_CHECK(history.findBracket(2.0, bracket));
	success&= UNIT_TEST_CHECK(*bracket.older == 70 && bracket.older == bracket.newer);

	success&= UNIT_TEST_CHECK(history.findBracket(7.5, bracket));
	success&= UNIT_TEST_CHECK(*bracket.older == 70 && *bracket.newer == 80);
	success&= UNIT_TEST_CHECK(is_nearly_equal(bracket.blend, 0.5));

	UNIT_TEST_COMPLETE()
}

bool tracking_delay_test_pose_interpolation()
{
	UNIT_TEST_BEGIN("a pose between two poses moves along a line and the shortest arc")

	// A quarter turn about Y, written with the negated quaternion so the long way round is on offer
	const float halfAngle= 0.25f * 3.14159265f;
	VRDevicePose from;
	VRDevicePose to;
	to.position= {1.f, 2.f, -4.f};
	to.orientation= {-cosf(halfAngle), 0.f, -sinf(halfAngle), 0.f};

	const VRDevicePose start= VRDevicePose_interpolate(from, to, 0.f);
	success&= UNIT_TEST_CHECK(is_nearly_equal(start.position.x, 0.f) && is_nearly_equal(start.orientation.w, 1.f));

	// Halfway is an eighth of a turn about Y
	const VRDevicePose middle= VRDevicePose_interpolate(from, to, 0.5f);
	success&= UNIT_TEST_CHECK(is_nearly_equal(middle.position.x, 0.5f) && is_nearly_equal(middle.position.y, 1.f)
							  && is_nearly_equal(middle.position.z, -2.f));
	success&= UNIT_TEST_CHECK(is_nearly_equal(fabs(middle.orientation.w), cosf(0.5f * halfAngle)));
	success&= UNIT_TEST_CHECK(is_nearly_equal(fabs(middle.orientation.y), sinf(0.5f * halfAngle)));
	success&= UNIT_TEST_CHECK(is_nearly_equal(middle.orientation.x, 0.f) && is_nearly_equal(middle.orientation.z, 0.f));

	const VRDevicePose end= VRDevicePose_interpolate(from, to, 1.f);
	success&= UNIT_TEST_CHECK(is_nearly_equal(end.position.z, -4.f));
	success&= UNIT_TEST_CHECK(is_nearly_equal(fabs(end.orientation.y), sinf(halfAngle)));

	UNIT_TEST_COMPLETE()
}

bool tracking_delay_test_camera_persistence()
{
	UNIT_TEST_BEGIN("a camera keeps its delay in seconds and reads an old count of ticks")

	CameraDefinition definition;
	definition.setTrackingDelaySeconds(0.085f);

	CameraDefinition reloaded;
	reloaded.readFromJSON(definition.writeToJSON());
	success&= UNIT_TEST_CHECK(is_nearly_equal(reloaded.getTrackingDelaySeconds(), 0.085f));

	// A delay outside what the pose history covers is clamped
	definition.setTrackingDelaySeconds(10.f);
	success&= UNIT_TEST_CHECK(
		is_nearly_equal(definition.getTrackingDelaySeconds(), CameraDefinition::k_maxTrackingDelaySeconds));
	definition.setTrackingDelaySeconds(-1.f);
	success&= UNIT_TEST_CHECK(is_nearly_equal(definition.getTrackingDelaySeconds(), 0.f));

	// Six ticks at sixty a second
	CameraDefinition legacy;
	legacy.readFromJSON(make_camera_json("tracking_frame_delay", 6));
	success&= UNIT_TEST_CHECK(is_nearly_equal(legacy.getTrackingDelaySeconds(), 0.1f));

	UNIT_TEST_COMPLETE()
}
