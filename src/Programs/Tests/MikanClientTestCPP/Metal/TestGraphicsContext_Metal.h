// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "TestGraphicsContext.h"

#include <memory>

// The Metal objects live in the Objective-C++ source, so this header stays plain C++ for the
// shared code that includes it
class TestGraphicsContext_Metal : public TestGraphicsContext,
								  public std::enable_shared_from_this<TestGraphicsContext_Metal>
{
public:
	TestGraphicsContext_Metal(class TestApp* ownerApp);
	virtual ~TestGraphicsContext_Metal();

	// The device and command queue as id<MTLDevice> and id<MTLCommandQueue>, not retained
	void* getMetalDevice() const;
	void* getMetalCommandQueue() const;

	virtual MikanClientGraphicsApi getGraphicsApi() const override { return MikanClientGraphicsApi_Metal; }
	virtual void* getGraphicsDeviceInterface() const override;
	virtual void* getGraphicsCommandQueueInterface() const override;
	virtual struct SDL_Window* getSDLWindow() const override { return m_sdlWindow; }
	virtual TestCameraRenderTargetPtr allocateCameraRenderTarget(int cameraId) override;
	virtual bool create(int windowWidth, int windowHeight) override;
	virtual void recreateMainRenderTarget() override;
	virtual void renderMainTarget() const override;
	virtual bool renderToCameraTarget(class TestCameraRenderTarget* cameraRenderTarget) override;
	virtual void dispose() override;
	virtual MikanCameraID getLastRenderedCameraId() const override { return m_lastRenderedCameraId; }
	virtual bool readCameraTargetPixels(class TestCameraRenderTarget* cameraRenderTarget,
										std::vector<uint8_t>& outRgbaPixels, int& outWidth, int& outHeight) override;

private:
	struct MetalState;
	std::unique_ptr<MetalState> m_metal;

	struct SDL_Window* m_sdlWindow= nullptr;
	void* m_sdlMetalView= nullptr;

	MikanCameraID m_lastRenderedCameraId= INVALID_MIKAN_ID;
};
