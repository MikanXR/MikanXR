// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "TestApp.h"
#if defined(_WIN32)
#include "TestGraphicsContext_DX.h"
#endif
#include "TestGraphicsContext_GL.h"
#if defined(__APPLE__)
#include "TestGraphicsContext_Metal.h"
#else
#include "TestGraphicsContext_VK.h"
#endif
#include "TestCameraRenderTarget.h"
#include "TestFrameDump.h"
#include "TestMikanClient.h"
#if defined(_WIN32)
#include "TestSpoutProbe.h"
#endif
#include "MikanAPI.h"
#include "SharedTextureUtility.h"
#include "Logger.h"

#if defined(_WIN32)
#include <SDL.h>
#include <SDL_events.h>
#include <SDL_syswm.h>
#else
#include <SDL2/SDL.h>
#include <SDL2/SDL_events.h>
#endif

#include <cstdlib>

static const int k_window_pixel_width= 1280;
static const int k_window_pixel_height= 720;
static const char* k_window_title= "MikanTestApp";

TestApp::TestApp()
	: m_graphicsContext()
	, m_mikanClient()
{
}

TestApp::~TestApp() { shutdown(); }

int TestApp::exec(int argc, char** argv)
{
	int result= 0;

	if (startup(argc, argv))
	{
		SDL_Event e;

		while (!m_bShutdownRequested)
		{
			SDL_Window* sdlWindow= m_graphicsContext->getSDLWindow();

			// Update the frame rate
			const uint32_t now= SDL_GetTicks();
			const float deltaSeconds= fminf((float)(now - m_lastFrameTimestamp) / 1000.f, 0.1f);
			m_lastFrameTimestamp= now;

			// Update the current time
			m_timeSeconds+= deltaSeconds;

			if (SDL_PollEvent(&e))
			{
				onSDLEvent(e);
			}

			// If the window is minimized, skip updating and rendering to avoid unnecessary CPU/GPU usage
			if (SDL_GetWindowFlags(sdlWindow) & SDL_WINDOW_MINIMIZED)
			{
				SDL_Delay(10);
				continue;
			}

			update(deltaSeconds);
			render();
		}
	}
	else
	{
		MIKAN_LOG_ERROR("exec") << "Failed to initialize application!";
		result= -1;
	}

	shutdown();

	return result;
}

bool TestApp::startup(int argc, char** argv)
{
	// Setup SDL
	if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER | SDL_INIT_GAMECONTROLLER) != 0)
	{
		MIKAN_LOG_ERROR("startup") << "Failed to initialize SDL: " << SDL_GetError();
		return false;
	}

	// Create the graphics context based on command line arguments (if provided). The first argument
	// names the graphics API, OpenGL when absent:
	//   -gl     OpenGL, on every platform
	//   -dx     Direct3D 11, on Windows
	//   -vk     Vulkan, on Windows and Linux
	//   -glx    OpenGL through a GLX context, on Linux
	//   -metal  Metal, on macOS
	if (argc > 1)
	{
		std::string graphicsApiArg= argv[1];

		if (graphicsApiArg == "-gl")
		{
			m_graphicsContext= std::make_unique<TestGraphicsContext_GL>(this);
		}
#if defined(_WIN32)
		else if (graphicsApiArg == "-dx")
		{
			m_graphicsContext= std::make_unique<TestGraphicsContext_DX>(this);
		}
#elif defined(__APPLE__)
		else if (graphicsApiArg == "-metal")
		{
			m_graphicsContext= std::make_unique<TestGraphicsContext_Metal>(this);
		}
#else
		else if (graphicsApiArg == "-glx")
		{
			// OpenGL through a context SDL makes, which on X11 is GLX
			auto glContext= std::make_unique<TestGraphicsContext_GL>(this);
			glContext->setUseGlx(true);
			m_graphicsContext= std::move(glContext);
		}
#endif
#if !defined(__APPLE__)
		else if (graphicsApiArg == "-vk")
		{
			m_graphicsContext= std::make_unique<TestGraphicsContext_VK>(this);
		}
#endif
		else
		{
			MIKAN_LOG_WARNING("startup") << "Invalid graphics API argument: " << graphicsApiArg << ". Using defaults.";
		}
	}

	// Optional arguments after the graphics API:
	//   -dump <png path>   write the connected camera's frame and its Spout senders once
	//   -scene <cube|shadow>  the cube alone, or the cube and the shadow it casts on a floor and a wall
	//   -cube <x> <y> <z>  place the cube in meters (x right, y up, z forward), from the camera in the
	//                      cube scene and from where the shadow scene was placed in the shadow scene
	//   -port <port>       reach Mikan on this port of the local machine
	//   -avatar            write two synthetic avatars' poses into every take the editor records
	// The scene is read first, since it decides where the cube starts when no -cube is given
	for (int argIndex= 2; argIndex + 1 < argc; ++argIndex)
	{
		if (std::string(argv[argIndex]) == "-scene" && std::string(argv[argIndex + 1]) == "shadow")
		{
			m_scene= TestScene::Shadow;
			m_cubeOffset= {0.f, 0.f, 0.f};
		}
	}

	for (int argIndex= 2; argIndex < argc; ++argIndex)
	{
		const std::string argument= argv[argIndex];

		if (argument == "-dump" && argIndex + 1 < argc)
		{
			m_dumpPath= argv[argIndex + 1];
			m_bDumpPending= true;
		}
		else if (argument == "-cube" && argIndex + 3 < argc)
		{
			m_cubeOffset.x= (float)std::atof(argv[argIndex + 1]);
			m_cubeOffset.y= (float)std::atof(argv[argIndex + 2]);
			m_cubeOffset.z= (float)std::atof(argv[argIndex + 3]);
		}
		else if (argument == "-port" && argIndex + 1 < argc)
		{
			m_serverPort= argv[argIndex + 1];
		}
		else if (argument == "-avatar")
		{
			m_avatarExercise= std::make_unique<TestAvatarExercise>();
		}
	}

	// Create a default GL graphics context if one was not created based on command line arguments
	if (m_graphicsContext == nullptr)
	{
		m_graphicsContext= std::make_unique<TestGraphicsContext_GL>(this);
	}

	// Attempt to initialize the graphics context
	if (!m_graphicsContext->create(k_window_pixel_width, k_window_pixel_height))
	{
		MIKAN_LOG_ERROR("startup") << "Failed to initialize graphics context";
	}

	// Initialize the Mikan API
	m_mikanClient= std::make_shared<TestMikanClient>(m_graphicsContext.get());
	if (!m_mikanClient->init(k_window_title))
	{
		MIKAN_LOG_ERROR("startup") << "Failed to initialize Mikan client";
		return false;
	}

	return true;
}

void TestApp::shutdown()
{
	if (m_mikanClient)
	{
		m_mikanClient->dispose();
		m_mikanClient.reset();
	}

	if (m_graphicsContext)
	{
		m_graphicsContext->dispose();
		m_graphicsContext.reset();
	}

	SDL_Quit();
}

IMikanAPIPtr TestApp::getMikanAPI() const { return m_mikanClient->getMikanAPI(); }

void TestApp::onSDLEvent(SDL_Event& e)
{
	SDL_Window* sdlWindow= m_graphicsContext->getSDLWindow();

	if (e.type == SDL_QUIT)
	{
		MIKAN_LOG_INFO("exec") << "QUIT message received.";
		requestShutdown();
	}
	else if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE)
	{
		MIKAN_LOG_INFO("exec") << "ESC key press. Closing.";
		requestShutdown();
	}
	else if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_CLOSE
			 && e.window.windowID == SDL_GetWindowID(sdlWindow))
	{
		MIKAN_LOG_INFO("exec") << "Window close message received.";
		requestShutdown();
	}
	else if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_RESIZED
			 && e.window.windowID == SDL_GetWindowID(sdlWindow))
	{
		MIKAN_LOG_INFO("exec") << "Window resize event received.";
		m_graphicsContext->recreateMainRenderTarget();
	}
	else if (e.type == SDL_KEYDOWN || e.type == SDL_KEYUP)
	{
		const bool bIsShiftDown= (SDL_GetModState() & KMOD_SHIFT) != 0;

		if (e.key.keysym.sym == SDLK_1)
		{
			m_renderMode= TestRenderMode::Color;
		}
		else if (e.key.keysym.sym == SDLK_2)
		{
			m_renderMode= TestRenderMode::DepthNormalize;
		}
		else if (e.key.keysym.sym == SDLK_3)
		{
			m_renderMode= TestRenderMode::PackedDepth;
		}
		else if (e.key.keysym.sym == SDLK_4)
		{
			m_renderMode= TestRenderMode::Shadow;
		}
		else if (e.key.keysym.sym == SDLK_r)
		{
			// The shadow scene is placed again, in front of the camera of the next frame
			m_shadowScene.requestPlacement();
		}
		else if (e.key.keysym.sym == SDLK_w)
		{
			m_cubeOffset.z+= bIsShiftDown ? 0.1f : 0.01f;
		}
		else if (e.key.keysym.sym == SDLK_s)
		{
			m_cubeOffset.z-= bIsShiftDown ? 0.1f : 0.01f;
		}
		else if (e.key.keysym.sym == SDLK_a)
		{
			m_cubeOffset.x+= bIsShiftDown ? 0.1f : 0.01f;
		}
		else if (e.key.keysym.sym == SDLK_d)
		{
			m_cubeOffset.x-= bIsShiftDown ? 0.1f : 0.01f;
		}
		else if (e.key.keysym.sym == SDLK_q)
		{
			m_cubeOffset.y+= bIsShiftDown ? 0.1f : 0.01f;
		}
		else if (e.key.keysym.sym == SDLK_e)
		{
			m_cubeOffset.y-= bIsShiftDown ? 0.1f : 0.01f;
		}
	}
}

void TestApp::update(float deltaSeconds) { m_mikanClient->update(deltaSeconds); }

void TestApp::render()
{
	m_graphicsContext->renderMainTarget();

	if (m_bDumpPending && m_timeSeconds >= k_dumpDelaySeconds)
	{
		dumpCameraFrame();
		m_bDumpPending= false;
	}
}

void TestApp::dumpCameraFrame()
{
	const MikanCameraID cameraId= m_graphicsContext->getLastRenderedCameraId();
	TestCameraRenderTargetPtr renderTarget= m_graphicsContext->getCameraRenderTarget(cameraId);
	if (!renderTarget)
	{
		MIKAN_LOG_ERROR("dumpCameraFrame") << "No camera has been rendered yet";
		return;
	}

	std::vector<uint8_t> rgbaPixels;
	int width= 0;
	int height= 0;
	if (!m_graphicsContext->readCameraTargetPixels(renderTarget.get(), rgbaPixels, width, height))
	{
		MIKAN_LOG_ERROR("dumpCameraFrame") << "The graphics context could not read back the camera target";
		return;
	}

	if (writeRgbaPng(m_dumpPath, rgbaPixels, width, height))
	{
		MIKAN_LOG_INFO("dumpCameraFrame")
			<< "Wrote camera " << cameraId << " (" << width << "x" << height << ") to " << m_dumpPath;
	}
	else
	{
		MIKAN_LOG_ERROR("dumpCameraFrame") << "Failed to write " << m_dumpPath;
	}

#if defined(_WIN32)
	// For a camera Mikan knows, also read the shared textures back through Spout so the dump shows
	// what the editor's reader would see, beside what the client rendered
	if (cameraId == INVALID_MIKAN_ID)
		return;

	const struct
	{
		SharedTextureType type;
		const char* suffix;
	} senders[]= {{SharedTextureType::COLOR, ".spout.png"}, {SharedTextureType::DEPTH, ".depth.spout.png"}};

	for (const auto& sender : senders)
	{
		std::string senderName;
		if (!makeSpoutSenderName(k_window_title, cameraId, sender.type, senderName))
			continue;

		std::vector<uint8_t> senderPixels;
		int senderWidth= 0;
		int senderHeight= 0;
		const std::string senderDumpPath= m_dumpPath + sender.suffix;
		if (readSpoutSenderRgba(senderName, senderPixels, senderWidth, senderHeight)
			&& writeRgbaPng(senderDumpPath, senderPixels, senderWidth, senderHeight))
		{
			MIKAN_LOG_INFO("dumpCameraFrame") << "Wrote Spout sender " << senderName << " (" << senderWidth << "x"
											  << senderHeight << ") to " << senderDumpPath;
		}
		else
		{
			MIKAN_LOG_ERROR("dumpCameraFrame") << "Failed to read back Spout sender " << senderName;
		}
	}
#endif // defined(_WIN32)
}
