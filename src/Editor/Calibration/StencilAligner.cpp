// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#include "StencilAligner.h"
#include "CalibrationRenderHelpers.h"
#include "CameraComponent.h"
#include "CameraMath.h"
#include "Colors.h"
#include "IMkShader.h"
#include "IMkStaticMeshInstance.h"
#include "IMkTriangulatedMesh.h"
#include "IMkVertexDefinition.h"
#include "Logger.h"
#include "MikanLineRenderer.h"
#include "MikanRenderModelResource.h"
#include "MikanTextRenderer.h"
#include "MkMaterial.h"
#include "MkMaterialInstance.h"
#include "ModelStencilComponent.h"
#include "TextStyle.h"
#include "VideoFrameDistortionView.h"
#include "VideoSourceComponent.h"

#include "glm/ext/matrix_transform.hpp"
#include "glm/geometric.hpp"

#include <algorithm>
#include <cmath>

StencilAligner::StencilAligner(CameraComponentPtr cameraComponent, VideoFrameDistortionView* distortionView,
							   ModelStencilComponentPtr modelStencil)
	: m_cameraComponent(cameraComponent)
	, m_distortionView(distortionView)
	, m_modelStencil(modelStencil)
{
}

bool StencilAligner::beginCapture()
{
	m_pairs.clear();
	m_outlines.clear();
	m_visibleEdges.clear();
	m_bHasPendingPixel= false;
	m_bOutlineLineOpen= false;
	m_result= StencilPoseResult();
	m_lastSolve= ePoseSource::original;

	MikanVideoSourceIntrinsics cameraIntrinsics;
	m_distortionView->getVideoSourceComponent()->getCameraIntrinsics(cameraIntrinsics);
	glm::mat4 cameraPose(1.f);
	if (cameraIntrinsics.intrinsics_type != MikanIntrinsicsType::MONO_CAMERA_INTRINSICS
		|| !m_cameraComponent->getWorldSpaceAperturePose(cameraPose))
	{
		return false;
	}

	const MikanMonoIntrinsics& monoIntrinsics= cameraIntrinsics.getMonoIntrinsics();
	m_pictureWidth= (int)monoIntrinsics.pixel_width;
	m_pictureHeight= (int)monoIntrinsics.pixel_height;

	// The distortion view shows the undistorted picture, so the clicks are in the undistorted camera
	float fx= 0.f;
	float fy= 0.f;
	float cx= 0.f;
	float cy= 0.f;
	float skew= 0.f;
	extractCameraIntrinsicMatrixParameters(monoIntrinsics.undistorted_camera_matrix, fx, fy, cx, cy, skew);
	StencilPoseCamera camera;
	camera.intrinsics= {fx, fy, cx, cy};
	camera.cameraToWorld= glm::dmat4(cameraPose);
	m_solver.setCamera(camera);

	// Split the stencil's transform into a rigid pose and a scale
	m_originalPose= glm::dmat4(m_modelStencil->getWorldTransform());
	for (int axis= 0; axis < 3; ++axis)
	{
		m_scale[axis]= glm::length(glm::dvec3(m_originalPose[axis]));
		if (!(m_scale[axis] > 0.0))
			return false;
		m_originalPose[axis]/= m_scale[axis];
	}

	TriangleMesh mesh;
	if (!buildModelMesh(mesh) || !m_solver.setMesh(mesh))
		return false;

	// Set pieces mostly stand the way their model does, so a stencil that stands upright now
	// starts out keeping its tilt. Any of the model's axes can be its up.
	const double k_uprightDot= std::cos(glm::radians(1.0));
	m_bUpright= false;
	for (int axis= 0; axis < 3; ++axis)
	{
		m_bUpright|= std::abs(m_originalPose[axis].y) > k_uprightDot;
	}

	setPose(m_originalPose, ePoseSource::original);
	return true;
}

bool StencilAligner::buildModelMesh(TriangleMesh& outMesh) const
{
	MikanRenderModelResourcePtr modelResource= m_modelStencil->getRenderModelResource();
	if (!modelResource)
		return false;

	for (int meshIndex= 0; meshIndex < modelResource->getTriangulatedMeshCount(); ++meshIndex)
	{
		IMkTriangulatedMeshPtr triMesh= modelResource->getTriangulatedMesh(meshIndex);
		IMkVertexDefinitionConstPtr vertexDefinition=
			triMesh->getMaterialInstance()->getMaterial()->getProgram()->getVertexDefinition();
		const IMkVertexAttribute* positionAttribute=
			vertexDefinition->getFirstAttributeBySemantic(eVertexSemantic::position);
		if (positionAttribute == nullptr || triMesh->getIndexPerElementCount() != 3)
		{
			MIKAN_LOG_WARNING("StencilAligner::buildModelMesh") << "Skipping a mesh with no triangles or positions";
			continue;
		}

		const uint32_t baseVertex= (uint32_t)outMesh.vertices.size();
		const uint8_t* positionData= triMesh->getVertexData() + positionAttribute->getOffset();
		for (uint32_t i= 0; i < triMesh->getVertexCount(); ++i)
		{
			const glm::vec3& position= *(const glm::vec3*)(positionData + i * vertexDefinition->getVertexSize());
			outMesh.vertices.push_back(position * glm::vec3(m_scale));
		}

		const uint8_t* indexData= triMesh->getIndexData();
		const bool bShortIndices= triMesh->getIndexSize() == sizeof(uint16_t);
		for (size_t i= 0; i < triMesh->getElementCount() * 3; ++i)
		{
			const uint32_t index=
				bShortIndices ? (uint32_t)((const uint16_t*)indexData)[i] : ((const uint32_t*)indexData)[i];
			outMesh.indices.push_back(baseVertex + index);
		}
	}

	return outMesh.getTriangleCount() > 0;
}

// -- Points ----
void StencilAligner::samplePixel(const glm::vec2& pixel)
{
	m_pendingPixel= pixel;
	m_bHasPendingPixel= true;
}

void StencilAligner::sampleVertex(const glm::vec3& localVertex)
{
	if (!m_bHasPendingPixel)
		return;

	StencilPointPair pair;
	pair.pixel= glm::dvec2(m_pendingPixel);
	pair.modelPoint= glm::dvec3(localVertex) * m_scale;
	m_pairs.push_back(pair);
	m_bHasPendingPixel= false;

	solvePoints();
}

void StencilAligner::removePair(int pairIndex)
{
	if (pairIndex < 0 || pairIndex >= getPairCount())
		return;

	m_pairs.erase(m_pairs.begin() + pairIndex);
	solvePoints();
}

int StencilAligner::getMinPairCount() const
{
	return m_bUpright ? StencilPoseSolver::k_minUprightPairs : StencilPoseSolver::k_minFreePairs;
}

void StencilAligner::solvePoints()
{
	// The original pose carries the tilt that upright keeps, which an earlier free solve may have lost
	m_result= m_solver.solvePoints(m_pairs, m_originalPose, m_bUpright);
	m_lastSolve= ePoseSource::points;

	const bool bSolved= m_result.status == eStencilPoseStatus::solved;
	setPose(bSolved ? m_result.modelToWorld : m_originalPose, bSolved ? ePoseSource::points : ePoseSource::original);
}

// -- Upright ----
void StencilAligner::setUpright(bool bUpright)
{
	if (bUpright != m_bUpright)
	{
		m_bUpright= bUpright;
		solvePoints();
	}
}

// -- Outline ----
void StencilAligner::addOutlinePoint(const glm::vec2& pixel)
{
	if (!m_bOutlineLineOpen)
	{
		m_outlines.emplace_back();
		m_bOutlineLineOpen= true;
	}
	m_outlines.back().push_back(glm::dvec2(pixel));
}

void StencilAligner::undoOutlinePoint()
{
	if (m_outlines.empty())
		return;

	m_outlines.back().pop_back();
	if (m_outlines.back().empty())
	{
		m_outlines.pop_back();
	}
	m_bOutlineLineOpen= !m_outlines.empty();
}

void StencilAligner::clearOutline()
{
	m_outlines.clear();
	m_bOutlineLineOpen= false;
}

bool StencilAligner::hasOutline() const
{
	return std::any_of(m_outlines.begin(), m_outlines.end(),
					   [](const StencilOutline& outline) { return outline.size() >= 2; });
}

bool StencilAligner::refineWithOutline()
{
	m_result= m_solver.refineOutline(m_outlines, m_pairs, m_pose, m_bUpright);
	m_lastSolve= ePoseSource::outline;
	if (m_result.status != eStencilPoseStatus::solved)
		return false;

	setPose(m_result.modelToWorld, ePoseSource::outline);
	return true;
}

// -- Result ----
void StencilAligner::setPose(const glm::dmat4& pose, ePoseSource source)
{
	m_pose= pose;
	m_poseSource= source;
	m_visibleEdges= m_solver.computeVisibleEdges(pose);
}

glm::mat4 StencilAligner::getStencilTransform() const { return glm::mat4(glm::scale(m_pose, m_scale)); }

// -- Rendering ----
void StencilAligner::renderPictureMarks() const
{
	IMkGraphicsContext* graphicsContext= m_cameraComponent->getGraphicsContext();
	const float width= (float)m_pictureWidth;
	const float height= (float)m_pictureHeight;

	// The model's edges, dimmer while the stencil is still where it was
	const glm::vec3 edgeColor= m_poseSource == ePoseSource::original ? Colors::DarkGray : Colors::Green;
	for (const StencilEdgeSegment& segment : m_visibleEdges)
	{
		drawSegment2d(graphicsContext, width, height, glm::vec3(segment.start, 0.5), glm::vec3(segment.end, 0.5),
					  edgeColor, edgeColor);
	}

	for (const StencilOutline& outline : m_outlines)
	{
		for (size_t i= 0; i < outline.size(); ++i)
		{
			const glm::vec3 point(outline[i], 0.5);
			if (i > 0)
			{
				drawSegment2d(graphicsContext, width, height, glm::vec3(outline[i - 1], 0.5), point, Colors::Magenta,
							  Colors::Magenta);
			}
			drawPointList2d(graphicsContext, width, height, &point, 1, Colors::Magenta, 4.f);
		}
	}

	TextStyle style= getDefaultTextStyle();
	style.horizontalAlignment= eHorizontalTextAlignment::Middle;
	style.verticalAlignment= eVerticalTextAlignment::Bottom;
	for (int i= 0; i < getPairCount(); ++i)
	{
		const glm::vec3 point(m_pairs[i].pixel, 0.5);
		drawPointList2d(graphicsContext, width, height, &point, 1, Colors::Yellow, 6.f);
		drawTextAtCameraPosition(graphicsContext, style, width, height, point, L"%d", i + 1);
	}
	if (m_bHasPendingPixel)
	{
		const glm::vec3 point(m_pendingPixel, 0.5f);
		drawPointList2d(graphicsContext, width, height, &point, 1, Colors::Orange, 6.f);
	}
}

void StencilAligner::renderModelMarks() const
{
	IMkGraphicsContext* graphicsContext= m_cameraComponent->getGraphicsContext();
	const glm::mat4 scaledModelToWorld(m_originalPose);

	TextStyle style= getDefaultTextStyle();
	style.horizontalAlignment= eHorizontalTextAlignment::Middle;
	style.verticalAlignment= eVerticalTextAlignment::Bottom;
	for (int i= 0; i < getPairCount(); ++i)
	{
		const glm::vec3 modelPoint(m_pairs[i].modelPoint);
		drawPoint(graphicsContext, scaledModelToWorld, modelPoint, Colors::Yellow, 6.f);
		drawTextAtWorldPosition(graphicsContext, style, glm::vec3(scaledModelToWorld * glm::vec4(modelPoint, 1.f)),
								L"%d", i + 1);
	}
}
