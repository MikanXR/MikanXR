// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "ReconstructionTypes.h"

#include "glm/ext/matrix_double3x3.hpp"
#include "glm/ext/matrix_double4x4.hpp"
#include "glm/ext/vector_double2.hpp"
#include "glm/ext/vector_double3.hpp"

#include <cstdint>
#include <vector>

/// The camera a stencil is aligned against: an undistorted pinhole camera
/// (the principal point counts from the image top-left) and its pose in the world, looking down its own -Z with +Y up.
struct StencilPoseCamera
{
	PinholeIntrinsics intrinsics;
	glm::dmat4 cameraToWorld= glm::dmat4(1.0);
};

/// A pixel in the undistorted picture and the point of the model seen there
struct StencilPointPair
{
	glm::dvec2 pixel= glm::dvec2(0.0);
	glm::dvec3 modelPoint= glm::dvec3(0.0);
};

/// An open line traced along an edge in the picture, in pixels
using StencilOutline= std::vector<glm::dvec2>;

/// A visible piece of a model edge in the picture, in pixels
struct StencilEdgeSegment
{
	glm::dvec2 start= glm::dvec2(0.0);
	glm::dvec2 end= glm::dvec2(0.0);
};

enum class eStencilPoseStatus : int
{
	INVALID= -1,

	solved,
	// Fewer pairs than the solve has to have, or nothing traced
	notEnoughInput,
	// The input leaves some motion of the model free, such as sliding along one straight line
	undetermined,
	// Nothing fits: no pose in front of the camera, or the outline matches no edges of the model
	noFit,

	COUNT
};

struct StencilPoseResult
{
	eStencilPoseStatus status= eStencilPoseStatus::INVALID;
	// Rigid, no scale. The initial pose unless the status is solved.
	glm::dmat4 modelToWorld= glm::dmat4(1.0);
	// Distance in pixels between each pair's pixel and its projected model point
	std::vector<double> pairErrors;
	double meanPairError= 0.0;
	// Mean distance in pixels from the traced lines to the nearest model edge
	double meanOutlineError= 0.0;
	// How far, in meters, one pixel of error in the input could move the model in the
	// direction the input constrains least
	double metersPerPixelError= 0.0;
};

/// Solves the pose of a rigid model in the world from one picture of it.
/// Poses are rigid, so a scaled model is passed in with its scale already applied.
class StencilPoseSolver
{
public:
	// Pairs a solve has to have, with the model free to tilt and with its tilt kept
	static const int k_minFreePairs= 4;
	static const int k_minUprightPairs= 2;

	void setCamera(const StencilPoseCamera& camera);

	/// Reads the mesh's positions and triangles. Vertices at the same position are
	/// merged, since imported models split them along texture seams.
	bool setMesh(const TriangleMesh& mesh);

	/// Fits the pose to point pairs. Upright keeps the tilt of the initial pose and
	/// solves the position and the turn about the world's up axis only.
	StencilPoseResult solvePoints(const std::vector<StencilPointPair>& pairs, const glm::dmat4& initialPose,
								  bool bUpright) const;

	/// Adjusts a pose that is already close until the model's visible edges lie on the
	/// traced lines. Pairs may be empty, and otherwise hold their points in place.
	StencilPoseResult refineOutline(const std::vector<StencilOutline>& outlines,
									const std::vector<StencilPointPair>& pairs, const glm::dmat4& initialPose,
									bool bUpright) const;

	/// The silhouette and crease edges the camera sees with the model at a pose
	std::vector<StencilEdgeSegment> computeVisibleEdges(const glm::dmat4& modelToWorld) const;

private:
	struct Pose
	{
		glm::dmat3 rotation= glm::dmat3(1.0);
		glm::dvec3 translation= glm::dvec3(0.0);
	};

	struct Edge
	{
		uint32_t v0= 0;
		uint32_t v1= 0;
		glm::dvec3 normal0= glm::dvec3(0.0);
		glm::dvec3 normal1= glm::dvec3(0.0);
		int faceCount= 0;
		bool bIsCrease= false;
	};

	// A point on a visible model edge
	struct EdgeSample
	{
		glm::dvec2 pixel= glm::dvec2(0.0);
		glm::dvec2 direction= glm::dvec2(0.0);
		glm::dvec3 modelPoint= glm::dvec3(0.0);
		// Runs on from the sample before it along the same edge
		bool bContinuesPrevious= false;
	};

	// A point on a traced line
	struct OutlineSample
	{
		glm::dvec2 pixel= glm::dvec2(0.0);
		glm::dvec2 direction= glm::dvec2(0.0);
	};

	// One thing the fit pulls on: a model point and the pixel it belongs at, measured
	// in both directions, or only across a traced line when it came from one
	struct Constraint
	{
		glm::dvec3 modelPoint= glm::dvec3(0.0);
		glm::dvec2 pixel= glm::dvec2(0.0);
		glm::dvec2 normal= glm::dvec2(0.0);
		bool bAlongNormalOnly= false;
		double weight= 1.0;
		double huberPixels= 0.0;
	};

	struct NormalEquations;

	static Pose toPose(const glm::dmat4& xform);
	static glm::dmat4 toMatrix(const Pose& pose);
	glm::dvec3 toPictureSpace(const glm::dvec3& worldPoint) const;
	bool projectToPixel(const glm::dvec3& picturePoint, glm::dvec2& outPixel) const;

	static std::vector<Constraint> makePairConstraints(const std::vector<StencilPointPair>& pairs);
	// False when the pose puts a point behind the camera
	bool buildNormalEquations(const std::vector<Constraint>& constraints, const Pose& pose, bool bUpright,
							  NormalEquations& outEquations) const;
	// Levenberg-Marquardt from a pose, which it updates
	bool fitConstraints(const std::vector<Constraint>& constraints, bool bUpright, int maxIterations, Pose& inOutPose,
						double& outCost) const;
	double computeMetersPerPixelError(const std::vector<Constraint>& constraints, const Pose& pose,
									  bool bUpright) const;

	std::vector<Pose> computeFreeStarts(const std::vector<StencilPointPair>& pairs, const Pose& initialPose) const;
	std::vector<Pose> computeUprightStarts(const std::vector<StencilPointPair>& pairs, const Pose& initialPose) const;
	std::vector<Pose> computeOutlineStarts(const Pose& initialPose) const;
	void computePairErrors(const std::vector<StencilPointPair>& pairs, const Pose& pose,
						   StencilPoseResult& inOutResult) const;

	static std::vector<OutlineSample> sampleOutlines(const std::vector<StencilOutline>& outlines,
													 double& outSpacingPixels);
	std::vector<EdgeSample> sampleVisibleEdges(const Pose& pose) const;
	// Adds a constraint for each traced sample with a visible edge in reach that runs the same way.
	// Returns the mean distance, where a sample with no edge counts as the full reach.
	double matchOutline(const std::vector<OutlineSample>& outlineSamples, double sampleSpacing, const Pose& pose,
						double matchPixels, std::vector<Constraint>& inOutConstraints,
						double& outMatchedFraction) const;

	StencilPoseCamera m_camera;
	// The camera's pose in OpenCV axes (+X right, +Y down, +Z into the picture), and its inverse.
	// The solver calls that picture space.
	glm::dmat4 m_pictureToWorld= glm::dmat4(1.0);
	glm::dmat4 m_worldToPicture= glm::dmat4(1.0);

	// The model with the vertices at one position merged
	TriangleMesh m_mesh;
	std::vector<Edge> m_edges;
	glm::dvec3 m_modelCenter= glm::dvec3(0.0);
	double m_modelRadius= 0.0;
};
