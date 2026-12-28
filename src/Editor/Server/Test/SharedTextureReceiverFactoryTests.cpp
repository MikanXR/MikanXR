// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "SharedTextureReceiverFactoryTests.h"
#include "unit_test.h"

#include "SharedTextureReader.h"
#include "SharedTextureReceiver.h"

#include <memory>
#include <stdint.h>
#include <string>
#include <vector>

namespace
{
class FakeSharedTextureReceiver : public ISharedTextureReceiver
{
public:
	bool getFrameSize(uint32_t& outWidth, uint32_t& outHeight) override
	{
		outWidth= 0;
		outHeight= 0;
		return false;
	}
	bool hasFrame(int64_t frameIndex) override { return false; }
	bool receiveFrame(int64_t frameIndex, uint32_t glTextureId) override { return false; }
	void discardFrame(int64_t frameIndex) override {}
};

// A receiver whose frames say their own index when they arrive
class FakeAnnouncingReceiver : public ISharedTextureReceiver
{
public:
	bool getFrameSize(uint32_t& outWidth, uint32_t& outHeight) override
	{
		outWidth= 64;
		outHeight= 32;
		return true;
	}
	bool hasFrame(int64_t frameIndex) override
	{
		askedFrameIndices.push_back(frameIndex);
		return bHasArrivedFrame && frameIndex == arrivedFrameIndex;
	}
	bool receiveFrame(int64_t frameIndex, uint32_t glTextureId) override { return false; }
	void discardFrame(int64_t frameIndex) override
	{
		discardedFrameIndices.push_back(frameIndex);
		bHasArrivedFrame= false;
	}
	bool announcesFrames() override { return true; }
	bool peekArrivedFrame(int64_t& outFrameIndex) override
	{
		outFrameIndex= arrivedFrameIndex;
		return bHasArrivedFrame;
	}

	bool bHasArrivedFrame= false;
	int64_t arrivedFrameIndex= 0;
	std::vector<int64_t> askedFrameIndices;
	std::vector<int64_t> discardedFrameIndices;
};

// A receiver whose buffers follow the publish, holding the frames given to it
class FakeLateReceiver : public ISharedTextureReceiver
{
public:
	bool getFrameSize(uint32_t& outWidth, uint32_t& outHeight) override
	{
		outWidth= 64;
		outHeight= 32;
		return true;
	}
	bool hasFrame(int64_t frameIndex) override
	{
		for (const int64_t arrivedFrameIndex : arrivedFrameIndices)
		{
			if (arrivedFrameIndex == frameIndex)
				return true;
		}
		return false;
	}
	bool receiveFrame(int64_t frameIndex, uint32_t glTextureId) override { return false; }
	void discardFrame(int64_t frameIndex) override { discardedFrameIndices.push_back(frameIndex); }

	std::vector<int64_t> arrivedFrameIndices;
	std::vector<int64_t> discardedFrameIndices;
};

struct ReceiverRequest
{
	std::string senderName;
	SharedColorBufferType bufferType;
};

// Records every request and hands out fake receivers, or none once the request count
// reaches the given limit
struct FakeReceiverFactory
{
	std::vector<ReceiverRequest> requests;
	std::vector<std::weak_ptr<ISharedTextureReceiver>> receivers;
	size_t receiverLimit= SIZE_MAX;

	SharedTextureReceiverFactory makeFactory()
	{
		return [this](const std::string& senderName, SharedColorBufferType bufferType) -> ISharedTextureReceiverPtr
		{
			requests.push_back({senderName, bufferType});
			if (requests.size() > receiverLimit)
				return nullptr;

			ISharedTextureReceiverPtr receiver= std::make_shared<FakeSharedTextureReceiver>();
			receivers.push_back(receiver);
			return receiver;
		};
	}
};

MikanRenderTargetDescriptor makeDescriptor(MikanClientGraphicsApi graphicsAPI, MikanDepthBufferType depthBufferType,
										   MikanShadowBufferType shadowBufferType)
{
	MikanRenderTargetDescriptor descriptor= {};
	descriptor.color_buffer_type= MikanColorBuffer_RGBA32;
	descriptor.depth_buffer_type= depthBufferType;
	descriptor.shadow_buffer_type= shadowBufferType;
	descriptor.width= 64;
	descriptor.height= 32;
	descriptor.graphicsAPI= graphicsAPI;
	return descriptor;
}
} // namespace

bool run_shared_texture_receiver_factory_tests()
{
	UNIT_TEST_MODULE_BEGIN("shared_texture_receiver_factory")
	UNIT_TEST_MODULE_CALL_TEST(receiver_factory_test_color_only);
	UNIT_TEST_MODULE_CALL_TEST(receiver_factory_test_all_buffers_unknown_api);
	UNIT_TEST_MODULE_CALL_TEST(receiver_factory_test_no_receiver_fails_without_fallback);
	UNIT_TEST_MODULE_CALL_TEST(receiver_factory_test_dispose_releases_receivers);
	UNIT_TEST_MODULE_CALL_TEST(receiver_factory_test_announced_frames);
	UNIT_TEST_MODULE_CALL_TEST(receiver_factory_test_pending_frame_keeps_client_frame_index);
	UNIT_TEST_MODULE_END()
}

bool receiver_factory_test_color_only()
{
	UNIT_TEST_BEGIN("a set factory is asked only for the color buffer when depth and shadow are absent")

	FakeReceiverFactory fakeFactory;
	SharedTextureReadAccessor accessor("remote_client", 0);
	accessor.setReceiverFactory(fakeFactory.makeFactory());

	const MikanRenderTargetDescriptor descriptor=
		makeDescriptor(MikanClientGraphicsApi_OpenGL, MikanDepthBuffer_NODEPTH, MikanShadowBuffer_NOSHADOW);
	success&= UNIT_TEST_CHECK(accessor.initialize(&descriptor));
	success&= UNIT_TEST_CHECK(fakeFactory.requests.size() == 1);
	if (fakeFactory.requests.size() == 1)
	{
		success&= UNIT_TEST_CHECK(fakeFactory.requests[0].senderName == accessor.getColorSenderName());
		success&= UNIT_TEST_CHECK(fakeFactory.requests[0].bufferType == SharedColorBufferType::RGBA32);
	}

	UNIT_TEST_COMPLETE()
}

bool receiver_factory_test_all_buffers_unknown_api()
{
	UNIT_TEST_BEGIN("a set factory builds every named buffer's receiver for an UNKNOWN graphics API")

	FakeReceiverFactory fakeFactory;
	SharedTextureReadAccessor accessor("remote_client", 1);
	accessor.setReceiverFactory(fakeFactory.makeFactory());

	const MikanRenderTargetDescriptor descriptor=
		makeDescriptor(MikanClientGraphicsApi_UNKNOWN, MikanDepthBuffer_FLOAT_DEVICE_DEPTH, MikanShadowBuffer_RGBA16F);
	success&= UNIT_TEST_CHECK(accessor.initialize(&descriptor));
	success&= UNIT_TEST_CHECK(fakeFactory.requests.size() == 3);
	if (fakeFactory.requests.size() == 3)
	{
		success&= UNIT_TEST_CHECK(fakeFactory.requests[0].senderName == accessor.getColorSenderName());
		success&= UNIT_TEST_CHECK(fakeFactory.requests[0].bufferType == SharedColorBufferType::RGBA32);
		success&= UNIT_TEST_CHECK(fakeFactory.requests[1].senderName == accessor.getDepthSenderName());
		success&= UNIT_TEST_CHECK(fakeFactory.requests[1].bufferType == SharedColorBufferType::RGBA32);
		success&= UNIT_TEST_CHECK(fakeFactory.requests[2].senderName == accessor.getShadowSenderName());
		success&= UNIT_TEST_CHECK(fakeFactory.requests[2].bufferType == SharedColorBufferType::RGBA16F);
	}
	success&= UNIT_TEST_CHECK(!accessor.getDepthSenderName().empty());
	success&= UNIT_TEST_CHECK(!accessor.getShadowSenderName().empty());

	UNIT_TEST_COMPLETE()
}

bool receiver_factory_test_no_receiver_fails_without_fallback()
{
	UNIT_TEST_BEGIN("a factory that gives no receiver fails initialize with no Spout fallback")

	// An OpenGL client is one the Spout reader would accept, so a fallback would succeed
	{
		FakeReceiverFactory fakeFactory;
		fakeFactory.receiverLimit= 0;
		SharedTextureReadAccessor accessor("remote_client", 2);
		accessor.setReceiverFactory(fakeFactory.makeFactory());

		const MikanRenderTargetDescriptor descriptor=
			makeDescriptor(MikanClientGraphicsApi_OpenGL, MikanDepthBuffer_NODEPTH, MikanShadowBuffer_NOSHADOW);
		success&= UNIT_TEST_CHECK(!accessor.initialize(&descriptor));
		success&= UNIT_TEST_CHECK(fakeFactory.requests.size() == 1);
		success&= UNIT_TEST_CHECK(!accessor.readRenderTargetTextures(1, 1));
	}

	// A missing depth receiver fails the whole reader, and the color receiver it made is let go
	{
		FakeReceiverFactory fakeFactory;
		fakeFactory.receiverLimit= 1;
		SharedTextureReadAccessor accessor("remote_client", 3);
		accessor.setReceiverFactory(fakeFactory.makeFactory());

		const MikanRenderTargetDescriptor descriptor= makeDescriptor(
			MikanClientGraphicsApi_Direct3D11, MikanDepthBuffer_PACK_DEPTH_RGBA, MikanShadowBuffer_NOSHADOW);
		success&= UNIT_TEST_CHECK(!accessor.initialize(&descriptor));
		success&= UNIT_TEST_CHECK(fakeFactory.requests.size() == 2);
		success&= UNIT_TEST_CHECK(fakeFactory.receivers.size() == 1);
		if (fakeFactory.receivers.size() == 1)
		{
			success&= UNIT_TEST_CHECK(fakeFactory.receivers[0].expired());
		}
	}

	UNIT_TEST_COMPLETE()
}

bool receiver_factory_test_dispose_releases_receivers()
{
	UNIT_TEST_BEGIN("dispose lets go of a factory-built reader's receivers")

	FakeReceiverFactory fakeFactory;
	SharedTextureReadAccessor accessor("remote_client", 4);
	accessor.setReceiverFactory(fakeFactory.makeFactory());

	const MikanRenderTargetDescriptor descriptor=
		makeDescriptor(MikanClientGraphicsApi_OpenGL, MikanDepthBuffer_FLOAT_SCENE_DEPTH, MikanShadowBuffer_RGBA32);
	success&= UNIT_TEST_CHECK(accessor.initialize(&descriptor));
	success&= UNIT_TEST_CHECK(fakeFactory.receivers.size() == 3);

	// No frame has arrived, so the publish is held pending rather than read
	success&= UNIT_TEST_CHECK(!accessor.readRenderTargetTextures(1, 1));

	accessor.dispose();
	for (const std::weak_ptr<ISharedTextureReceiver>& receiver : fakeFactory.receivers)
	{
		success&= UNIT_TEST_CHECK(receiver.expired());
	}
	success&= UNIT_TEST_CHECK(accessor.getClientGraphicsAPI() == MikanClientGraphicsApi_UNKNOWN);

	int64_t pendingFrameIndex= 0;
	int64_t pendingClientFrameIndex= 0;
	success&= UNIT_TEST_CHECK(!accessor.readRenderTargetTextures(2, 2));
	success&= UNIT_TEST_CHECK(!accessor.readPendingRenderTargetTextures(pendingFrameIndex, pendingClientFrameIndex));

	UNIT_TEST_COMPLETE()
}

bool receiver_factory_test_announced_frames()
{
	UNIT_TEST_BEGIN("frames that announce themselves are read when they arrive, never on the publish")

	std::shared_ptr<FakeAnnouncingReceiver> receiver= std::make_shared<FakeAnnouncingReceiver>();
	SharedTextureReadAccessor accessor("remote_client", 4);
	accessor.setReceiverFactory([receiver](const std::string&, SharedColorBufferType) -> ISharedTextureReceiverPtr
								{ return receiver; });

	const MikanRenderTargetDescriptor descriptor=
		makeDescriptor(MikanClientGraphicsApi_OpenGL, MikanDepthBuffer_NODEPTH, MikanShadowBuffer_NOSHADOW);
	success&= UNIT_TEST_CHECK(accessor.initialize(&descriptor));

	// The publish crosses ahead of its frame: it reads nothing and nothing is asked for it
	int64_t readFrameIndex= 0;
	int64_t readClientFrameIndex= 0;
	success&= UNIT_TEST_CHECK(!accessor.readRenderTargetTextures(7, 300));
	success&= UNIT_TEST_CHECK(receiver->askedFrameIndices.empty());
	success&= UNIT_TEST_CHECK(!accessor.readPendingRenderTargetTextures(readFrameIndex, readClientFrameIndex));
	success&= UNIT_TEST_CHECK(receiver->askedFrameIndices.empty());
	success&= UNIT_TEST_CHECK(receiver->discardedFrameIndices.empty());

	// The frame arrives under an index of its own, which is the one it is asked for by. With
	// no texture to read it into, the read fails and the frame is let go, so the next is not
	// held up behind it.
	receiver->bHasArrivedFrame= true;
	receiver->arrivedFrameIndex= 5;
	success&= UNIT_TEST_CHECK(!accessor.readPendingRenderTargetTextures(readFrameIndex, readClientFrameIndex));
	success&= UNIT_TEST_CHECK(receiver->askedFrameIndices == std::vector<int64_t>{5});
	success&= UNIT_TEST_CHECK(receiver->discardedFrameIndices == std::vector<int64_t>{5});
	success&= UNIT_TEST_CHECK(accessor.getLastFrameRenderedIndex() == 0);

	accessor.dispose();

	UNIT_TEST_COMPLETE()
}

bool receiver_factory_test_pending_frame_keeps_client_frame_index()
{
	UNIT_TEST_BEGIN("a publish held for its buffers gives its client frame index when they arrive")

	std::shared_ptr<FakeLateReceiver> receiver= std::make_shared<FakeLateReceiver>();
	SharedTextureReadAccessor accessor("remote_client", 5);
	accessor.setReceiverFactory([receiver](const std::string&, SharedColorBufferType) -> ISharedTextureReceiverPtr
								{ return receiver; });

	const MikanRenderTargetDescriptor descriptor=
		makeDescriptor(MikanClientGraphicsApi_OpenGL, MikanDepthBuffer_NODEPTH, MikanShadowBuffer_NOSHADOW);
	success&= UNIT_TEST_CHECK(accessor.initialize(&descriptor));

	// The publish of frame 7, the client's frame 300, arrives ahead of its buffers
	int64_t readFrameIndex= -2;
	int64_t readClientFrameIndex= -2;
	success&= UNIT_TEST_CHECK(!accessor.readRenderTargetTextures(7, 300));
	success&= UNIT_TEST_CHECK(!accessor.readPendingRenderTargetTextures(readFrameIndex, readClientFrameIndex));
	success&= UNIT_TEST_CHECK(readFrameIndex == -2 && readClientFrameIndex == -2);

	// The buffers arrive. With no texture to read them into the read fails, and the frame's
	// indices are still given.
	receiver->arrivedFrameIndices.push_back(7);
	accessor.readPendingRenderTargetTextures(readFrameIndex, readClientFrameIndex);
	success&= UNIT_TEST_CHECK(readFrameIndex == 7);
	success&= UNIT_TEST_CHECK(readClientFrameIndex == 300);
	success&= UNIT_TEST_CHECK(accessor.getLastFrameRenderedIndex() == 7);

	// The frame is no longer pending
	readFrameIndex= -2;
	success&= UNIT_TEST_CHECK(!accessor.readPendingRenderTargetTextures(readFrameIndex, readClientFrameIndex));
	success&= UNIT_TEST_CHECK(readFrameIndex == -2);

	// A newer publish replaces a pending one whose buffers never came, keeping its own index
	success&= UNIT_TEST_CHECK(!accessor.readRenderTargetTextures(8, 301));
	success&= UNIT_TEST_CHECK(!accessor.readRenderTargetTextures(9, 302));
	success&= UNIT_TEST_CHECK(receiver->discardedFrameIndices == std::vector<int64_t>{8});
	receiver->arrivedFrameIndices.push_back(9);
	accessor.readPendingRenderTargetTextures(readFrameIndex, readClientFrameIndex);
	success&= UNIT_TEST_CHECK(readFrameIndex == 9 && readClientFrameIndex == 302);

	accessor.dispose();

	UNIT_TEST_COMPLETE()
}
