// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "IMkFrameBuffer.h"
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

#define SHADOW_MATERIAL_NAME "MikanClientTest_PT_Shadow"
#define SHADOW_SCENE_COLOR_MATERIAL_NAME "MikanClientTest_PT_ShadowSceneColor"

// Passes the full screen quad's texture coordinates on. A texture coordinate v of 0 is the
// first row of a GL target, the bottom of the picture.
static const char* k_quadVertexShader= R""""(
	#version 330 core
	layout (location = 0) in vec2 aPos;
	layout (location = 1) in vec2 aTexCoords;

	out vec2 TexCoords;

	void main()
	{
		TexCoords = aTexCoords;
		gl_Position = vec4(aPos.x, aPos.y, 0.0, 1.0);
	}
	)"""";

static const char* k_shadowFragmentShader= R""""(
	#version 330 core
	out vec4 FragColor;

	in vec2 TexCoords;

	uniform mat4 worldToBox;
	uniform vec4 boxHalfExtents;
	uniform vec4 cameraPosition;
	uniform vec4 rayTopLeft;
	uniform vec4 rayAcross;
	uniform vec4 rayDown;
	uniform vec4 floorPoint;
	uniform vec4 floorNormal;
	uniform vec4 wallPoint;
	uniform vec4 wallNormal;
	uniform vec4 lightDirection;

	// segShadow and boxSoftShadow are from "Analytic fake soft shadow for boxes" by Inigo Quilez.
	//
	// The MIT License
	// Copyright (c) 2018 Inigo Quilez
	// Permission is hereby granted, free of charge, to any person obtaining a copy of this software
	// and associated documentation files (the "Software"), to deal in the Software without
	// restriction, including without limitation the rights to use, copy, modify, merge, publish,
	// distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the
	// Software is furnished to do so, subject to the following conditions: The above copyright
	// notice and this permission notice shall be included in all copies or substantial portions of
	// the Software. THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
	// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A
	// PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE
	// LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
	// OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
	// DEALINGS IN THE SOFTWARE.
	float dot2(vec3 v) { return dot(v, v); }

	float segShadow(vec3 ro, vec3 rd, vec3 pa, float sh)
	{
		float dm= dot(rd.yz, rd.yz);
		float k1= (ro.x - pa.x) * dm;
		float k2= (ro.x + pa.x) * dm;
		vec2 k5= (ro.yz + pa.yz) * dm;
		float k3= dot(ro.yz + pa.yz, rd.yz);
		vec2 k4= (pa.yz + pa.yz) * rd.yz;
		vec2 k6= (pa.yz + pa.yz) * dm;

		for (int i= 0; i < 4; i++)
		{
			vec2 s= vec2(i & 1, i >> 1);
			float t= dot(s, k4) - k3;

			if (t > 0.0)
				sh= min(sh, dot2(vec3(clamp(-rd.x * t, k1, k2), k5 - k6 * s) + rd * t) / (t * t));
		}

		return sh;
	}

	// The light that reaches ro from the direction rd past a box of half extents rad, 0 for none
	// and 1 for all of it. txx takes world space to the box's space, and sk sharpens the edge.
	float boxSoftShadow(vec3 ro, vec3 rd, mat4 txx, vec3 rad, float sk)
	{
		vec3 rdd= (txx * vec4(rd, 0.0)).xyz;
		vec3 roo= (txx * vec4(ro, 1.0)).xyz;

		vec3 m= 1.0 / rdd;
		vec3 n= m * roo;
		vec3 k= abs(m) * rad;
		vec3 t1= -n - k;
		vec3 t2= -n + k;

		float tN= max(max(t1.x, t1.y), t1.z);
		float tF= min(min(t2.x, t2.y), t2.z);
		if (tN < tF && tF > 0.0)
			return 0.0;

		float sh= 1.0;
		sh= segShadow(roo.xyz, rdd.xyz, rad.xyz, sh);
		sh= segShadow(roo.yzx, rdd.yzx, rad.yzx, sh);
		sh= segShadow(roo.zxy, rdd.zxy, rad.zxy, sh);
		sh= clamp(sk * sqrt(sh), 0.0, 1.0);
		return sh * sh * (3.0 - 2.0 * sh);
	}

	// The distance along the ray to the front of a plane, negative when the ray does not reach it
	float planeHit(vec3 ro, vec3 rd, vec3 planePoint, vec3 planeNormal)
	{
		float facing= dot(rd, planeNormal);
		if (facing > -0.00001)
			return -1.0;

		return dot(planePoint - ro, planeNormal) / facing;
	}

	// The share of the light each pixel of the picture keeps: white, but for where the pixel's view
	// ray lands on the floor or the wall inside the box's shadow
	void main()
	{
		// The picture's (u, v) has its top left at (0, 0). The target's first row, where the
		// texture coordinate v is 0, is the bottom of the picture, as it is in the color target.
		vec2 uv= vec2(TexCoords.x, 1.0 - TexCoords.y);

		vec3 ro= cameraPosition.xyz;
		vec3 rd= normalize(rayTopLeft.xyz + uv.x * rayAcross.xyz + uv.y * rayDown.xyz);

		float floorDistance= planeHit(ro, rd, floorPoint.xyz, floorNormal.xyz);
		float wallDistance= planeHit(ro, rd, wallPoint.xyz, wallNormal.xyz);

		// The nearer of the two is the one the camera sees
		float hitDistance= floorDistance;
		vec3 hitNormal= floorNormal.xyz;
		if (wallDistance > 0.0 && (floorDistance <= 0.0 || wallDistance < floorDistance))
		{
			hitDistance= wallDistance;
			hitNormal= wallNormal.xyz;
		}

		float light= 1.0;
		if (hitDistance > 0.0)
		{
			vec3 hitPoint= ro + rd * hitDistance;
			float lit= boxSoftShadow(hitPoint + 0.01 * hitNormal, lightDirection.xyz, worldToBox,
									 boxHalfExtents.xyz, 4.0);

			light= mix(lightDirection.w, 1.0, lit);
		}

		FragColor= vec4(light, light, light, 1.0);
	}
	)"""";

// The color target over the shadow target, which is white but for the shadow. The color target
// has no alpha, so the cube covers the pixels where it wrote depth.
static const char* k_shadowSceneColorFragmentShader= R""""(
	#version 330 core
	out vec4 FragColor;

	in vec2 TexCoords;

	uniform sampler2D colorTexture;
	uniform sampler2D shadowTexture;
	uniform sampler2D depthTexture;

	void main()
	{
		vec3 color= texture(colorTexture, TexCoords).rgb;
		vec3 backdrop= texture(shadowTexture, TexCoords).rgb;
		float coverage= texture(depthTexture, TexCoords).r < 1.0 ? 1.0 : 0.0;

		FragColor= vec4(mix(backdrop, color, coverage), 1.0);
	}
	)"""";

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

	// Create the fullscreen quad meshes the shadow scene draws with
	if (!initializeShadowMaterials())
	{
		MIKAN_LOG_ERROR("startup") << "Failed to initialize shadow materials";
		return false;
	}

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

bool TestGraphicsContext_GL::initializeShadowMaterials()
{
	IMkShaderCache* shaderCache= m_mkWindow->getShaderCache();

	IMkShaderCodePtr shadowCode= createIMkShaderCode(SHADOW_MATERIAL_NAME, k_quadVertexShader, k_shadowFragmentShader);
	shadowCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec2, eVertexSemantic::position);
	shadowCode->addVertexAttribute("aTexCoords", eVertexDataType::datatype_vec2, eVertexSemantic::texCoord);
	shadowCode->addUniform("worldToBox", eUniformSemantic::transformMatrix);
	shadowCode->addUniform("boxHalfExtents", eUniformSemantic::float4Param);
	shadowCode->addUniform("cameraPosition", eUniformSemantic::float4Param);
	shadowCode->addUniform("rayTopLeft", eUniformSemantic::float4Param);
	shadowCode->addUniform("rayAcross", eUniformSemantic::float4Param);
	shadowCode->addUniform("rayDown", eUniformSemantic::float4Param);
	shadowCode->addUniform("floorPoint", eUniformSemantic::float4Param);
	shadowCode->addUniform("floorNormal", eUniformSemantic::float4Param);
	shadowCode->addUniform("wallPoint", eUniformSemantic::float4Param);
	shadowCode->addUniform("wallNormal", eUniformSemantic::float4Param);
	shadowCode->addUniform("lightDirection", eUniformSemantic::float4Param);

	MkMaterialConstPtr shadowMaterial= shaderCache->registerMaterial(shadowCode);
	if (!shadowMaterial)
	{
		MIKAN_LOG_ERROR("initializeShadowMaterials")
			<< "Failed to compile the shadow shader: " << shaderCache->getLastCompileLog();
		return false;
	}
	m_shadowQuadMesh= createFullscreenQuadMesh(m_mkWindow.get(), shadowMaterial, false);

	IMkShaderCodePtr shadowSceneColorCode=
		createIMkShaderCode(SHADOW_SCENE_COLOR_MATERIAL_NAME, k_quadVertexShader, k_shadowSceneColorFragmentShader);
	shadowSceneColorCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec2, eVertexSemantic::position);
	shadowSceneColorCode->addVertexAttribute("aTexCoords", eVertexDataType::datatype_vec2, eVertexSemantic::texCoord);
	shadowSceneColorCode->addUniform("colorTexture", eUniformSemantic::rgbTexture);
	shadowSceneColorCode->addUniform("shadowTexture", eUniformSemantic::textureParam);
	shadowSceneColorCode->addUniform("depthTexture", eUniformSemantic::depthTexture);

	MkMaterialConstPtr shadowSceneColorMaterial= shaderCache->registerMaterial(shadowSceneColorCode);
	if (!shadowSceneColorMaterial)
	{
		MIKAN_LOG_ERROR("initializeShadowMaterials")
			<< "Failed to compile the shadow scene color shader: " << shaderCache->getLastCompileLog();
		return false;
	}
	m_shadowSceneColorQuadMesh= createFullscreenQuadMesh(m_mkWindow.get(), shadowSceneColorMaterial, false);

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
			if (m_ownerApp->getScene() == TestScene::Shadow)
			{
				renderShadowSceneColorTexture(glRenderTarget.get());
			}
			else
			{
				renderColorTexture(glRenderTarget.get());
			}
			break;

		case TestRenderMode::DepthNormalize:
			renderNormalizedDepthTexture(glRenderTarget.get());
			break;

		case TestRenderMode::PackedDepth:
			renderPackedDepthTexture(glRenderTarget.get(), getOwnerApp()->getMikanAPI());
			break;

		case TestRenderMode::Shadow:
			// The shadow target is drawn in the shadow scene only
			if (m_ownerApp->getScene() == TestScene::Shadow)
			{
				renderTexture(glRenderTarget->getShadowTexture());
			}
			break;
		}
	}

	// Draw the window contents to the screen
	getTestMkWindow()->present();
}

bool TestGraphicsContext_GL::renderToCameraTarget(TestCameraRenderTarget* cameraRenderTarget)
{
	auto* glRenderTarget= static_cast<TestCameraRenderTarget_GL*>(cameraRenderTarget);

	const float time= m_ownerApp->getTimeSeconds();
	const MikanVector3f& cubeOffset= m_ownerApp->getCubeOffset();

	const bool bIsShadowScene= m_ownerApp->getScene() == TestScene::Shadow;

	glm::mat4 cubeXform= glm::mat4(1.0f);
	if (bIsShadowScene)
	{
		// The cube stays where the shadow scene was placed
		cubeXform= m_ownerApp->getShadowScene().getCubeTransform(cubeOffset, time);
	}
	else
	{
		// Compute cube position
		const glm::vec3 cubePosition=
			glRenderTarget->getCameraPosition() + glRenderTarget->getCameraForward() * cubeOffset.z
			+ glRenderTarget->getCameraUp() * cubeOffset.y + glRenderTarget->getCameraRight() * cubeOffset.x;

		// Build cube transformation matrix
		cubeXform= glm::translate(glm::mat4(1.0f), cubePosition)
				   * glm::rotate(glm::mat4(1.0f), time * 0.7f, glm::vec3(0.0f, 0.0f, 1.0f))
				   * glm::rotate(glm::mat4(1.0f), time * 2.0f, glm::vec3(0.0f, 1.0f, 0.0f))
				   * glm::rotate(glm::mat4(1.0f), time, glm::vec3(1.0f, 0.0f, 0.0f))
				   * glm::scale(glm::mat4(1.0f), glm::vec3(0.1f));
	}

	// Render the cube using the camera render target's view projection matrix
	renderCube(glRenderTarget->getViewProjectionMatrix(), cubeXform);

	if (bIsShadowScene)
	{
		renderShadow(glRenderTarget);
	}

	// Remember the last rendered camera ID
	// We will render this camera in renderMainTarget
	m_lastRenderedCameraId= cameraRenderTarget->getCameraId();

	return true;
}

void TestGraphicsContext_GL::renderTexture(IMkTextureConstPtr texture) const
{
	if (texture)
	{
		MkMaterialInstancePtr materialInstance= m_viewportQuadMesh->getMaterialInstance();
		MkMaterialConstPtr material= materialInstance->getMaterial();

		if (auto materialBinding= material->bindMaterial())
		{
			// Bind the texture
			materialInstance->setTextureBySemantic(eUniformSemantic::rgbTexture, texture);

			// Draw the texture
			if (auto materialInstanceBinding= materialInstance->bindMaterialInstance(materialBinding))
			{
				MkScopedState scopedState= m_mkWindow->getMkStateStack().createScopedState("MainTargetComponentRender");
				scopedState.getStackState()->disableFlag(eMkStateFlagType::depthTest);

				m_viewportQuadMesh->drawElements();
			}
		}
	}
}

void TestGraphicsContext_GL::renderColorTexture(TestCameraRenderTarget_GL* glRenderTarget) const
{
	renderTexture(glRenderTarget->getColorTexture());
}

void TestGraphicsContext_GL::renderShadowSceneColorTexture(TestCameraRenderTarget_GL* glRenderTarget) const
{
	IMkTextureConstPtr colorTexture= glRenderTarget->getColorTexture();
	IMkTextureConstPtr shadowTexture= glRenderTarget->getShadowTexture();
	IMkTextureConstPtr depthTexture= glRenderTarget->getDepthTexture();
	if (colorTexture && shadowTexture && depthTexture)
	{
		MkMaterialInstancePtr materialInstance= m_shadowSceneColorQuadMesh->getMaterialInstance();
		MkMaterialConstPtr material= materialInstance->getMaterial();

		if (auto materialBinding= material->bindMaterial())
		{
			materialInstance->setTextureByUniformName("colorTexture", colorTexture);
			materialInstance->setTextureByUniformName("shadowTexture", shadowTexture);
			materialInstance->setTextureByUniformName("depthTexture", depthTexture);

			// Draw the color target over the shadow
			if (auto materialInstanceBinding= materialInstance->bindMaterialInstance(materialBinding))
			{
				MkScopedState scopedState=
					m_mkWindow->getMkStateStack().createScopedState("MainTargetShadowSceneRender");
				scopedState.getStackState()->disableFlag(eMkStateFlagType::depthTest);

				m_shadowSceneColorQuadMesh->drawElements();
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

void TestGraphicsContext_GL::renderCube(const glm::mat4& viewProj, const glm::mat4& cubeXform) const
{
	// Render the cube, a unit cube of half extent 1 that cubeXform places and scales
	MkMaterialInstancePtr materialInstance= m_boxMesh->getMaterialInstance();
	MkMaterialConstPtr material= materialInstance->getMaterial();

	if (auto materialBinding= material->bindMaterial())
	{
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

void TestGraphicsContext_GL::renderShadow(TestCameraRenderTarget_GL* glRenderTarget) const
{
	IMkFrameBufferPtr shadowFrameBuffer= glRenderTarget->getShadowFrameBuffer();
	if (!shadowFrameBuffer || !shadowFrameBuffer->isValid())
		return;

	const TestShadowConstants& shadowConstants= glRenderTarget->getShadowConstants();

	MkMaterialInstancePtr materialInstance= m_shadowQuadMesh->getMaterialInstance();
	MkMaterialConstPtr material= materialInstance->getMaterial();

	materialInstance->setMat4ByUniformName("worldToBox", shadowConstants.worldToBox);
	materialInstance->setVec4ByUniformName("boxHalfExtents", shadowConstants.boxHalfExtents);
	materialInstance->setVec4ByUniformName("cameraPosition", shadowConstants.cameraPosition);
	materialInstance->setVec4ByUniformName("rayTopLeft", shadowConstants.rayTopLeft);
	materialInstance->setVec4ByUniformName("rayAcross", shadowConstants.rayAcross);
	materialInstance->setVec4ByUniformName("rayDown", shadowConstants.rayDown);
	materialInstance->setVec4ByUniformName("floorPoint", shadowConstants.floorPoint);
	materialInstance->setVec4ByUniformName("floorNormal", shadowConstants.floorNormal);
	materialInstance->setVec4ByUniformName("wallPoint", shadowConstants.wallPoint);
	materialInstance->setVec4ByUniformName("wallNormal", shadowConstants.wallNormal);
	materialInstance->setVec4ByUniformName("lightDirection", shadowConstants.lightDirection);

	// The shadow target is bound in a state of its own, and its unbind puts the camera target,
	// which the caller unbinds, back in place
	MkScopedState scopedState= m_mkWindow->getMkStateStack().createScopedState("ShadowRender");
	IMkState* mkState= scopedState.getStackState();
	shadowFrameBuffer->bindObject(mkState);
	mkState->disableFlag(eMkStateFlagType::depthTest);

	// The quad covers the whole shadow target
	if (auto materialBinding= material->bindMaterial())
	{
		if (auto materialInstanceBinding= materialInstance->bindMaterialInstance(materialBinding))
		{
			m_shadowQuadMesh->drawElements();
		}
	}

	shadowFrameBuffer->unbindObject();
}

void TestGraphicsContext_GL::dispose()
{
	m_depthPackExternalTexture= nullptr;

	if (m_shadowQuadMesh)
	{
		m_shadowQuadMesh->deleteResources();
		m_shadowQuadMesh= nullptr;
	}

	if (m_shadowSceneColorQuadMesh)
	{
		m_shadowSceneColorQuadMesh->deleteResources();
		m_shadowSceneColorQuadMesh= nullptr;
	}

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