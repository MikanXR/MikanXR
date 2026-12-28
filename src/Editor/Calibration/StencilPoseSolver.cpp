// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "StencilPoseSolver.h"
#include "DepthRasterizer.h"
#include "OcclusionMeshBuilder.h"

#include "glm/ext/matrix_transform.hpp"
#include "glm/geometric.hpp"
#include "glm/matrix.hpp"

#include <opencv2/opencv.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <unordered_map>

static const double k_stencilPi= 3.14159265358979323846;

// Points closer to the camera than this fraction of the model's radius don't project
static const double k_nearDepthFraction= 0.01;
// Faces meeting at more than this angle make an edge that shows inside the silhouette
static const double k_creaseDegrees= 30.0;
// A clicked pair further off than this pulls with a constant force instead of a growing one,
// so one bad click stands out in the error list rather than spreading over the others
static const double k_pairHuberPixels= 3.0;
// Below this many pixels of change for a move of one model radius, the pose counts as undetermined
static const double k_minPixelsPerRadius= 2.0;

static const double k_edgeSampleSpacingPixels= 2.0;
static const int k_maxOutlineSamples= 400;
static const double k_outlineSampleSpacingPixels= 4.0;
// Neighboring samples of a traced line repeat the same hand error, so this length of line
// counts for as much as one clicked pair
static const double k_outlinePixelsPerPair= 20.0;
// How far a traced sample looks for its edge, at the start and once the fit has settled
static const double k_startMatchRadiusFraction= 0.25;
static const double k_minStartMatchPixels= 40.0;
static const double k_endMatchPixels= 12.0;
static const double k_matchShrink= 0.8;
static const double k_minMatchedFraction= 0.5;
static const double k_minDirectionDot= 0.8;
static const int k_maxOutlineIterations= 60;

static const int k_visibilityBufferSize= 512;

// The fit's unknowns: a move in model radii, then a turn in radians about world axes
// through the model's center. Upright uses the first four, with the turn about up.
struct StencilPoseSolver::NormalEquations
{
	int unknownCount= 0;
	cv::Matx66d jtj= cv::Matx66d::zeros();
	cv::Vec6d jtr= cv::Vec6d::all(0.0);
	double cost= 0.0;
	double totalWeight= 0.0;
};

static glm::dvec3 get_world_up() { return glm::dvec3(0.0, 1.0, 0.0); }

static glm::dmat3 make_rotation_from_vector(const glm::dvec3& rotationVector)
{
	const double angle= glm::length(rotationVector);
	if (angle < 1e-14)
		return glm::dmat3(1.0);

	return glm::dmat3(glm::rotate(glm::dmat4(1.0), angle, rotationVector / angle));
}

// -- Setup -----
void StencilPoseSolver::setCamera(const StencilPoseCamera& camera)
{
	m_camera= camera;
	m_pictureToWorld= glm::dmat4(OcclusionMeshBuilder::toOpenCvCameraToWorld(glm::mat4(camera.cameraToWorld)));
	m_worldToPicture= glm::inverse(m_pictureToWorld);
}

bool StencilPoseSolver::setMesh(const TriangleMesh& mesh)
{
	m_mesh.clear();
	m_edges.clear();
	m_modelRadius= 0.0;

	if (mesh.vertices.empty())
		return false;

	glm::dvec3 minBounds(mesh.vertices[0]);
	glm::dvec3 maxBounds(mesh.vertices[0]);
	for (const glm::vec3& vertex : mesh.vertices)
	{
		minBounds= glm::min(minBounds, glm::dvec3(vertex));
		maxBounds= glm::max(maxBounds, glm::dvec3(vertex));
	}
	m_modelCenter= (minBounds + maxBounds) * 0.5;
	m_modelRadius= glm::length(maxBounds - minBounds) * 0.5;
	if (!(m_modelRadius > 0.0))
		return false;

	// Merge vertices that share a position
	struct CellHash
	{
		size_t operator()(const std::array<int64_t, 3>& cell) const
		{
			uint64_t hash= 14695981039346656037ull;
			for (int64_t value : cell)
			{
				hash= (hash ^ (uint64_t)value) * 1099511628211ull;
			}
			return (size_t)(hash ^ (hash >> 32));
		}
	};
	const double cellSize= m_modelRadius * 1e-5;
	std::unordered_map<std::array<int64_t, 3>, uint32_t, CellHash> cellToVertex;
	std::vector<uint32_t> mergedIndices(mesh.vertices.size());
	for (size_t i= 0; i < mesh.vertices.size(); ++i)
	{
		const glm::dvec3 scaled= (glm::dvec3(mesh.vertices[i]) - minBounds) / cellSize;
		const std::array<int64_t, 3> cell= {std::llround(scaled.x), std::llround(scaled.y), std::llround(scaled.z)};
		const auto insertion= cellToVertex.emplace(cell, (uint32_t)m_mesh.vertices.size());
		if (insertion.second)
		{
			m_mesh.vertices.push_back(mesh.vertices[i]);
		}
		mergedIndices[i]= insertion.first->second;
	}

	// Collect the edges with the normals of the faces on them
	std::vector<bool> firstFaceForward;
	std::unordered_map<uint64_t, size_t> edgeLookup;
	for (size_t i= 0; i + 2 < mesh.indices.size(); i+= 3)
	{
		uint32_t corners[3]= {};
		glm::dvec3 positions[3]= {};
		for (int corner= 0; corner < 3; ++corner)
		{
			const uint32_t index= mesh.indices[i + corner];
			if (index >= mergedIndices.size())
				return false;
			corners[corner]= mergedIndices[index];
			positions[corner]= glm::dvec3(m_mesh.vertices[corners[corner]]);
		}

		const glm::dvec3 areaNormal= glm::cross(positions[1] - positions[0], positions[2] - positions[0]);
		const double area= glm::length(areaNormal);
		if (area <= m_modelRadius * m_modelRadius * 1e-14)
			continue;
		const glm::dvec3 normal= areaNormal / area;

		for (int corner= 0; corner < 3; ++corner)
		{
			m_mesh.indices.push_back(corners[corner]);

			const uint32_t from= corners[corner];
			const uint32_t to= corners[(corner + 1) % 3];
			const bool bForward= from < to;
			const uint64_t key= ((uint64_t)std::min(from, to) << 32) | (uint64_t)std::max(from, to);

			const auto insertion= edgeLookup.emplace(key, m_edges.size());
			if (insertion.second)
			{
				Edge edge;
				edge.v0= std::min(from, to);
				edge.v1= std::max(from, to);
				edge.normal0= normal;
				edge.faceCount= 1;
				m_edges.push_back(edge);
				firstFaceForward.push_back(bForward);
			}
			else
			{
				const size_t edgeIndex= insertion.first->second;
				Edge& edge= m_edges[edgeIndex];
				if (edge.faceCount == 1)
				{
					// Faces wound alike cross a shared edge in opposite directions. Where they
					// don't, the model's winding is inconsistent there and one normal is flipped.
					edge.normal1= (bForward != firstFaceForward[edgeIndex]) ? normal : -normal;
				}
				edge.faceCount++;
			}
		}
	}

	const double creaseDot= std::cos(k_creaseDegrees * k_stencilPi / 180.0);
	for (Edge& edge : m_edges)
	{
		edge.bIsCrease= edge.faceCount != 2 || glm::dot(edge.normal0, edge.normal1) < creaseDot;
	}

	return m_mesh.getTriangleCount() > 0;
}

// -- Camera -----
StencilPoseSolver::Pose StencilPoseSolver::toPose(const glm::dmat4& xform)
{
	Pose pose;
	pose.rotation= glm::dmat3(xform);
	pose.translation= glm::dvec3(xform[3]);
	return pose;
}

glm::dmat4 StencilPoseSolver::toMatrix(const Pose& pose)
{
	glm::dmat4 xform(pose.rotation);
	xform[3]= glm::dvec4(pose.translation, 1.0);
	return xform;
}

glm::dvec3 StencilPoseSolver::toPictureSpace(const glm::dvec3& worldPoint) const
{
	return glm::dvec3(m_worldToPicture * glm::dvec4(worldPoint, 1.0));
}

bool StencilPoseSolver::projectToPixel(const glm::dvec3& picturePoint, glm::dvec2& outPixel) const
{
	if (picturePoint.z < m_modelRadius * k_nearDepthFraction)
		return false;

	const PinholeIntrinsics& intrinsics= m_camera.intrinsics;
	outPixel= glm::dvec2(intrinsics.fx * picturePoint.x / picturePoint.z + intrinsics.cx,
						 intrinsics.fy * picturePoint.y / picturePoint.z + intrinsics.cy);
	return true;
}

// -- Least squares -----
std::vector<StencilPoseSolver::Constraint> StencilPoseSolver::makePairConstraints(
	const std::vector<StencilPointPair>& pairs)
{
	std::vector<Constraint> constraints;
	for (const StencilPointPair& pair : pairs)
	{
		Constraint constraint;
		constraint.modelPoint= pair.modelPoint;
		constraint.pixel= pair.pixel;
		constraint.huberPixels= k_pairHuberPixels;
		constraints.push_back(constraint);
	}
	return constraints;
}

bool StencilPoseSolver::buildNormalEquations(const std::vector<Constraint>& constraints, const Pose& pose,
											 bool bUpright, NormalEquations& outEquations) const
{
	outEquations= NormalEquations();
	outEquations.unknownCount= bUpright ? 4 : 6;

	const PinholeIntrinsics& intrinsics= m_camera.intrinsics;
	const glm::dmat3 worldToPictureRotation(m_worldToPicture);
	const glm::dvec3 worldCenter= pose.rotation * m_modelCenter + pose.translation;

	for (const Constraint& constraint : constraints)
	{
		const glm::dvec3 worldPoint= pose.rotation * constraint.modelPoint + pose.translation;
		const glm::dvec3 picturePoint= toPictureSpace(worldPoint);
		glm::dvec2 pixel(0.0);
		if (!projectToPixel(picturePoint, pixel))
			return false;

		// How the pixel moves with the point in picture space
		const double inverseZ= 1.0 / picturePoint.z;
		const glm::dvec3 pixelXGradient(intrinsics.fx * inverseZ, 0.0, -(pixel.x - intrinsics.cx) * inverseZ);
		const glm::dvec3 pixelYGradient(0.0, intrinsics.fy * inverseZ, -(pixel.y - intrinsics.cy) * inverseZ);

		cv::Vec6d rowX= cv::Vec6d::all(0.0);
		cv::Vec6d rowY= cv::Vec6d::all(0.0);
		for (int unknown= 0; unknown < outEquations.unknownCount; ++unknown)
		{
			glm::dvec3 worldMotion(0.0);
			if (unknown < 3)
			{
				worldMotion[unknown]= m_modelRadius;
			}
			else
			{
				glm::dvec3 turnAxis= get_world_up();
				if (!bUpright)
				{
					turnAxis= glm::dvec3(0.0);
					turnAxis[unknown - 3]= 1.0;
				}
				worldMotion= glm::cross(turnAxis, worldPoint - worldCenter);
			}

			const glm::dvec3 pictureMotion= worldToPictureRotation * worldMotion;
			rowX[unknown]= glm::dot(pixelXGradient, pictureMotion);
			rowY[unknown]= glm::dot(pixelYGradient, pictureMotion);
		}

		const glm::dvec2 offset= pixel - constraint.pixel;
		const double distance=
			constraint.bAlongNormalOnly ? std::abs(glm::dot(constraint.normal, offset)) : glm::length(offset);

		// Huber loss as a reweighted square
		double robustWeight= 1.0;
		double loss= distance * distance;
		if (constraint.huberPixels > 0.0 && distance > constraint.huberPixels)
		{
			robustWeight= constraint.huberPixels / distance;
			loss= constraint.huberPixels * (2.0 * distance - constraint.huberPixels);
		}
		const double weight= constraint.weight * robustWeight;

		if (constraint.bAlongNormalOnly)
		{
			const cv::Vec6d row= rowX * constraint.normal.x + rowY * constraint.normal.y;
			outEquations.jtj+= (row * row.t()) * weight;
			outEquations.jtr+= row * (weight * glm::dot(constraint.normal, offset));
		}
		else
		{
			outEquations.jtj+= (rowX * rowX.t() + rowY * rowY.t()) * weight;
			outEquations.jtr+= rowX * (weight * offset.x) + rowY * (weight * offset.y);
		}
		outEquations.cost+= constraint.weight * loss;
		outEquations.totalWeight+= weight;
	}

	return true;
}

bool StencilPoseSolver::fitConstraints(const std::vector<Constraint>& constraints, bool bUpright, int maxIterations,
									   Pose& inOutPose, double& outCost) const
{
	NormalEquations equations;
	if (!buildNormalEquations(constraints, inOutPose, bUpright, equations))
		return false;

	double damping= 1e-4;
	for (int iteration= 0; iteration < maxIterations; ++iteration)
	{
		const int count= equations.unknownCount;
		cv::Mat lhs(count, count, CV_64F);
		cv::Mat rhs(count, 1, CV_64F);
		double largestDiagonal= 0.0;
		for (int i= 0; i < count; ++i)
		{
			largestDiagonal= std::max(largestDiagonal, equations.jtj(i, i));
		}
		for (int row= 0; row < count; ++row)
		{
			for (int col= 0; col < count; ++col)
			{
				lhs.at<double>(row, col)= equations.jtj(row, col);
			}
			lhs.at<double>(row, row)+= damping * (equations.jtj(row, row) + 1e-6 * largestDiagonal) + 1e-12;
			rhs.at<double>(row)= -equations.jtr[row];
		}

		cv::Mat step;
		bool bAccepted= false;
		if (cv::solve(lhs, rhs, step, cv::DECOMP_CHOLESKY))
		{
			const glm::dvec3 move(step.at<double>(0), step.at<double>(1), step.at<double>(2));
			const glm::dvec3 turn= bUpright ? get_world_up() * step.at<double>(3)
											: glm::dvec3(step.at<double>(3), step.at<double>(4), step.at<double>(5));
			const glm::dvec3 worldCenter= inOutPose.rotation * m_modelCenter + inOutPose.translation;

			Pose nextPose;
			nextPose.rotation= make_rotation_from_vector(turn) * inOutPose.rotation;
			nextPose.translation= worldCenter + move * m_modelRadius - nextPose.rotation * m_modelCenter;

			NormalEquations nextEquations;
			if (buildNormalEquations(constraints, nextPose, bUpright, nextEquations)
				&& nextEquations.cost <= equations.cost)
			{
				inOutPose= nextPose;
				equations= nextEquations;
				bAccepted= true;
			}
		}

		if (bAccepted)
		{
			damping= std::max(damping * 0.1, 1e-12);
			if (cv::norm(step) < 1e-10)
				break;
		}
		else
		{
			damping*= 10.0;
			if (damping > 1e8)
				break;
		}
	}

	outCost= equations.cost;
	return true;
}

double StencilPoseSolver::computeMetersPerPixelError(const std::vector<Constraint>& constraints, const Pose& pose,
													 bool bUpright) const
{
	NormalEquations equations;
	if (!buildNormalEquations(constraints, pose, bUpright, equations) || !(equations.totalWeight > 0.0))
		return std::numeric_limits<double>::infinity();

	const int count= equations.unknownCount;
	cv::Mat information(count, count, CV_64F);
	for (int row= 0; row < count; ++row)
	{
		for (int col= 0; col < count; ++col)
		{
			information.at<double>(row, col)= equations.jtj(row, col) / equations.totalWeight;
		}
	}

	// The smallest eigenvalue is the squared pixel change for a unit of the motion that shows least
	cv::Mat eigenvalues;
	cv::eigen(information, eigenvalues);
	const double smallest= eigenvalues.at<double>(count - 1);

	return smallest > 0.0 ? m_modelRadius / std::sqrt(smallest) : std::numeric_limits<double>::infinity();
}

// -- Points -----
std::vector<StencilPoseSolver::Pose> StencilPoseSolver::computeFreeStarts(const std::vector<StencilPointPair>& pairs,
																		  const Pose& initialPose) const
{
	std::vector<cv::Point3d> objectPoints;
	std::vector<cv::Point2d> imagePoints;
	for (const StencilPointPair& pair : pairs)
	{
		objectPoints.emplace_back(pair.modelPoint.x, pair.modelPoint.y, pair.modelPoint.z);
		imagePoints.emplace_back(pair.pixel.x, pair.pixel.y);
	}
	const PinholeIntrinsics& intrinsics= m_camera.intrinsics;
	const cv::Matx33d cameraMatrix(intrinsics.fx, 0.0, intrinsics.cx, 0.0, intrinsics.fy, intrinsics.cy, 0.0, 0.0, 1.0);

	// Flat point sets have two poses that look much alike, and the solver can return both
	std::vector<cv::Mat> rotationVectors;
	std::vector<cv::Mat> translations;
	try
	{
		cv::solvePnPGeneric(objectPoints, imagePoints, cameraMatrix, cv::noArray(), rotationVectors, translations,
							false, cv::SOLVEPNP_SQPNP);
	}
	catch (const cv::Exception&)
	{
		// Points in a line have no solution here. The initial pose is still a start.
		rotationVectors.clear();
	}

	std::vector<Pose> starts;
	for (size_t i= 0; i < rotationVectors.size(); ++i)
	{
		cv::Matx33d rotation;
		cv::Rodrigues(rotationVectors[i], rotation);

		glm::dmat4 modelToPicture(1.0);
		for (int row= 0; row < 3; ++row)
		{
			for (int col= 0; col < 3; ++col)
			{
				modelToPicture[col][row]= rotation(row, col);
			}
			modelToPicture[3][row]= translations[i].at<double>(row);
		}
		starts.push_back(toPose(m_pictureToWorld * modelToPicture));
	}

	starts.push_back(initialPose);
	return starts;
}

std::vector<StencilPoseSolver::Pose> StencilPoseSolver::computeUprightStarts(const std::vector<StencilPointPair>& pairs,
																			 const Pose& initialPose) const
{
	std::vector<Pose> starts;

	const int k_turnCount= 24;
	const PinholeIntrinsics& intrinsics= m_camera.intrinsics;
	const glm::dmat3 worldToPictureRotation(m_worldToPicture);
	for (int turnIndex= 0; turnIndex < k_turnCount; ++turnIndex)
	{
		const double turn= 2.0 * k_stencilPi * turnIndex / k_turnCount;

		Pose start;
		start.rotation= make_rotation_from_vector(get_world_up() * turn) * initialPose.rotation;

		// With the turn fixed, the position solves a linear system: each pixel's two equations
		// are multiplied through by the point's depth
		cv::Mat lhs= cv::Mat::zeros((int)pairs.size() * 2, 3, CV_64F);
		cv::Mat rhs((int)pairs.size() * 2, 1, CV_64F);
		for (int i= 0; i < (int)pairs.size(); ++i)
		{
			const glm::dvec3 rotatedPoint= worldToPictureRotation * (start.rotation * pairs[i].modelPoint);
			const double x= (pairs[i].pixel.x - intrinsics.cx) / intrinsics.fx;
			const double y= (pairs[i].pixel.y - intrinsics.cy) / intrinsics.fy;

			lhs.at<double>(i * 2, 0)= 1.0;
			lhs.at<double>(i * 2, 2)= -x;
			rhs.at<double>(i * 2)= x * rotatedPoint.z - rotatedPoint.x;
			lhs.at<double>(i * 2 + 1, 1)= 1.0;
			lhs.at<double>(i * 2 + 1, 2)= -y;
			rhs.at<double>(i * 2 + 1)= y * rotatedPoint.z - rotatedPoint.y;
		}

		cv::Mat position;
		if (!cv::solve(lhs, rhs, position, cv::DECOMP_SVD))
			continue;

		const glm::dvec4 modelOrigin(position.at<double>(0), position.at<double>(1), position.at<double>(2), 1.0);
		start.translation= glm::dvec3(m_pictureToWorld * modelOrigin);
		starts.push_back(start);
	}

	starts.push_back(initialPose);
	return starts;
}

void StencilPoseSolver::computePairErrors(const std::vector<StencilPointPair>& pairs, const Pose& pose,
										  StencilPoseResult& inOutResult) const
{
	inOutResult.pairErrors.clear();
	double totalError= 0.0;
	for (const StencilPointPair& pair : pairs)
	{
		glm::dvec2 pixel(0.0);
		const bool bInFront= projectToPixel(toPictureSpace(pose.rotation * pair.modelPoint + pose.translation), pixel);
		const double error= bInFront ? glm::length(pixel - pair.pixel) : std::numeric_limits<double>::infinity();
		inOutResult.pairErrors.push_back(error);
		totalError+= error;
	}
	inOutResult.meanPairError= pairs.empty() ? 0.0 : totalError / (double)pairs.size();
}

StencilPoseResult StencilPoseSolver::solvePoints(const std::vector<StencilPointPair>& pairs,
												 const glm::dmat4& initialPose, bool bUpright) const
{
	StencilPoseResult result;
	result.modelToWorld= initialPose;

	if (m_mesh.indices.empty() || (int)pairs.size() < (bUpright ? k_minUprightPairs : k_minFreePairs))
	{
		result.status= eStencilPoseStatus::notEnoughInput;
		return result;
	}

	const std::vector<Constraint> constraints= makePairConstraints(pairs);
	const Pose initial= toPose(initialPose);
	const std::vector<Pose> starts= bUpright ? computeUprightStarts(pairs, initial) : computeFreeStarts(pairs, initial);

	Pose bestPose;
	double bestCost= std::numeric_limits<double>::infinity();
	for (const Pose& start : starts)
	{
		Pose pose= start;
		double cost= 0.0;
		if (fitConstraints(constraints, bUpright, 100, pose, cost) && cost < bestCost)
		{
			bestPose= pose;
			bestCost= cost;
		}
	}

	if (!std::isfinite(bestCost))
	{
		result.status= eStencilPoseStatus::noFit;
		return result;
	}

	result.metersPerPixelError= computeMetersPerPixelError(constraints, bestPose, bUpright);
	if (result.metersPerPixelError > m_modelRadius / k_minPixelsPerRadius)
	{
		result.status= eStencilPoseStatus::undetermined;
		return result;
	}

	computePairErrors(pairs, bestPose, result);
	result.modelToWorld= toMatrix(bestPose);
	result.status= eStencilPoseStatus::solved;
	return result;
}

// -- Model edges -----
std::vector<StencilPoseSolver::EdgeSample> StencilPoseSolver::sampleVisibleEdges(const Pose& pose) const
{
	std::vector<EdgeSample> samples;

	const size_t vertexCount= m_mesh.vertices.size();
	std::vector<double> depths(vertexCount);
	std::vector<glm::dvec2> pixels(vertexCount);
	std::vector<uint8_t> inFront(vertexCount);
	glm::dvec2 minPixel(std::numeric_limits<double>::max());
	glm::dvec2 maxPixel(std::numeric_limits<double>::lowest());
	for (size_t i= 0; i < vertexCount; ++i)
	{
		const glm::dvec3 picturePoint=
			toPictureSpace(pose.rotation * glm::dvec3(m_mesh.vertices[i]) + pose.translation);
		depths[i]= picturePoint.z;
		inFront[i]= projectToPixel(picturePoint, pixels[i]) ? 1 : 0;
		if (inFront[i])
		{
			minPixel= glm::min(minPixel, pixels[i]);
			maxPixel= glm::max(maxPixel, pixels[i]);
		}
	}
	const double pixelExtent= std::max(maxPixel.x - minPixel.x, maxPixel.y - minPixel.y);
	if (!(pixelExtent > 0.0))
		return samples;

	// The depth the model itself shows, in a small buffer over the area of the picture it covers
	const double cellsPerPixel= (k_visibilityBufferSize - 3) / pixelExtent;
	PinholeIntrinsics bufferIntrinsics;
	bufferIntrinsics.fx= m_camera.intrinsics.fx * cellsPerPixel;
	bufferIntrinsics.fy= m_camera.intrinsics.fy * cellsPerPixel;
	bufferIntrinsics.cx= (m_camera.intrinsics.cx - minPixel.x) * cellsPerPixel + 1.0;
	bufferIntrinsics.cy= (m_camera.intrinsics.cy - minPixel.y) * cellsPerPixel + 1.0;
	DepthRasterizerMesh rasterizerMesh;
	rasterizerMesh.mesh= &m_mesh;
	rasterizerMesh.meshToWorld= glm::mat4(toMatrix(pose));
	cv::Mat surfaceDepths;
	DepthRasterizer::render({rasterizerMesh}, glm::mat4(m_pictureToWorld), bufferIntrinsics, k_visibilityBufferSize,
							k_visibilityBufferSize, surfaceDepths);

	const auto isVisible= [&](const glm::dvec2& pixel, double depth)
	{
		// A visible edge has its own surface or the background on at least one side of it, so it
		// shows when any cell around it is no nearer than the edge itself
		const double nearestAllowed= depth - m_modelRadius * 0.01;
		const int centerX= (int)std::lround((pixel.x - minPixel.x) * cellsPerPixel) + 1;
		const int centerY= (int)std::lround((pixel.y - minPixel.y) * cellsPerPixel) + 1;
		for (int y= centerY - 1; y <= centerY + 1; ++y)
		{
			for (int x= centerX - 1; x <= centerX + 1; ++x)
			{
				if (x < 0 || y < 0 || x >= k_visibilityBufferSize || y >= k_visibilityBufferSize
					|| surfaceDepths.at<float>(y, x) >= nearestAllowed)
				{
					return true;
				}
			}
		}
		return false;
	};

	const glm::dvec3 cameraInModel=
		glm::transpose(pose.rotation) * (glm::dvec3(m_pictureToWorld[3]) - pose.translation);
	for (const Edge& edge : m_edges)
	{
		if (!inFront[edge.v0] || !inFront[edge.v1])
			continue;

		const glm::dvec3 start(m_mesh.vertices[edge.v0]);
		const glm::dvec3 end(m_mesh.vertices[edge.v1]);
		if (!edge.bIsCrease)
		{
			const glm::dvec3 toCamera= cameraInModel - start;
			if ((glm::dot(edge.normal0, toCamera) > 0.0) == (glm::dot(edge.normal1, toCamera) > 0.0))
				continue;
		}

		const glm::dvec2& startPixel= pixels[edge.v0];
		const glm::dvec2 pixelSpan= pixels[edge.v1] - startPixel;
		const double pixelLength= glm::length(pixelSpan);
		if (pixelLength < 1e-6)
			continue;

		const int sampleCount= std::max((int)std::ceil(pixelLength / k_edgeSampleSpacingPixels), 1);
		const double startInverseZ= 1.0 / depths[edge.v0];
		const double endInverseZ= 1.0 / depths[edge.v1];
		bool bPreviousVisible= false;
		for (int i= 0; i <= sampleCount; ++i)
		{
			const double pixelFraction= (double)i / (double)sampleCount;
			const double inverseZ= startInverseZ + (endInverseZ - startInverseZ) * pixelFraction;

			EdgeSample sample;
			sample.pixel= startPixel + pixelSpan * pixelFraction;
			const bool bVisible= isVisible(sample.pixel, 1.0 / inverseZ);
			if (bVisible)
			{
				// Even steps along the edge in the picture are uneven ones along the model
				sample.modelPoint= start + (end - start) * (pixelFraction * endInverseZ / inverseZ);
				sample.direction= pixelSpan / pixelLength;
				sample.bContinuesPrevious= bPreviousVisible;
				samples.push_back(sample);
			}
			bPreviousVisible= bVisible;
		}
	}

	return samples;
}

std::vector<StencilEdgeSegment> StencilPoseSolver::computeVisibleEdges(const glm::dmat4& modelToWorld) const
{
	std::vector<StencilEdgeSegment> segments;
	if (m_mesh.indices.empty())
		return segments;

	const std::vector<EdgeSample> samples= sampleVisibleEdges(toPose(modelToWorld));
	for (size_t i= 1; i < samples.size(); ++i)
	{
		if (!samples[i].bContinuesPrevious)
			continue;

		if (samples[i - 1].bContinuesPrevious)
		{
			segments.back().end= samples[i].pixel;
		}
		else
		{
			segments.push_back({samples[i - 1].pixel, samples[i].pixel});
		}
	}

	return segments;
}

// -- Outline -----
std::vector<StencilPoseSolver::OutlineSample> StencilPoseSolver::sampleOutlines(
	const std::vector<StencilOutline>& outlines, double& outSpacingPixels)
{
	double totalLength= 0.0;
	for (const StencilOutline& outline : outlines)
	{
		for (size_t i= 1; i < outline.size(); ++i)
		{
			totalLength+= glm::length(outline[i] - outline[i - 1]);
		}
	}
	outSpacingPixels= std::max(k_outlineSampleSpacingPixels, totalLength / k_maxOutlineSamples);

	std::vector<OutlineSample> samples;
	for (const StencilOutline& outline : outlines)
	{
		for (size_t i= 1; i < outline.size(); ++i)
		{
			const glm::dvec2 span= outline[i] - outline[i - 1];
			const double length= glm::length(span);
			if (length < 1e-6)
				continue;

			const int count= std::max((int)std::lround(length / outSpacingPixels), 1);
			for (int step= 0; step < count; ++step)
			{
				OutlineSample sample;
				sample.pixel= outline[i - 1] + span * (((double)step + 0.5) / (double)count);
				sample.direction= span / length;
				samples.push_back(sample);
			}
		}
	}

	return samples;
}

double StencilPoseSolver::matchOutline(const std::vector<OutlineSample>& outlineSamples, double sampleSpacing,
									   const Pose& pose, double matchPixels, std::vector<Constraint>& inOutConstraints,
									   double& outMatchedFraction) const
{
	std::vector<EdgeSample> edgeSamples= sampleVisibleEdges(pose);
	std::sort(edgeSamples.begin(), edgeSamples.end(),
			  [](const EdgeSample& a, const EdgeSample& b) { return a.pixel.x < b.pixel.x; });

	double totalDistance= 0.0;
	int matchedCount= 0;
	for (const OutlineSample& sample : outlineSamples)
	{
		const EdgeSample* nearest= nullptr;
		double nearestSquared= matchPixels * matchPixels;
		auto it= std::lower_bound(edgeSamples.begin(), edgeSamples.end(), sample.pixel.x - matchPixels,
								  [](const EdgeSample& edgeSample, double x) { return edgeSample.pixel.x < x; });
		for (; it != edgeSamples.end() && it->pixel.x <= sample.pixel.x + matchPixels; ++it)
		{
			const glm::dvec2 offset= it->pixel - sample.pixel;
			const double squared= glm::dot(offset, offset);
			if (squared < nearestSquared && std::abs(glm::dot(it->direction, sample.direction)) >= k_minDirectionDot)
			{
				nearestSquared= squared;
				nearest= &(*it);
			}
		}

		if (nearest == nullptr)
		{
			totalDistance+= matchPixels;
			continue;
		}

		Constraint constraint;
		constraint.modelPoint= nearest->modelPoint;
		constraint.pixel= sample.pixel;
		constraint.normal= glm::dvec2(-sample.direction.y, sample.direction.x);
		constraint.bAlongNormalOnly= true;
		constraint.weight= sampleSpacing / k_outlinePixelsPerPair;
		constraint.huberPixels= std::max(matchPixels / 6.0, 2.0);
		inOutConstraints.push_back(constraint);

		totalDistance+= std::abs(glm::dot(constraint.normal, nearest->pixel - sample.pixel));
		matchedCount++;
	}

	outMatchedFraction= (double)matchedCount / (double)outlineSamples.size();
	return totalDistance / (double)outlineSamples.size();
}

std::vector<StencilPoseSolver::Pose> StencilPoseSolver::computeOutlineStarts(const Pose& initialPose) const
{
	// The nearest edge can be the wrong one of two that run side by side, so the fit also
	// starts from poses around the initial one
	std::vector<Pose> starts= {initialPose};

	const double k_startTurnRadians= 6.0 * k_stencilPi / 180.0;
	const double k_startMoveRadii= 0.08;
	const glm::dvec3 worldCenter= initialPose.rotation * m_modelCenter + initialPose.translation;
	for (double side : {-1.0, 1.0})
	{
		Pose turned;
		turned.rotation= make_rotation_from_vector(get_world_up() * (side * k_startTurnRadians)) * initialPose.rotation;
		turned.translation= worldCenter - turned.rotation * m_modelCenter;
		starts.push_back(turned);

		// Sideways and up or down in the picture
		for (int axis= 0; axis < 2; ++axis)
		{
			Pose moved= initialPose;
			moved.translation+= glm::dvec3(m_pictureToWorld[axis]) * (side * k_startMoveRadii * m_modelRadius);
			starts.push_back(moved);
		}
	}

	return starts;
}

StencilPoseResult StencilPoseSolver::refineOutline(const std::vector<StencilOutline>& outlines,
												   const std::vector<StencilPointPair>& pairs,
												   const glm::dmat4& initialPose, bool bUpright) const
{
	StencilPoseResult result;
	result.modelToWorld= initialPose;

	double sampleSpacing= 0.0;
	const std::vector<OutlineSample> outlineSamples= sampleOutlines(outlines, sampleSpacing);
	if (m_mesh.indices.empty() || outlineSamples.empty())
	{
		result.status= eStencilPoseStatus::notEnoughInput;
		return result;
	}

	const Pose initial= toPose(initialPose);
	const double centerDepth= toPictureSpace(initial.rotation * m_modelCenter + initial.translation).z;
	if (centerDepth < m_modelRadius * k_nearDepthFraction)
	{
		result.status= eStencilPoseStatus::noFit;
		return result;
	}
	const double projectedRadius= m_camera.intrinsics.fy * m_modelRadius / centerDepth;
	const double startMatchPixels= std::max(projectedRadius * k_startMatchRadiusFraction, k_minStartMatchPixels);

	const std::vector<Constraint> pairConstraints= makePairConstraints(pairs);
	Pose bestPose;
	double bestScore= std::numeric_limits<double>::infinity();
	std::vector<Pose> starts= computeOutlineStarts(initial);
	// A wide reach can pull a pose that is already good onto the wrong edges, so one more start
	// only looks close by
	starts.push_back(initial);
	for (size_t startIndex= 0; startIndex < starts.size(); ++startIndex)
	{
		Pose pose= starts[startIndex];
		double matchPixels= startIndex + 1 < starts.size() ? startMatchPixels : k_endMatchPixels;
		double matchedFraction= 0.0;
		for (int iteration= 0; iteration < k_maxOutlineIterations; ++iteration)
		{
			std::vector<Constraint> constraints= pairConstraints;
			matchOutline(outlineSamples, sampleSpacing, pose, matchPixels, constraints, matchedFraction);
			if (matchedFraction <= 0.0)
				break;

			const glm::dvec3 previousTranslation= pose.translation;
			double cost= 0.0;
			if (!fitConstraints(constraints, bUpright, 3, pose, cost))
				break;

			if (matchPixels <= k_endMatchPixels
				&& glm::length(pose.translation - previousTranslation) < m_modelRadius * 1e-6)
			{
				break;
			}
			matchPixels= std::max(matchPixels * k_matchShrink, k_endMatchPixels);
		}

		std::vector<Constraint> constraints;
		double score= matchOutline(outlineSamples, sampleSpacing, pose, k_endMatchPixels, constraints, matchedFraction);
		StencilPoseResult pairResult;
		computePairErrors(pairs, pose, pairResult);
		score+= std::min(pairResult.meanPairError, k_endMatchPixels);
		if (matchedFraction >= k_minMatchedFraction && score < bestScore)
		{
			bestPose= pose;
			bestScore= score;
		}
	}

	if (!std::isfinite(bestScore))
	{
		result.status= eStencilPoseStatus::noFit;
		return result;
	}

	std::vector<Constraint> constraints= pairConstraints;
	double matchedFraction= 0.0;
	result.meanOutlineError=
		matchOutline(outlineSamples, sampleSpacing, bestPose, k_endMatchPixels, constraints, matchedFraction);
	result.metersPerPixelError= computeMetersPerPixelError(constraints, bestPose, bUpright);
	if (result.metersPerPixelError > m_modelRadius / k_minPixelsPerRadius)
	{
		result.status= eStencilPoseStatus::undetermined;
		return result;
	}

	computePairErrors(pairs, bestPose, result);
	result.modelToWorld= toMatrix(bestPose);
	result.status= eStencilPoseStatus::solved;
	return result;
}
