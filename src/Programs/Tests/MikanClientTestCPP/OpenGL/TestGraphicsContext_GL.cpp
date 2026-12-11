#include "IMkTexture.h"
#include "IMkShader.h"
#include "IMkShaderCode.h"
#include "IMkShaderCache.h"
#include "IMkTextureCache.h"
#include "IMkTriangulatedMesh.h"
#include "IMkGraphicsContext.h"
#include "IMkState.h"
#include "MkStateStack.h"
#include "MkStateModifiers.h"
#include "MkMaterialInstance.h"
#include "TestApp.h"
#include "TestGraphicsContext_GL.h"
#include "TestCameraRenderTarget_GL.h"
#include "Logger.h"

#include "MkGL.h"

#if defined(__linux__)
#include "TestEglWindowContext.h"
#endif

#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/matrix_transform.hpp>

#if defined(_WIN32)
#include <SDL.h>
#include <SDL_events.h>
#include <SDL_syswm.h>
#if defined(IMGUI_IMPL_OPENGL_ES2)
#include <SDL_opengles2.h>
#include <SDL_opengles2_gl2.h>
#else
#include <SDL_opengl.h>
#include <SDL_opengl_glext.h>
#endif
#else
#include <SDL2/SDL.h>
#include <SDL2/SDL_events.h>
#endif

#include <memory>

// -- Internal graphics context adapter -----
class TestMkWindow : public IMkGraphicsContext
{
public:
	TestMkWindow(int windowWidth, int windowHeight, bool bUseGlx)
		: m_sdlWindow(nullptr)
		, m_glContext(nullptr)
		, m_windowWidth(windowWidth)
		, m_windowHeight(windowHeight)
		, m_bUseGlx(bUseGlx)
	{
	}

	virtual ~TestMkWindow() {}

	void* getOpenGLContext() const { return m_glContext; }

	SDL_Window* getSDLWindow() const { return m_sdlWindow; }

	// The viewport covers the window's framebuffer, which on a high DPI display has more
	// pixels than the window has points
	void updatePixelSize() { SDL_GetWindowSizeInPixels(m_sdlWindow, &m_windowWidth, &m_windowHeight); }

	// -- IMkGraphicsContext --
	virtual eGraphicsAPI getGraphicsAPI() const override { return eGraphicsAPI::OpenGL; }

	virtual void onNativeContextCreated(void* nativeContext) override { m_glContext= nativeContext; }
	virtual void* getNativeGraphicsContext() const override { return m_glContext; }

	virtual float getPixelScale() const override { return 1.f; }
	virtual void onWindowSizeChanged(int width, int height, float pixelScale) override
	{
		m_windowWidth= width;
		m_windowHeight= height;
	}

	virtual IMkViewportPtr getRenderingViewport() const override { return m_renderingViewport; }
	virtual void setRenderingViewport(IMkViewportPtr viewport) override { m_renderingViewport= viewport; }

	virtual bool renderBegin() override { return true; }
	virtual bool renderEnd() override { return true; }

	static void* resolveSdlSymbol(const char* symbolName) { return SDL_GL_GetProcAddress(symbolName); }

	bool createSdlContext()
	{
		const char* glsl_version= nullptr;
		// Decide GL+GLSL versions
#if defined(__APPLE__)
		// GL 3.2 Core + GLSL 150
		glsl_version= "#version 150";
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG); // Always required on Mac
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 2);
#else
		// GL 3.0 + GLSL 130
		glsl_version= "#version 130";
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif

		SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
		SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
		SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);

		SDL_WindowFlags window_flags=
			(SDL_WindowFlags)(SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
		m_sdlWindow= SDL_CreateWindow("Mikan Client Test", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
									  m_windowWidth, m_windowHeight, window_flags);
		if (m_sdlWindow == nullptr)
		{
			MIKAN_LOG_ERROR("startup") << "Unable to initialize window: " << SDL_GetError();
			return false;
		}

		m_glContext= SDL_GL_CreateContext(m_sdlWindow);
		if (m_glContext != NULL)
		{
			SDL_GL_MakeCurrent(m_sdlWindow, m_glContext);
			SDL_GL_SetSwapInterval(1); // Enable vsync
		}
		else
		{
			MIKAN_LOG_ERROR("startup") << "Unable to initialize window: " << SDL_GetError();
			return false;
		}

		return true;
	}

#if defined(__linux__)
	// Makes the window with SDL and the context with EGL on the window's X11 handle
	bool createEglContext()
	{
		m_sdlWindow=
			SDL_CreateWindow("Mikan Client Test", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, m_windowWidth,
							 m_windowHeight, (SDL_WindowFlags)(SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI));
		std::string error;
		if (m_sdlWindow == nullptr || !m_eglContext.create(m_sdlWindow, error))
		{
			MIKAN_LOG_ERROR("startup") << "Unable to make an EGL context on the window: "
									   << (m_sdlWindow != nullptr ? error : SDL_GetError());
			return false;
		}

		m_glContext= m_eglContext.getContext();
		m_bUseEgl= true;
		return true;
	}
#endif

	virtual bool startup() override
	{
		m_mkStateStack= std::make_shared<MkStateStack>(this);
		m_shaderCache= createMkShaderCache(this);
		m_textureCache= createMkTextureCache(this);

#if defined(__linux__)
		// A context SDL makes on X11 is a GLX one, which has no route to a DMA-BUF, so the
		// context is made through EGL on SDL's window unless the GLX path is asked for
		if (!(m_bUseGlx ? createSdlContext() : createEglContext()))
			return false;
#else
		if (!createSdlContext())
			return false;
#endif

		updatePixelSize();

		{
			// The EGL context exists on Linux alone, so only there is its resolver a choice
#if defined(__linux__)
			const MkGlSymbolResolver resolveSymbol= m_bUseEgl ? TestEglWindowContext::resolveSymbol : resolveSdlSymbol;
#else
			const MkGlSymbolResolver resolveSymbol= resolveSdlSymbol;
#endif
			std::string loadError;
			if (!mkLoadGL(resolveSymbol, loadError))
			{
				MIKAN_LOG_ERROR("startup") << "Unable to load OpenGL: " << loadError;
				return false;
			}
		}

		if (!m_shaderCache->startup())
		{
			MIKAN_LOG_ERROR("startup") << "Failed to initialize shader cache!";
			return false;
		}

		if (!m_textureCache->startup())
		{
			MIKAN_LOG_ERROR("startup") << "Failed to initialize texture cache!";
			return false;
		}

		// Set default state flags at the base of the stack
		{
			IMkState* mkState= m_mkStateStack->pushState("Root Scope");
			assert(mkState->getStackDepth() == 0);

			// Enable for debugging state changes
			// m_mkStateStack->setDebugPrintEnabled(true);

			mkState->enableFlag(eMkStateFlagType::texture2d)
				->enableFlag(eMkStateFlagType::depthTest)
				->enableFlag(eMkStateFlagType::cullFace);

			// Enable front face culling while drawing the scene
			mkStateSetFrontFace(mkState, eMkFrontFaceMode::CCW);

			static const glm::vec4 k_clear_color= glm::vec4(0.45f, 0.45f, 0.5f, 1.f);
			mkStateSetClearColor(mkState, k_clear_color);
		}

		return true;
	}

	// Present rendered frame (called externally by the test main loop)
	void present()
	{
#if defined(__linux__)
		if (m_bUseEgl)
		{
			m_eglContext.swapBuffers();
			return;
		}
#endif
		SDL_GL_SwapWindow(m_sdlWindow);
	}

	virtual void shutdown() override
	{
		// Unwind any remaining states to ensure proper cleanup of GL resources owned by states (e.g. depth state
		// buffers)
		m_mkStateStack= nullptr;

		m_textureCache->shutdown();
		m_shaderCache->shutdown();

#if defined(__linux__)
		if (m_bUseEgl)
		{
			m_eglContext.destroy();
			m_glContext= nullptr;
		}
#endif

		if (m_glContext != nullptr)
		{
			SDL_GL_DeleteContext(m_glContext);
			m_glContext= nullptr;
		}

		if (m_sdlWindow != nullptr)
		{
			SDL_DestroyWindow(m_sdlWindow);
			m_sdlWindow= nullptr;
		}
	}

	virtual float getWidth() const override { return (float)m_windowWidth; }
	virtual float getHeight() const override { return (float)m_windowHeight; }
	virtual MkStateStack& getMkStateStack() override { return *m_mkStateStack.get(); }
	virtual class IMkLineRenderer* getLineRenderer() override { return nullptr; }
	virtual class IMkTextRenderer* getTextRenderer() override { return nullptr; }
	virtual IMkShaderCache* getShaderCache() override { return m_shaderCache.get(); }
	virtual IMkTextureCache* getTextureCache() override { return m_textureCache.get(); }

private:
	MkStateStackSharedPtr m_mkStateStack;
	IMkShaderCachePtr m_shaderCache;
	IMkTextureCachePtr m_textureCache;
	IMkViewportPtr m_renderingViewport;

	SDL_Window* m_sdlWindow;
	void* m_glContext;
	int m_windowWidth;
	int m_windowHeight;

	// Whether the context came from EGL in place of SDL
	bool m_bUseGlx= false;
	bool m_bUseEgl= false;
#if defined(__linux__)
	TestEglWindowContext m_eglContext;
#endif
};

// -- TestGraphicsContext_GL Implementation -----
TestGraphicsContext_GL::TestGraphicsContext_GL(TestApp* ownerApp)
	: TestGraphicsContext(ownerApp)
{
}

MkStateStack& TestGraphicsContext_GL::getMkStateStack() { return m_mkWindow->getMkStateStack(); }

void* TestGraphicsContext_GL::getGraphicsDeviceInterface() const { return getTestMkWindow()->getOpenGLContext(); }

SDL_Window* TestGraphicsContext_GL::getSDLWindow() const
{
	if (m_mkWindow)
	{
		return getTestMkWindow()->getSDLWindow();
	}

	return nullptr;
}

TestCameraRenderTargetPtr TestGraphicsContext_GL::allocateCameraRenderTarget(int cameraId)
{
	return std::make_shared<TestCameraRenderTarget_GL>(shared_from_this(), cameraId);
}

bool TestGraphicsContext_GL::create(int windowWidth, int windowHeight)
{
	// Initialize the internal MkWindow
	m_mkWindow= std::make_shared<TestMkWindow>(windowWidth, windowHeight, m_bUseGlx);
	if (!m_mkWindow->startup())
	{
		MIKAN_LOG_ERROR("startup") << "Failed to initialize TestMkWindow";
		return false;
	}

	// Create a cube mesh for drawing the cube stencils in the camera render targets
	if (!initializeCubeGeometry())
	{
		MIKAN_LOG_ERROR("startup") << "Failed to initialize cube geometry";
		return false;
	}

	// Create a fullscreen quad mesh for rendering camera targets to the main framebuffer
	m_viewportQuadMesh= createFullscreenQuadMesh(m_mkWindow.get(), false);

	// Create a fullscreen quad mesh for rendering normalized depth using the depth normalize material
	auto depthNormalizeMaterial= m_mkWindow->getShaderCache()->getMaterialByName(INTERNAL_MATERIAL_PT_NORMALIZE_DEPTH);
	assert(depthNormalizeMaterial);
	m_depthNormalizeQuadMesh= createFullscreenQuadMesh(m_mkWindow.get(), depthNormalizeMaterial, false);

	// Create an external texture for rendering packed depth data from camera render targets
	m_depthPackExternalTexture= CreateMkExternalTexture();

	return true;
}

class TestMkWindow* TestGraphicsContext_GL::getTestMkWindow() const
{
	return std::static_pointer_cast<TestMkWindow>(m_mkWindow).get();
}

bool TestGraphicsContext_GL::initializeCubeGeometry()
{
	auto stencilMaterial= m_mkWindow->getShaderCache()->getMaterialByName(INTERNAL_MATERIAL_PC_UNLIT_COLOR);
	assert(stencilMaterial);

	struct BoxVertex
	{
		glm::vec3 inPosition;
		glm::vec4 inColor;
	};
	size_t vertexSize= sizeof(BoxVertex);

	// Create triangulated box mesh to draw the box stencils
	{
		static BoxVertex x_vertices[]= {
			// positions                     colors
			{glm::vec3(-1.0f, -1.0f, -1.0f), glm::vec4(1.0f, 0.0f, 0.0f, 1.0f)}, // Front
			{glm::vec3(-1.0f, 1.0f, -1.0f), glm::vec4(1.0f, 0.0f, 0.0f, 1.0f)},
			{glm::vec3(1.0f, 1.0f, -1.0f), glm::vec4(1.0f, 0.0f, 0.0f, 1.0f)},
			{glm::vec3(-1.0f, -1.0f, -1.0f), glm::vec4(1.0f, 0.0f, 0.0f, 1.0f)},
			{glm::vec3(1.0f, 1.0f, -1.0f), glm::vec4(1.0f, 0.0f, 0.0f, 1.0f)},
			{glm::vec3(1.0f, -1.0f, -1.0f), glm::vec4(1.0f, 0.0f, 0.0f, 1.0f)},

			{glm::vec3(-1.0f, -1.0f, 1.0f), glm::vec4(0.0f, 1.0f, 0.0f, 1.0f)}, // Back
			{glm::vec3(1.0f, 1.0f, 1.0f), glm::vec4(0.0f, 1.0f, 0.0f, 1.0f)},
			{glm::vec3(-1.0f, 1.0f, 1.0f), glm::vec4(0.0f, 1.0f, 0.0f, 1.0f)},
			{glm::vec3(-1.0f, -1.0f, 1.0f), glm::vec4(0.0f, 1.0f, 0.0f, 1.0f)},
			{glm::vec3(1.0f, -1.0f, 1.0f), glm::vec4(0.0f, 1.0f, 0.0f, 1.0f)},
			{glm::vec3(1.0f, 1.0f, 1.0f), glm::vec4(0.0f, 1.0f, 0.0f, 1.0f)},

			{glm::vec3(-1.0f, 1.0f, -1.0f), glm::vec4(0.0f, 0.0f, 1.0f, 1.0f)}, // Top
			{glm::vec3(-1.0f, 1.0f, 1.0f), glm::vec4(0.0f, 0.0f, 1.0f, 1.0f)},
			{glm::vec3(1.0f, 1.0f, 1.0f), glm::vec4(0.0f, 0.0f, 1.0f, 1.0f)},
			{glm::vec3(-1.0f, 1.0f, -1.0f), glm::vec4(0.0f, 0.0f, 1.0f, 1.0f)},
			{glm::vec3(1.0f, 1.0f, 1.0f), glm::vec4(0.0f, 0.0f, 1.0f, 1.0f)},
			{glm::vec3(1.0f, 1.0f, -1.0f), glm::vec4(0.0f, 0.0f, 1.0f, 1.0f)},

			{glm::vec3(-1.0f, -1.0f, -1.0f), glm::vec4(1.0f, 1.0f, 0.0f, 1.0f)}, // Bottom
			{glm::vec3(1.0f, -1.0f, 1.0f), glm::vec4(1.0f, 1.0f, 0.0f, 1.0f)},
			{glm::vec3(-1.0f, -1.0f, 1.0f), glm::vec4(1.0f, 1.0f, 0.0f, 1.0f)},
			{glm::vec3(-1.0f, -1.0f, -1.0f), glm::vec4(1.0f, 1.0f, 0.0f, 1.0f)},
			{glm::vec3(1.0f, -1.0f, -1.0f), glm::vec4(1.0f, 1.0f, 0.0f, 1.0f)},
			{glm::vec3(1.0f, -1.0f, 1.0f), glm::vec4(1.0f, 1.0f, 0.0f, 1.0f)},

			{glm::vec3(-1.0f, -1.0f, -1.0f), glm::vec4(1.0f, 0.0f, 1.0f, 1.0f)}, // Left
			{glm::vec3(-1.0f, -1.0f, 1.0f), glm::vec4(1.0f, 0.0f, 1.0f, 1.0f)},
			{glm::vec3(-1.0f, 1.0f, 1.0f), glm::vec4(1.0f, 0.0f, 1.0f, 1.0f)},
			{glm::vec3(-1.0f, -1.0f, -1.0f), glm::vec4(1.0f, 0.0f, 1.0f, 1.0f)},
			{glm::vec3(-1.0f, 1.0f, 1.0f), glm::vec4(1.0f, 0.0f, 1.0f, 1.0f)},
			{glm::vec3(-1.0f, 1.0f, -1.0f), glm::vec4(1.0f, 0.0f, 1.0f, 1.0f)},

			{glm::vec3(1.0f, -1.0f, -1.0f), glm::vec4(0.0f, 1.0f, 1.0f, 1.0f)}, // Right
			{glm::vec3(1.0f, 1.0f, 1.0f), glm::vec4(0.0f, 1.0f, 1.0f, 1.0f)},
			{glm::vec3(1.0f, -1.0f, 1.0f), glm::vec4(0.0f, 1.0f, 1.0f, 1.0f)},
			{glm::vec3(1.0f, -1.0f, -1.0f), glm::vec4(0.0f, 1.0f, 1.0f, 1.0f)},
			{glm::vec3(1.0f, 1.0f, -1.0f), glm::vec4(0.0f, 1.0f, 1.0f, 1.0f)},
			{glm::vec3(1.0f, 1.0f, 1.0f), glm::vec4(0.0f, 1.0f, 1.0f, 1.0f)},
		};

		static uint16_t x_indices[]= {
			0,  1,  2,  3,  4,  5,  // Front
			6,  7,  8,  9,  10, 11, // Back
			12, 13, 14, 15, 16, 17, // Top
			18, 19, 20, 21, 22, 23, // Bottom
			24, 25, 26, 27, 28, 29, // Left
			30, 31, 32, 33, 34, 35  // Right
		};

		m_boxMesh= createMkTriangulatedMesh(m_mkWindow.get(), "box_mesh", (const uint8_t*)x_vertices, vertexSize,
											6 * 6, // 6 faces * 6 vertices per face
											(const uint8_t*)x_indices,
											sizeof(uint16_t), // 2 bytes per index
											12,               // 12 tris in a cube (6 faces * 2 tris/face)
											false);           // mesh doesn't own box vertex data
		if (!m_boxMesh->setMaterial(stencilMaterial) || !m_boxMesh->createResources())
		{
			MIKAN_LOG_ERROR("initializeCubeGeometry") << "Failed to create box mesh";
			return false;
		}
	}

	return true;
}

void TestGraphicsContext_GL::recreateMainRenderTarget()
{
	// SDL automatically resizes the OpenGL default framebuffer (framebuffer 0)
	// We just need to update the viewport to match the new window size
	getTestMkWindow()->updatePixelSize();
}

void TestGraphicsContext_GL::renderMainTarget() const
{
	// Create a scoped state for rendering to the main target
	TestMkWindow* mkWindow= getTestMkWindow();
	MkScopedState scopedState= mkWindow->getMkStateStack().createScopedState("Render Main Target");
	IMkState* mkState= scopedState.getStackState();

	// Set the viewport to match the window dimensions
	mkStateSetViewport(mkState, 0, 0, mkWindow->getWidth(), mkWindow->getHeight());

	// Clear the depth buffer before drawing the scene
	mkStateClearBuffer(mkState, eMkClearFlags::color | eMkClearFlags::depth);

	TestCameraRenderTargetPtr renderTarget= getCameraRenderTarget(m_lastRenderedCameraId);

	if (renderTarget)
	{
		const TestRenderMode renderMode= m_ownerApp->getRenderMode();
		auto glRenderTarget= std::static_pointer_cast<TestCameraRenderTarget_GL>(renderTarget);

		switch (renderMode)
		{
		case TestRenderMode::Color:
			renderColorTexture(glRenderTarget.get());
			break;

		case TestRenderMode::DepthNormalize:
			renderNormalizedDepthTexture(glRenderTarget.get());
			break;

		case TestRenderMode::PackedDepth:
			renderPackedDepthTexture(glRenderTarget.get(), getOwnerApp()->getMikanAPI());
			break;
		}
	}

	// Draw the window contents to the screen
	getTestMkWindow()->present();
}

bool TestGraphicsContext_GL::renderToCameraTarget(TestCameraRenderTarget* cameraRenderTarget)
{
	auto* glRenderTarget= static_cast<TestCameraRenderTarget_GL*>(cameraRenderTarget);

	const glm::mat4 vpMatrix= glRenderTarget->getViewProjectionMatrix();
	const glm::vec3 cameraPosition= glRenderTarget->getCameraPosition();
	const glm::vec3 cameraForward= glRenderTarget->getCameraForward();
	const glm::vec3 cameraUp= glRenderTarget->getCameraUp();
	const glm::vec3 cameraRight= glRenderTarget->getCameraRight();

	// Render the cube using the camera render target's view projection matrix
	renderCube(vpMatrix, cameraPosition, cameraForward, cameraUp, cameraRight);

	// Remember the last rendered camera ID
	// We will render this camera in renderMainTarget
	m_lastRenderedCameraId= cameraRenderTarget->getCameraId();

	return true;
}

void TestGraphicsContext_GL::renderColorTexture(TestCameraRenderTarget_GL* glRenderTarget) const
{
	IMkTextureConstPtr colorTexture= glRenderTarget->getColorTexture();
	if (colorTexture)
	{
		MkMaterialInstancePtr materialInstance= m_viewportQuadMesh->getMaterialInstance();
		MkMaterialConstPtr material= materialInstance->getMaterial();

		if (auto materialBinding= material->bindMaterial())
		{
			// Bind the color texture
			materialInstance->setTextureBySemantic(eUniformSemantic::rgbTexture, colorTexture);

			// Draw the color texture
			if (auto materialInstanceBinding= materialInstance->bindMaterialInstance(materialBinding))
			{
				MkScopedState scopedState= m_mkWindow->getMkStateStack().createScopedState("MainTargetComponentRender");
				scopedState.getStackState()->disableFlag(eMkStateFlagType::depthTest);

				m_viewportQuadMesh->drawElements();
			}
		}
	}
}

void TestGraphicsContext_GL::renderNormalizedDepthTexture(TestCameraRenderTarget_GL* glRenderTarget) const
{
	IMkTextureConstPtr depthTexture= glRenderTarget->getDepthTexture();
	if (depthTexture)
	{
		MkMaterialInstancePtr materialInstance= m_depthNormalizeQuadMesh->getMaterialInstance();
		MkMaterialConstPtr material= materialInstance->getMaterial();

		if (auto materialBinding= material->bindMaterial())
		{
			// Bind the depth texture
			materialInstance->setTextureBySemantic(eUniformSemantic::depthTexture, depthTexture);

			// Set zNear and zFar uniforms
			materialInstance->setFloatBySemantic(eUniformSemantic::zNear, glRenderTarget->getZNear());
			materialInstance->setFloatBySemantic(eUniformSemantic::zFar, glRenderTarget->getZFar());

			// Draw the normalized depth visualization
			if (auto materialInstanceBinding= materialInstance->bindMaterialInstance(materialBinding))
			{
				MkScopedState scopedState= m_mkWindow->getMkStateStack().createScopedState("MainTargetDepthRender");
				scopedState.getStackState()->disableFlag(eMkStateFlagType::depthTest);

				m_depthNormalizeQuadMesh->drawElements();
			}
		}
	}
}

void TestGraphicsContext_GL::renderPackedDepthTexture(TestCameraRenderTarget_GL* glRenderTarget,
													  IMikanAPIPtr mikanApi) const
{
	MikanCameraID cameraId= glRenderTarget->getCameraId();

	void* packedDepthTextureHandle= nullptr;
	if (mikanApi->getCameraPackDepthTextureResourcePtr(cameraId, &packedDepthTextureHandle) == MikanAPIResult::Success)
	{
		m_depthPackExternalTexture->setExternalPlatformTexture(packedDepthTextureHandle);

		if (m_depthPackExternalTexture->getIsValid())
		{
			MkMaterialInstancePtr materialInstance= m_viewportQuadMesh->getMaterialInstance();
			MkMaterialConstPtr material= materialInstance->getMaterial();

			if (auto materialBinding= material->bindMaterial())
			{
				// Bind the color texture
				materialInstance->setTextureBySemantic(eUniformSemantic::rgbTexture, m_depthPackExternalTexture);

				// Draw the color texture
				if (auto materialInstanceBinding= materialInstance->bindMaterialInstance(materialBinding))
				{
					MkScopedState scopedState=
						m_mkWindow->getMkStateStack().createScopedState("MainTargetComponentRender");
					scopedState.getStackState()->disableFlag(eMkStateFlagType::depthTest);

					m_viewportQuadMesh->drawElements();
				}
			}
		}
	}
}

void TestGraphicsContext_GL::renderCube(const glm::mat4& viewProj, const glm::vec3& cameraPosition,
										const glm::vec3& cameraForward, const glm::vec3& cameraUp,
										const glm::vec3& cameraRight) const
{
	const float time= m_ownerApp->getTimeSeconds();
	const MikanVector3f& cubeOffset= m_ownerApp->getCubeOffset();

	// Render the cube
	MkMaterialInstancePtr materialInstance= m_boxMesh->getMaterialInstance();
	MkMaterialConstPtr material= materialInstance->getMaterial();

	if (auto materialBinding= material->bindMaterial())
	{
		// Compute cube position
		glm::vec3 cubePosition=
			cameraPosition + cameraForward * cubeOffset.z + cameraUp * cubeOffset.y + cameraRight * cubeOffset.x;

		// Build cube transformation matrix
		glm::mat4 cubeXform= glm::translate(glm::mat4(1.0f), cubePosition)
							 * glm::rotate(glm::mat4(1.0f), time * 0.7f, glm::vec3(0.0f, 0.0f, 1.0f))
							 * glm::rotate(glm::mat4(1.0f), time * 2.0f, glm::vec3(0.0f, 1.0f, 0.0f))
							 * glm::rotate(glm::mat4(1.0f), time, glm::vec3(1.0f, 0.0f, 0.0f))
							 * glm::scale(glm::mat4(1.0f), glm::vec3(0.1f));

		materialInstance->setMat4BySemantic(eUniformSemantic::modelViewProjectionMatrix, viewProj * cubeXform);

		// Draw the cube
		if (auto materialInstanceBinding= materialInstance->bindMaterialInstance(materialBinding))
		{
			MkScopedState scopedState= m_mkWindow->getMkStateStack().createScopedState("CubeRender");
			scopedState.getStackState()->enableFlag(eMkStateFlagType::depthTest);

			m_boxMesh->drawElements();
		}
	}
}

void TestGraphicsContext_GL::dispose()
{
	m_depthPackExternalTexture= nullptr;

	if (m_boxMesh)
	{
		m_boxMesh->deleteResources();
		m_boxMesh= nullptr;
	}

	if (m_viewportQuadMesh)
	{
		m_viewportQuadMesh->deleteResources();
		m_viewportQuadMesh= nullptr;
	}

	if (m_depthNormalizeQuadMesh)
	{
		m_depthNormalizeQuadMesh->deleteResources();
		m_depthNormalizeQuadMesh= nullptr;
	}

	if (m_mkWindow)
	{
		m_mkWindow->shutdown();
		m_mkWindow= nullptr;
	}
}