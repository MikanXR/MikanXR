// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "MikanAPI.h"
#include "TestCameraRenderTarget.h"

#include <glm/glm.hpp>

#include <memory>

// The Metal textures live in the Objective-C++ source, so this header stays plain C++
class TestCameraRenderTarget_Metal : public TestCameraRenderTarget
{
public:
	TestCameraRenderTarget_Metal(TestGraphicsContextPtr ownerContext, int cameraId);
	virtual ~TestCameraRenderTarget_Metal();

	// The targets as id<MTLTexture>, not retained: BGRA8Unorm color and shadow, Depth32Float depth
	void* getColorTexture() const;
	void* getDepthTexture() const;
	void* getShadowTexture() const;
	bool getIsInitialized() const;

	const glm::vec3& getCameraPosition() const { return m_cameraPosition; }
	const glm::vec3& getCameraForward() const { return m_cameraForward; }
	const glm::vec3& getCameraUp() const { return m_cameraUp; }
	const glm::vec3& getCameraRight() const { return m_cameraRight; }
	glm::mat4 getViewProjectionMatrix() const { return m_projMatrix * m_viewMatrix; }

protected:
	virtual bool createGraphicsAPIResources(int textureWidth, int textureHeight) override;
	virtual void bindGraphicsAPIResource() override;
	virtual void unbindGraphicsAPIResource() override;
	virtual void freeGraphicsAPIResources() override;
	virtual void* getGraphicsApiColorTexturePtr() const override;
	virtual void* getGraphicsApiDepthTexturePtr() const override;
	virtual void* getGraphicsApiShadowTexturePtr() const override;

	virtual void updateCameraViewMatrix(const struct MikanCameraNewFrameEvent& newFrameEvent) override;
	virtual void updateCameraProjectionMatrix(const struct MikanCameraNewFrameEvent& newFrameEvent) override;

private:
	struct MetalTextures;
	std::unique_ptr<MetalTextures> m_textures;

	glm::mat4 m_projMatrix= glm::mat4(1.0f);
	glm::mat4 m_viewMatrix= glm::mat4(1.0f);
	glm::vec3 m_cameraPosition= glm::vec3(0.0f);
	glm::vec3 m_cameraForward= glm::vec3(0.0f, 0.0f, -1.0f);
	glm::vec3 m_cameraUp= glm::vec3(0.0f, 1.0f, 0.0f);
	glm::vec3 m_cameraRight= glm::vec3(1.0f, 0.0f, 0.0f);
};
