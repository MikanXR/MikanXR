// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "WorldGridRenderer.h"
#include "IMkGraphicsContext.h"
#include "IMkShaderCache.h"
#include "IMkState.h"
#include "IMkTriangulatedMesh.h"
#include "MikanCamera.h"
#include "MkMaterial.h"
#include "MkMaterialInstance.h"
#include "MkScopedState.h"
#include "MkStateModifiers.h"
#include "MkStateStack.h"

#include "glm/ext/matrix_float4x4.hpp"
#include "glm/ext/vector_float4.hpp"
#include "glm/geometric.hpp"

#include <algorithm>
#include <cmath>

namespace
{
const glm::vec3 k_gridLineColor(0.5f, 0.5f, 0.5f);
const glm::vec3 k_xAxisColor(0.72f, 0.22f, 0.28f);
const glm::vec3 k_yAxisColor(0.42f, 0.62f, 0.16f);
const glm::vec3 k_zAxisColor(0.22f, 0.45f, 0.78f);

// The quad's half size, in multiples of the eye's height over the plane (perspective) or of the
// view's half height (orthographic), and the range in meters it is held to. The shader fades the
// grid out before the quad's edge.
const float k_halfSizePerViewScale= 60.f;
const float k_minHalfSize= 100.f;
const float k_maxHalfSize= 4000.f;

// How closely an orthographic view has to follow a world axis to count as a side view
const float k_sideViewMinAlignment= 0.9999f;
} // namespace

WorldGridPlane WorldGridPlane::choose(const glm::vec3& viewForward, bool bOrthographic)
{
	WorldGridPlane plane;
	plane.uColor= k_xAxisColor;
	plane.vColor= k_zAxisColor;

	if (bOrthographic && std::fabs(viewForward.z) > k_sideViewMinAlignment)
	{
		plane.vAxis= glm::vec3(0.f, 1.f, 0.f);
		plane.vColor= k_yAxisColor;
		plane.bBackdrop= true;
	}
	else if (bOrthographic && std::fabs(viewForward.x) > k_sideViewMinAlignment)
	{
		plane.uAxis= glm::vec3(0.f, 0.f, 1.f);
		plane.uColor= k_zAxisColor;
		plane.vAxis= glm::vec3(0.f, 1.f, 0.f);
		plane.vColor= k_yAxisColor;
		plane.bBackdrop= true;
	}

	return plane;
}

WorldGridRenderer::WorldGridRenderer(IMkGraphicsContext* graphicsContext)
	: m_graphicsContext(graphicsContext)
{
}

bool WorldGridRenderer::ensureResources()
{
	if (m_quad)
		return true;

	MkMaterialConstPtr material= m_graphicsContext->getShaderCache()->getMaterialByName(INTERNAL_MATERIAL_P_WORLD_GRID);
	if (!material)
		return false;

	// The unit quad in plane coordinates, which the vertex shader scales and centers
	const glm::vec3 vertices[4]= {{-1.f, -1.f, 0.f}, {1.f, -1.f, 0.f}, {1.f, 1.f, 0.f}, {-1.f, 1.f, 0.f}};
	const uint32_t indices[6]= {0, 1, 2, 0, 2, 3};
	IMkTriangulatedMeshPtr quad=
		createMkTriangulatedMesh(m_graphicsContext, "worldGrid", reinterpret_cast<const uint8_t*>(vertices),
								 sizeof(glm::vec3), 4, reinterpret_cast<const uint8_t*>(indices), sizeof(uint32_t), 2,
								 false); // data uploaded to GPU in createResources(), no need for mesh to own CPU copy
	if (!quad || !quad->setMaterial(material) || !quad->createResources())
		return false;

	m_quad= quad;
	return true;
}

void WorldGridRenderer::render(MikanCameraConstPtr camera, const WorldGridStyle& style)
{
	if (!camera || !ensureResources())
		return;

	const glm::vec3 forward= camera->getCameraForwardFromViewMatrix();
	const bool bOrthographic= camera->isOrthographic();
	const WorldGridPlane plane= WorldGridPlane::choose(forward, bOrthographic);
	const glm::vec3 normal= glm::cross(plane.uAxis, plane.vAxis);

	// Center the quad under the eye, or where an orthographic view's center line meets the plane
	glm::vec3 center= camera->getCameraPositionFromViewMatrix();
	float viewScale= std::fabs(glm::dot(center, normal));
	if (bOrthographic)
	{
		const float facing= glm::dot(forward, normal);
		center= camera->getOrthoTargetPosition();
		if (std::fabs(facing) > 0.01f)
			center-= forward * (glm::dot(center, normal) / facing);
		viewScale= camera->getOrthoExtent() * std::max(1.f, camera->getAspectRatio());
	}
	const float halfSize= std::clamp(viewScale * k_halfSizePerViewScale, k_minHalfSize, k_maxHalfSize);

	// The plane's frame as a matrix from plane coordinates in meters to the world
	const glm::mat4 planeToWorld(glm::vec4(plane.uAxis, 0.f), glm::vec4(plane.vAxis, 0.f), glm::vec4(normal, 0.f),
								 glm::vec4(0.f, 0.f, 0.f, 1.f));
	const glm::vec2 planeCenter(glm::dot(center, plane.uAxis), glm::dot(center, plane.vAxis));

	MkScopedState scope= m_graphicsContext->getMkStateStack().createScopedState("WorldGrid");
	IMkState* state= scope.getStackState();
	state->enableFlag(eMkStateFlagType::depthTest);
	state->disableFlag(eMkStateFlagType::cullFace);
	state->enableFlag(eMkStateFlagType::blend);
	mkStateSetBlendEquation(state, eMkBlendEquation::ADD);
	mkStateSetBlendFunc(state, eMkBlendFunction::SRC_ALPHA, eMkBlendFunction::ONE_MINUS_SRC_ALPHA);
	mkStateSetDepthMask(state, false);

	MkMaterialInstancePtr material= m_quad->getMaterialInstance();
	const float axisAlpha= style.bDrawAxes ? 1.f : 0.f;
	material->setMat4BySemantic(eUniformSemantic::modelViewProjectionMatrix,
								camera->getViewProjectionMatrix() * planeToWorld);
	material->setVec4ByUniformName("quadPlacement", glm::vec4(planeCenter, halfSize, plane.bBackdrop ? 1.f : 0.f));
	// The eye in plane coordinates, with w zero for an orthographic view, which has no horizon
	material->setVec4ByUniformName(
		"eyePosition",
		glm::vec4(glm::vec3(glm::inverse(planeToWorld) * glm::vec4(camera->getCameraPositionFromViewMatrix(), 1.f)),
				  bOrthographic ? 0.f : 1.f));
	material->setFloatBySemantic(eUniformSemantic::floatConstant0, style.cellSize);
	material->setVec4BySemantic(eUniformSemantic::diffuseColorRGBA, glm::vec4(k_gridLineColor, 1.f));
	material->setVec4ByUniformName("uAxisColor", glm::vec4(plane.uColor, axisAlpha));
	material->setVec4ByUniformName("vAxisColor", glm::vec4(plane.vColor, axisAlpha));

	if (auto materialBinding= material->getMaterial()->bindMaterial())
	{
		if (auto materialInstanceBinding= material->bindMaterialInstance(materialBinding))
		{
			m_quad->drawElements();
		}
	}
}
