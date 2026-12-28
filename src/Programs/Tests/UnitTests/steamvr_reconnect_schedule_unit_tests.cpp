// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

//-- includes -----
#include "unit_test.h"

#include "SteamVRReconnectSchedule.h"

//-- private functions -----
namespace
{
// Runs the clock until an attempt is due, in steps a frame long, and returns the wait
float waitForAttempt(SteamVRReconnectSchedule& schedule)
{
	const float k_stepSeconds= 0.01f;
	float elapsed= 0.f;
	while (elapsed < 60.f)
	{
		elapsed+= k_stepSeconds;
		if (schedule.update(k_stepSeconds))
			return elapsed;
	}
	return -1.f;
}

bool isNear(float value, float expected) { return value > expected - 0.05f && value < expected + 0.05f; }
} // namespace

static bool steamvr_reconnect_schedule_test_backoff()
{
	UNIT_TEST_BEGIN("waits double up to a steady interval and never stop")

	SteamVRReconnectSchedule schedule;

	// Nothing is due until an attempt has failed
	success&= UNIT_TEST_CHECK(!schedule.update(100.f));

	const float expectedWaits[]= {1.f, 2.f, 4.f, 5.f, 5.f, 5.f};
	for (const float expectedWait : expectedWaits)
	{
		schedule.onAttemptFailed();
		success&= UNIT_TEST_CHECK(isNear(waitForAttempt(schedule), expectedWait));
		// Due once, and then not again until the attempt it asked for has failed too
		success&= UNIT_TEST_CHECK(!schedule.update(100.f));
	}

	// Far past any attempt limit, the next one is still scheduled
	for (int attempt= 0; attempt < 1000; ++attempt)
	{
		schedule.onAttemptFailed();
		success&= schedule.update(SteamVRReconnectSchedule::k_steadyRetrySeconds);
	}
	success&= UNIT_TEST_CHECK(schedule.getFailureCount() == 1006);

	UNIT_TEST_COMPLETE()
}

static bool steamvr_reconnect_schedule_test_reset()
{
	UNIT_TEST_BEGIN("a connection and a quit both start the waits over")

	SteamVRReconnectSchedule schedule;
	schedule.onAttemptFailed();
	schedule.onAttemptFailed();
	schedule.onAttemptFailed();

	schedule.onConnected();
	success&= UNIT_TEST_CHECK(schedule.getFailureCount() == 0);
	success&= UNIT_TEST_CHECK(!schedule.update(100.f));
	schedule.onAttemptFailed();
	success&= UNIT_TEST_CHECK(isNear(waitForAttempt(schedule), SteamVRReconnectSchedule::k_firstRetrySeconds));

	// A quit holds the first attempt off while SteamVR exits
	schedule.onAttemptFailed();
	schedule.onRuntimeQuit();
	success&= UNIT_TEST_CHECK(schedule.getFailureCount() == 0);
	success&= UNIT_TEST_CHECK(isNear(waitForAttempt(schedule), SteamVRReconnectSchedule::k_quitHoldOffSeconds));
	schedule.onAttemptFailed();
	success&= UNIT_TEST_CHECK(isNear(waitForAttempt(schedule), SteamVRReconnectSchedule::k_firstRetrySeconds));

	UNIT_TEST_COMPLETE()
}

//-- public interface -----
bool run_steamvr_reconnect_schedule_unit_tests()
{
	UNIT_TEST_MODULE_BEGIN("steamvr_reconnect_schedule")
	UNIT_TEST_MODULE_CALL_TEST(steamvr_reconnect_schedule_test_backoff);
	UNIT_TEST_MODULE_CALL_TEST(steamvr_reconnect_schedule_test_reset);
	UNIT_TEST_MODULE_END()
}
