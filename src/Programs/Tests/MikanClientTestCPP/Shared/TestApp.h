// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "MikanMathTypes.h"
#include "TestAvatarExercise.h"
#include "TestShadowScene.h"

#if defined(_WIN32)
#include <SDL.h>
#include <SDL_events.h>
#else
#include <SDL2/SDL.h>
#include <SDL2/SDL_events.h>
#endif

#include <memory>
#include <string>

using TestGraphicsContextPtr= std::shared_ptr<class TestGraphicsContext>;
using TestMikanClientPtr= std::shared_ptr<class TestMikanClient>;
using IMikanAPIPtr= std::shared_ptr<class IMikanAPI>;

enum class TestRenderMode : int
{
	Color,
	DepthNormalize,
	PackedDepth,
	Shadow,
};

enum class TestScene : int
{
	// The cube alone, held in front of the camera
	Cube,
	// The cube in the world, casting a shadow on a floor and a wall that are not drawn
	Shadow,
};

class TestApp
{
public:
	TestApp();
	virtual ~TestApp();

	IMikanAPIPtr getMikanAPI() const;
	inline TestRenderMode getRenderMode() const { return m_renderMode; }
	inline TestScene getScene() const { return m_scene; }
	inline TestShadowScene& getShadowScene() { return m_shadowScene; }
	// Null unless `-avatar` was given
	inline TestAvatarExercise* getAvatarExercise() { return m_avatarExercise.get(); }
	inline const MikanVector3f& getCubeOffset() const { return m_cubeOffset; }
	inline float getTimeSeconds() const { return m_timeSeconds; }
	inline const std::string& getServerPort() const { return m_serverPort; }

	int exec(int argc, char** argv);
	inline void requestShutdown() { m_bShutdownRequested= true; }

protected:
	bool startup(int argc, char** argv);
	void shutdown();
	void onSDLEvent(SDL_Event& e);

	void update(float deltaSeconds);
	void render();
	void dumpCameraFrame();

private:
	// `-dump <png>`: write the last rendered camera's color target once, a few seconds in, so a
	// headless drive can check what the client actually rendered rather than what a compositor shows
	std::string m_dumpPath;
	bool m_bDumpPending= false;
	static constexpr float k_dumpDelaySeconds= 5.0f;

	// `-port <port>`: the port to reach Mikan on, empty for the SDK's default
	std::string m_serverPort;

	TestGraphicsContextPtr m_graphicsContext;
	TestMikanClientPtr m_mikanClient;

	TestRenderMode m_renderMode= TestRenderMode::Color;
	// `-scene <cube|shadow>`: what the client draws
	TestScene m_scene= TestScene::Cube;
	TestShadowScene m_shadowScene;
	// `-avatar`: write synthetic avatar poses into the takes the editor records. A flag beside the
	// scene rather than a scene of its own, since it draws nothing and runs with either scene.
	std::unique_ptr<TestAvatarExercise> m_avatarExercise;
	// The cube's offset in meters: from the camera in the cube scene, where it starts far off so its
	// depth can be swept by hand, and from the rig's origin in the shadow scene
	MikanVector3f m_cubeOffset= {0.f, 0.f, 10.f};

	// Flag requesting that we exit the update loop
	bool m_bShutdownRequested= false;

	// Current time
	float m_timeSeconds= 0.f;
	uint32_t m_lastFrameTimestamp= 0;
};