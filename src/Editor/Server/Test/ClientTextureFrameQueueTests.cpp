// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "ClientTextureFrameQueueTests.h"
#include "CameraRequestHandler.h"
#include "ClientTextureFrameQueue.h"
#include "MikanCameraRequests.h"
#include "unit_test.h"

#include <cstdint>
#include <string>

// The ring is built without initialize(), so its slots hold no textures and the lookups run
// without a graphics context. The rule under test is the slot a frame index resolves to.

bool client_texture_frame_queue_test_exact_match()
{
	UNIT_TEST_BEGIN("a frame index stamped on a slot serves that slot's client frame index")

	ClientTextureFrameQueue queue(3);
	queue.advanceWriteIndex(10, 500);
	queue.advanceWriteIndex(11, 501);
	queue.advanceWriteIndex(12, 502);

	int64_t clientFrameIndex= -1;
	success&= UNIT_TEST_CHECK(queue.getServedClientFrameIndex(11, clientFrameIndex) && clientFrameIndex == 501);
	success&= UNIT_TEST_CHECK(queue.getServedClientFrameIndex(10, clientFrameIndex) && clientFrameIndex == 500);

	// A fourth write takes the oldest slot
	queue.advanceWriteIndex(13, 503);
	success&= UNIT_TEST_CHECK(queue.getServedClientFrameIndex(13, clientFrameIndex) && clientFrameIndex == 503);
	success&= UNIT_TEST_CHECK(queue.getServedClientFrameIndex(11, clientFrameIndex) && clientFrameIndex == 501);
	success&= UNIT_TEST_CHECK(queue.getFrameIndexMissCount() == 0);

	UNIT_TEST_COMPLETE()
}

bool client_texture_frame_queue_test_miss_serves_newest()
{
	UNIT_TEST_BEGIN("a frame index the ring lacks serves the newest slot and the lookup counts no miss")

	ClientTextureFrameQueue queue(3);
	queue.advanceWriteIndex(20, 700);
	queue.advanceWriteIndex(21, 701);

	// A client behind the compositor: frame 25 never arrived
	int64_t clientFrameIndex= -1;
	success&= UNIT_TEST_CHECK(queue.getServedClientFrameIndex(25, clientFrameIndex) && clientFrameIndex == 701);
	success&= UNIT_TEST_CHECK(queue.getFrameIndexMissCount() == 0);

	// The getters resolve the same slot, and the color getter is the one that counts the miss
	queue.getColorTexture(25);
	success&= UNIT_TEST_CHECK(queue.getFrameIndexMissCount() == 1);

	// A lookup naming no frame serves the newest without a miss
	success&= UNIT_TEST_CHECK(queue.getServedClientFrameIndex(-1, clientFrameIndex) && clientFrameIndex == 701);

	UNIT_TEST_COMPLETE()
}

bool client_texture_frame_queue_test_free_running()
{
	UNIT_TEST_BEGIN("a free-running ring serves the newest slot's client frame index")

	ClientTextureFrameQueue queue(3);
	for (int64_t clientFrameIndex= 1; clientFrameIndex <= 5; ++clientFrameIndex)
	{
		queue.advanceWriteIndex(-1, clientFrameIndex);
	}

	// Whatever frame the compositor asks for, the slots name none, so the newest serves
	int64_t clientFrameIndex= -1;
	success&= UNIT_TEST_CHECK(queue.getServedClientFrameIndex(1042, clientFrameIndex) && clientFrameIndex == 5);
	success&= UNIT_TEST_CHECK(queue.getServedClientFrameIndex(-1, clientFrameIndex) && clientFrameIndex == 5);

	queue.advanceWriteIndex(-1, 6);
	success&= UNIT_TEST_CHECK(queue.getServedClientFrameIndex(1043, clientFrameIndex) && clientFrameIndex == 6);

	// A free-running client is never a miss
	queue.getColorTexture(1043);
	success&= UNIT_TEST_CHECK(queue.getFrameIndexMissCount() == 0);

	UNIT_TEST_COMPLETE()
}

bool client_texture_frame_queue_test_nothing_written()
{
	UNIT_TEST_BEGIN("a ring with nothing written serves no client frame")

	ClientTextureFrameQueue queue(3);
	int64_t clientFrameIndex= 99;
	success&= UNIT_TEST_CHECK(!queue.getServedClientFrameIndex(7, clientFrameIndex) && clientFrameIndex == -1);
	success&= UNIT_TEST_CHECK(!queue.getServedClientFrameIndex(-1, clientFrameIndex) && clientFrameIndex == -1);
	success&= UNIT_TEST_CHECK(queue.getColorTexture(7) == nullptr && queue.getFrameIndexMissCount() == 0);

	UNIT_TEST_COMPLETE()
}

bool client_texture_frame_queue_test_publish_client_frame_index()
{
	UNIT_TEST_BEGIN("a publish keeps its client frame index, and one without it takes its frame index")

	PublishCameraRenderTargetTextures request;
	success&= UNIT_TEST_CHECK(request.client_frame_index == -1);

	// A free-running client names its own frame
	success&= UNIT_TEST_CHECK(CameraRequestHandler::readPublishRequest(
		R"({"camera_id": 2, "frame_index": -1, "client_frame_index": 17})", request));
	success&= UNIT_TEST_CHECK(request.camera_id == 2 && request.frame_index == -1 && request.client_frame_index == 17);

	// An older client sends no client frame index at all
	request= PublishCameraRenderTargetTextures();
	success&=
		UNIT_TEST_CHECK(CameraRequestHandler::readPublishRequest(R"({"camera_id": 2, "frame_index": 42})", request));
	success&= UNIT_TEST_CHECK(request.frame_index == 42 && request.client_frame_index == 42);

	// A client that leaves the default sends -1
	request= PublishCameraRenderTargetTextures();
	success&= UNIT_TEST_CHECK(CameraRequestHandler::readPublishRequest(
		R"({"camera_id": 2, "frame_index": 43, "client_frame_index": -1})", request));
	success&= UNIT_TEST_CHECK(request.frame_index == 43 && request.client_frame_index == 43);

	success&= UNIT_TEST_CHECK(!CameraRequestHandler::readPublishRequest("not json", request));
	success&= UNIT_TEST_CHECK(
		!CameraRequestHandler::readPublishRequest(R"({"camera_id": 2, "frame_index": "late"})", request));

	UNIT_TEST_COMPLETE()
}

bool run_client_texture_frame_queue_tests()
{
	UNIT_TEST_MODULE_BEGIN("client_texture_frame_queue")
	UNIT_TEST_MODULE_CALL_TEST(client_texture_frame_queue_test_exact_match);
	UNIT_TEST_MODULE_CALL_TEST(client_texture_frame_queue_test_miss_serves_newest);
	UNIT_TEST_MODULE_CALL_TEST(client_texture_frame_queue_test_free_running);
	UNIT_TEST_MODULE_CALL_TEST(client_texture_frame_queue_test_nothing_written);
	UNIT_TEST_MODULE_CALL_TEST(client_texture_frame_queue_test_publish_client_frame_index);
	UNIT_TEST_MODULE_END()
}
