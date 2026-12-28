// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "MkRendererFwd.h"
#include "TestGraphicsContext.h"

#include <memory>

#include <glm/glm.hpp>

class TestGraphicsContext_GL : public TestGraphicsContext, public std::enable_shared_from_this<TestGraphicsContext_GL>
{
public:
	TestGraphicsContext_GL(class TestApp* ownerApp);

	MkStateStack& getMkStateStack();

	/// Has the context made through GLX where EGL is the default. Called before create.
	void setUseGlx(bool bUseGlx) { m_bUseGlx= bUseGlx; }

	virtual MikanClientGraphicsApi getGraphicsApi() const override { return MikanClientGraphicsApi_OpenGL; }
	virtual void* getGraphicsDeviceInterface() const override;
	virtual struct SDL_Window* getSDLWindow() const override;
	virtual TestCameraRenderTargetPtr allocateCameraRenderTarget(int cameraId) override;
	virtual bool create(int windowWidth, int windowHeight) override;
	virtual void recreateMainRenderTarget() override;
	virtual void renderMainTarget() const override;
	virtual bool renderToCameraTarget(class TestCameraRenderTarget* cameraRenderTarget) override;
	virtual void dispose() override;

protected:
	class TestMkWindow* getTestMkWindow() const;
	bool initializeCubeGeometry();
	bool initializeShadowMaterials();
	void renderTexture(IMkTextureConstPtr texture) const;
	void renderColorTexture(class TestCameraRenderTarget_GL* glRenderTarget) const;
	void renderShadowSceneColorTexture(class TestCameraRenderTarget_GL* glRenderTarget) const;
	void renderNormalizedDepthTexture(class TestCameraRenderTarget_GL* glRenderTarget) const;
	void renderPackedDepthTexture(class TestCameraRenderTarget_GL* glRenderTarget, IMikanAPIPtr mikanApi) const;
	void renderCube(const glm::mat4& viewProj, const glm::mat4& cubeXform) const;
	void renderShadow(class TestCameraRenderTarget_GL* glRenderTarget) const;

private:
	IMkGraphicsContextPtr m_mkWindow;
	IMkTriangulatedMeshPtr m_viewportQuadMesh;
	IMkTriangulatedMeshPtr m_depthNormalizeQuadMesh;
	// Draws the shadow scene's shadow over the shadow target
	IMkTriangulatedMeshPtr m_shadowQuadMesh;
	// Draws the shadow scene's color target over its shadow, in the window
	IMkTriangulatedMeshPtr m_shadowSceneColorQuadMesh;
	IMkTriangulatedMeshPtr m_boxMesh;
	IMkExternalTexturePtr m_depthPackExternalTexture;

	MikanCameraID m_lastRenderedCameraId= INVALID_MIKAN_ID;
	bool m_bUseGlx= false;
};