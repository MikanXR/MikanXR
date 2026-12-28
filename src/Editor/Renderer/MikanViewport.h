// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include "MulticastDelegate.h"
#include "MikanRendererFwd.h"
#include "IMkViewport.h"

#include "memory"
#include "vector"

#include "glm/ext/vector_int2_sized.hpp"
#include "glm/ext/vector_int4_sized.hpp"
#include "glm/ext/vector_float2.hpp"
#include "glm/ext/vector_float3.hpp"
#include "glm/ext/vector_float4.hpp"

class MikanViewport final : public std::enable_shared_from_this<MikanViewport>, public IMkViewport
{
public:
	MikanViewport(const class IEditorWindow* ownerWindow);
	virtual ~MikanViewport();

	virtual glm::i32vec2 getViewportOrigin() const override { return m_viewportOrigin; }
	virtual glm::i32vec2 getViewportSize() const override { return m_viewportSize; }

	// The rect's space follows the render target, so set the render target first.
	// Without one the rect is in window pixels and is clamped to the window. With
	// one it is in ImGui screen space (desktop pixels, since the main window's GUI
	// runs multi-viewports), where a torn-out panel's rect sits outside the window,
	// so it is taken as given.
	virtual void setViewport(const glm::i32vec2& viewportOrigin, const glm::i32vec2& viewportSize) override;
	virtual void setBackgroundColor(const glm::vec3& color) override;
	const glm::vec4& getBackgroundColor() const { return m_backgroundColor; }

	inline void setIsRenderingEnabled(bool enabled) { m_bIsRenderingEnabled= enabled; }
	inline bool getIsRenderingEnabled() const { return m_bIsRenderingEnabled; }

	void setRenderTarget(IMkFrameBufferPtr target);
	IMkFrameBufferPtr getRenderTarget() const;

	void bindInput();
	void unbindInput();

	virtual void applyRenderingViewport(IMkState* mkState) override;
	virtual void onRenderingViewportApply(int x, int y, int width, int height) override;
	virtual void onRenderingViewportRevert(int x, int y, int width, int height) override;
	virtual bool getRenderingViewport(glm::i32vec2& outOrigin, glm::i32vec2& outSize) const override;

	void update(float deltaSeconds);

	virtual IMkCameraPtr getCurrentCamera() const override;
	virtual int getCurrentCameraIndex() const override;
	virtual IMkCameraPtr addCamera() override;
	virtual int getCameraCount() const override;
	virtual IMkCameraPtr getCameraByIndex(int cameraIndex) override;
	virtual bool removeCameraByIndex(int cameraIndex) override;
	virtual void setCurrentCamera(int cameraIndex) override;
	virtual void setCurrentCamera(IMkCameraPtr camera) override;
	bool getIsMouseInViewport() const { return m_isMouseInViewport; }

	MikanCameraPtr getCurrentMikanCamera() const;
	MikanCameraPtr addMikanCamera();
	MikanCameraPtr getMikanCameraByIndex(int cameraIndex);

	// Modifier keys (left and right tracked separately so releasing one side while the
	// other is still held reports the correct state)
	bool getIsCtrlPressed() const { return m_isLeftCtrlPressed || m_isRightCtrlPressed; }
	bool getIsAltPressed() const { return m_isLeftAltPressed || m_isRightAltPressed; }
	bool getIsShiftPressed() const { return m_isLeftShiftPressed || m_isRightShiftPressed; }

	// Convert the cursor position to viewport relative pixels, reading it in the
	// same space as the viewport's rect
	bool getCursorViewportPixelPos(glm::vec2& outViewportLocation) const;

	MulticastDelegate<void()> OnMouseEntered;
	MulticastDelegate<void()> OnMouseExited;
	MulticastDelegate<void(const glm::vec3& rayOrigin, const glm::vec3& rayDir)> OnMouseRayChanged;
	MulticastDelegate<void(const glm::vec3& rayOrigin, const glm::vec3& rayDir, int button)> OnMouseRayButtonDown;
	MulticastDelegate<void(const glm::vec3& rayOrigin, const glm::vec3& rayDir, int button)> OnMouseRayButtonUp;

protected:
	void onMouseMotion(int deltaX, int deltaY);
	void onMouseButtonPressed(int button);
	void onMouseButtonReleased(int button);
	void onMouseWheel(int scrollAmount);

	void onLeftButtonPressed() { m_isLeftPressed= true; }
	void onLeftButtonReleased() { m_isLeftPressed= false; }
	void onRightButtonPressed() { m_isRightPressed= true; }
	void onRightButtonReleased() { m_isRightPressed= false; }

	void onForwardButtonPressed() { m_isForwardPressed= true; }
	void onForwardButtonReleased() { m_isForwardPressed= false; }
	void onBackwardButtonPressed() { m_isBackwardPressed= true; }
	void onBackwardButtonReleased() { m_isBackwardPressed= false; }

	void onUpButtonPressed() { m_isUpPressed= true; }
	void onUpButtonReleased() { m_isUpPressed= false; }
	void onDownButtonPressed() { m_isDownPressed= true; }
	void onDownButtonReleased() { m_isDownPressed= false; }

	void onLeftCtrlPressed() { m_isLeftCtrlPressed= true; }
	void onLeftCtrlReleased() { m_isLeftCtrlPressed= false; }
	void onRightCtrlPressed() { m_isRightCtrlPressed= true; }
	void onRightCtrlReleased() { m_isRightCtrlPressed= false; }
	void onLeftAltPressed() { m_isLeftAltPressed= true; }
	void onLeftAltReleased() { m_isLeftAltPressed= false; }
	void onRightAltPressed() { m_isRightAltPressed= true; }
	void onRightAltReleased() { m_isRightAltPressed= false; }
	void onLeftShiftPressed() { m_isLeftShiftPressed= true; }
	void onLeftShiftReleased() { m_isLeftShiftPressed= false; }
	void onRightShiftPressed() { m_isRightShiftPressed= true; }
	void onRightShiftReleased() { m_isRightShiftPressed= false; }

private:
	// The owning window is the only source of the window size. Caching a copy
	// here would go stale on resize, silently clamping the viewport and skewing
	// the bottom-left flip in applyRenderingViewport.
	glm::i32vec2 getWindowSize() const;

	const IEditorWindow* m_ownerWindow;

	bool m_bIsRenderingEnabled= true;
	bool m_bIsInputBound= false;
	bool m_isCameraRotateButtonPressed= false;
	bool m_isLeftPressed= false;
	bool m_isRightPressed= false;
	bool m_isForwardPressed= false;
	bool m_isBackwardPressed= false;
	bool m_isUpPressed= false;
	bool m_isDownPressed= false;
	bool m_isLeftCtrlPressed= false;
	bool m_isRightCtrlPressed= false;
	bool m_isLeftAltPressed= false;
	bool m_isRightAltPressed= false;
	bool m_isLeftShiftPressed= false;
	bool m_isRightShiftPressed= false;
	bool m_isMouseInViewport= false;

	glm::i32vec2 m_viewportOrigin= glm::i32vec2(0);
	glm::i32vec2 m_viewportSize= glm::i32vec2(0);
	glm::i32vec2 m_renderOrigin= glm::i32vec2(0);
	glm::i32vec2 m_renderSize= glm::i32vec2(0);
	// Viewport rects applied while this viewport is registered for rendering, innermost
	// last. A frame buffer bound mid-render applies its own rect, and popping it has to
	// restore the outer one rather than end the viewport's render.
	std::vector<glm::i32vec4> m_appliedRenderRects;
	glm::vec4 m_backgroundColor;
	// The frame buffer the viewport renders into, or null for the window's back
	// buffer. The origin and size are the rect the mouse rays, the ortho pan, and
	// the input gate measure the cursor against: window pixels for the back buffer,
	// ImGui screen space for a frame buffer a panel presents.
	IMkFrameBufferPtr m_renderTarget;

	std::vector<MikanCameraPtr> m_cameraPool;
	int m_currentCameraIndex= 0;

	const float k_camera_mouse_zoom_scalar= 0.1f;
	// A wheel notch in fly mode covers this many seconds of flight at the camera speed setting
	const float k_camera_mouse_dolly_seconds= 0.25f;
	const float k_camera_mouse_pan_scalar= 0.25f;
	const float k_camera_min_zoom= 0.01f;
};
