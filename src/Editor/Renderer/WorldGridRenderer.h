// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "MikanRendererFwd.h"

#include "glm/ext/vector_float2.hpp"
#include "glm/ext/vector_float3.hpp"

class IMkGraphicsContext;

struct WorldGridStyle
{
	// The spacing in meters that the grid levels divide and multiply by ten
	float cellSize= 0.5f;
	// Whether the two world axes lying in the grid's plane are colored
	bool bDrawAxes= true;
};

// The plane a view's grid lies in. Both axes are world axes through the origin.
struct WorldGridPlane
{
	glm::vec3 uAxis= glm::vec3(1.f, 0.f, 0.f);
	glm::vec3 vAxis= glm::vec3(0.f, 0.f, 1.f);
	glm::vec3 uColor= glm::vec3(1.f);
	glm::vec3 vColor= glm::vec3(1.f);
	// A wall grid is a backdrop: everything in the scene draws in front of it
	bool bBackdrop= false;

	// The floor, or the wall an orthographic side view looks straight at, since the floor is
	// edge-on there
	static WorldGridPlane choose(const glm::vec3& viewForward, bool bOrthographic);
};

// Draws the world reference grid as one shaded quad. The line spacing follows the zoom by powers
// of ten, each level fading in as the one above it spreads out.
class WorldGridRenderer
{
public:
	WorldGridRenderer(IMkGraphicsContext* graphicsContext);

	// Draws into the bound frame buffer, whose depth must already hold the scene
	void render(MikanCameraConstPtr camera, const WorldGridStyle& style);

private:
	bool ensureResources();

	IMkGraphicsContext* m_graphicsContext;
	IMkTriangulatedMeshPtr m_quad;
};
