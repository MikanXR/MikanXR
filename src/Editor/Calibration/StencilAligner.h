// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include "ComponentFwd.h"
#include "StencilPoseSolver.h"

#include <vector>

#include "glm/ext/matrix_float4x4.hpp"
#include "glm/ext/vector_float2.hpp"
#include "glm/ext/vector_float3.hpp"

/// Holds what the user marked while aligning a model stencil to one held video frame:
/// pixel and vertex pairs, and lines traced along the model's edges. The stencil itself
/// is not moved, so leaving without applying the result changes nothing.
class StencilAligner
{
public:
	// What the current pose came from
	enum class ePoseSource : int
	{
		INVALID= -1,

		original,
		points,
		outline,

		COUNT
	};

	StencilAligner(CameraComponentPtr cameraComponent, class VideoFrameDistortionView* distortionView,
				   ModelStencilComponentPtr modelStencil);

	/// Discards everything marked, and takes the camera's lens and pose for the frame being
	/// held. False when the camera has no lens calibration or no pose, or the model no triangles.
	bool beginCapture();

	// -- Points ----
	void samplePixel(const glm::vec2& pixel);
	/// Completes the pair the last sampled pixel began. The vertex is in the stencil's local space.
	void sampleVertex(const glm::vec3& localVertex);
	void removePair(int pairIndex);
	inline int getPairCount() const { return (int)m_pairs.size(); }
	int getMinPairCount() const;

	// -- Upright ----
	/// Keep the stencil's tilt, and solve its position and its turn about the world's up only
	void setUpright(bool bUpright);
	inline bool getUpright() const { return m_bUpright; }

	// -- Outline ----
	void addOutlinePoint(const glm::vec2& pixel);
	void finishOutlineLine() { m_bOutlineLineOpen= false; }
	void undoOutlinePoint();
	void clearOutline();
	/// True once a line has two points
	bool hasOutline() const;
	bool refineWithOutline();

	// -- Result ----
	/// The last solve, of the kind getLastSolve names
	inline const StencilPoseResult& getResult() const { return m_result; }
	inline ePoseSource getLastSolve() const { return m_lastSolve; }
	inline ePoseSource getPoseSource() const { return m_poseSource; }
	/// The stencil's world transform at the current pose, with its scale
	glm::mat4 getStencilTransform() const;

	// -- Rendering ----
	void renderPictureMarks() const;
	void renderModelMarks() const;

private:
	bool buildModelMesh(TriangleMesh& outMesh) const;
	void solvePoints();
	void setPose(const glm::dmat4& pose, ePoseSource source);

	CameraComponentPtr m_cameraComponent;
	class VideoFrameDistortionView* m_distortionView= nullptr;
	ModelStencilComponentPtr m_modelStencil;

	StencilPoseSolver m_solver;
	int m_pictureWidth= 0;
	int m_pictureHeight= 0;

	// The stencil's own transform when the capture began, as a rigid pose and a scale. The
	// solver works on the scaled model, and the scale goes back on at the end.
	glm::dmat4 m_originalPose= glm::dmat4(1.0);
	glm::dvec3 m_scale= glm::dvec3(1.0);

	glm::vec2 m_pendingPixel= glm::vec2(0.f);
	bool m_bHasPendingPixel= false;
	std::vector<StencilPointPair> m_pairs;
	std::vector<StencilOutline> m_outlines;
	// The next outline point continues the last line
	bool m_bOutlineLineOpen= false;
	bool m_bUpright= true;

	glm::dmat4 m_pose= glm::dmat4(1.0);
	ePoseSource m_poseSource= ePoseSource::original;
	StencilPoseResult m_result;
	ePoseSource m_lastSolve= ePoseSource::original;
	// The model's edges at the current pose, kept until the pose changes
	std::vector<StencilEdgeSegment> m_visibleEdges;
};
