// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "StencilPoseSolverTests.h"
#include "CameraMath.h"
#include "MathTypeConversion.h"
#include "StencilPoseSolver.h"
#include "unit_test.h"

#include "glm/ext/matrix_transform.hpp"
#include "glm/geometric.hpp"
#include "glm/matrix.hpp"
#include "glm/trigonometric.hpp"

#include <opencv2/opencv.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>

// ---- Helpers ----

static void append_box(const glm::vec3& boxMin, const glm::vec3& boxMax, TriangleMesh& inOutMesh)
{
	// Four corners of its own for every face, as an importer splits them along texture seams
	static const int k_faces[6][4]= {{0, 1, 3, 2}, {4, 6, 7, 5}, {0, 4, 5, 1},
									 {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 5, 7, 3}};
	for (const auto& face : k_faces)
	{
		const uint32_t base= (uint32_t)inOutMesh.vertices.size();
		for (int corner : face)
		{
			inOutMesh.vertices.push_back(glm::vec3((corner & 4) ? boxMax.x : boxMin.x,
												   (corner & 2) ? boxMax.y : boxMin.y,
												   (corner & 1) ? boxMax.z : boxMin.z));
		}
		for (uint32_t index : {0u, 1u, 2u, 0u, 2u, 3u})
		{
			inOutMesh.indices.push_back(base + index);
		}
	}
}

/// A desk 24 cm wide: a slab on two side panels, origin on the floor
static TriangleMesh make_desk_mesh()
{
	TriangleMesh mesh;
	append_box(glm::vec3(-0.12f, 0.10f, -0.05f), glm::vec3(0.12f, 0.11f, 0.05f), mesh);
	append_box(glm::vec3(-0.11f, 0.f, -0.045f), glm::vec3(-0.10f, 0.10f, 0.045f), mesh);
	append_box(glm::vec3(0.10f, 0.f, -0.045f), glm::vec3(0.11f, 0.10f, 0.045f), mesh);
	return mesh;
}

/// A camera 0.75 m from the desk, above it and to one side, turned slightly off level
static StencilPoseCamera make_test_camera()
{
	StencilPoseCamera camera;
	camera.intrinsics.fx= 1500.0;
	camera.intrinsics.fy= 1490.0;
	camera.intrinsics.cx= 950.0;
	camera.intrinsics.cy= 545.0;

	const glm::dmat4 view=
		glm::lookAt(glm::dvec3(0.30, 0.42, 0.62), glm::dvec3(0.0, 0.05, 0.0), glm::dvec3(0.04, 1.0, 0.0));
	camera.cameraToWorld= glm::inverse(view);
	return camera;
}

static glm::dmat4 make_pose(const glm::dvec3& position, double yawDegrees, double tiltDegrees= 0.0)
{
	const glm::dmat4 yaw= glm::rotate(glm::dmat4(1.0), glm::radians(yawDegrees), glm::dvec3(0.0, 1.0, 0.0));
	const glm::dmat4 tilt= glm::rotate(glm::dmat4(1.0), glm::radians(tiltDegrees), glm::dvec3(1.0, 0.0, 0.0));
	return glm::translate(glm::dmat4(1.0), position) * yaw * tilt;
}

/// Where the camera sees a world point, worked out apart from the solver: the camera looks
/// down -Z with +Y up, and pixels count down from the top-left
static glm::dvec2 project_point(const StencilPoseCamera& camera, const glm::dvec3& worldPoint)
{
	const glm::dvec3 view= glm::dvec3(glm::inverse(camera.cameraToWorld) * glm::dvec4(worldPoint, 1.0));
	return glm::dvec2(camera.intrinsics.cx + camera.intrinsics.fx * view.x / -view.z,
					  camera.intrinsics.cy - camera.intrinsics.fy * view.y / -view.z);
}

static std::vector<StencilPointPair> make_pairs(const StencilPoseCamera& camera, const glm::dmat4& pose,
												const std::vector<glm::dvec3>& modelPoints)
{
	std::vector<StencilPointPair> pairs;
	for (const glm::dvec3& modelPoint : modelPoints)
	{
		StencilPointPair pair;
		pair.modelPoint= modelPoint;
		pair.pixel= project_point(camera, glm::dvec3(pose * glm::dvec4(modelPoint, 1.0)));
		pairs.push_back(pair);
	}
	return pairs;
}

static std::vector<glm::dvec3> get_desk_points()
{
	return {glm::dvec3(-0.12, 0.11, 0.05),  glm::dvec3(0.12, 0.11, 0.05),  glm::dvec3(0.12, 0.11, -0.05),
			glm::dvec3(-0.12, 0.11, -0.05), glm::dvec3(-0.11, 0.0, 0.045), glm::dvec3(0.11, 0.0, 0.045),
			glm::dvec3(0.12, 0.10, 0.05),   glm::dvec3(0.10, 0.0, 0.045)};
}

/// The desk's visible outline as someone would trace it: around the slab's front and top, then
/// down the sides of the panels
static std::vector<StencilOutline> make_desk_outlines(const StencilPoseCamera& camera, const glm::dmat4& pose)
{
	const std::vector<std::vector<glm::dvec3>> modelLines= {
		{glm::dvec3(-0.12, 0.10, 0.05), glm::dvec3(-0.12, 0.11, 0.05), glm::dvec3(-0.12, 0.11, -0.05),
		 glm::dvec3(0.12, 0.11, -0.05), glm::dvec3(0.12, 0.10, -0.05)},
		{glm::dvec3(-0.12, 0.11, 0.05), glm::dvec3(0.12, 0.11, 0.05), glm::dvec3(0.12, 0.11, -0.05)},
		{glm::dvec3(-0.11, 0.08, 0.045), glm::dvec3(-0.11, 0.0, 0.045), glm::dvec3(-0.10, 0.0, 0.045),
		 glm::dvec3(-0.10, 0.08, 0.045)},
		{glm::dvec3(0.10, 0.08, 0.045), glm::dvec3(0.10, 0.0, 0.045), glm::dvec3(0.11, 0.0, 0.045),
		 glm::dvec3(0.11, 0.0, -0.045)}};

	std::vector<StencilOutline> outlines;
	for (const auto& modelLine : modelLines)
	{
		StencilOutline outline;
		for (const glm::dvec3& modelPoint : modelLine)
		{
			outline.push_back(project_point(camera, glm::dvec3(pose * glm::dvec4(modelPoint, 1.0))));
		}
		outlines.push_back(outline);
	}
	return outlines;
}

static double get_position_error(const glm::dmat4& a, const glm::dmat4& b)
{
	return glm::length(glm::dvec3(a[3]) - glm::dvec3(b[3]));
}

static double get_rotation_error_degrees(const glm::dmat4& a, const glm::dmat4& b)
{
	const glm::dmat3 difference= glm::transpose(glm::dmat3(a)) * glm::dmat3(b);
	const double trace= difference[0][0] + difference[1][1] + difference[2][2];
	return glm::degrees(std::acos(std::clamp((trace - 1.0) * 0.5, -1.0, 1.0)));
}

/// The largest distance any desk point moves between two poses
static double get_worst_point_error(const glm::dmat4& a, const glm::dmat4& b)
{
	double worst= 0.0;
	for (const glm::dvec3& point : get_desk_points())
	{
		worst= std::max(worst, glm::length(glm::dvec3((a - b) * glm::dvec4(point, 1.0))));
	}
	return worst;
}

/// What the tool did with four pairs before: the shared calibration pattern solve
static bool solve_with_pattern_transform(const StencilPoseCamera& camera, const std::vector<StencilPointPair>& pairs,
										 glm::dmat4& outPose)
{
	MikanMonoIntrinsics intrinsics= {};
	intrinsics.undistorted_camera_matrix=
		cv_mat33d_to_MikanMatrix3d(cv::Matx33d(camera.intrinsics.fx, 0.0, camera.intrinsics.cx, 0.0,
											   camera.intrinsics.fy, camera.intrinsics.cy, 0.0, 0.0, 1.0));

	t_opencv_point2d_list pixels;
	t_opencv_point3d_list pointsMM;
	for (const StencilPointPair& pair : pairs)
	{
		pixels.emplace_back((float)pair.pixel.x, (float)pair.pixel.y);
		pointsMM.emplace_back(pair.modelPoint.x * 1000.0, -pair.modelPoint.y * 1000.0, -pair.modelPoint.z * 1000.0);
	}

	cv::Quatd orientation;
	cv::Vec3d positionMM;
	if (!computeOpenCVCameraRelativePatternTransform(intrinsics, pixels, pointsMM, orientation, positionMM))
		return false;

	glm::dmat4 cameraRelativePose;
	convertOpenCVCameraRelativePoseToGLMMat(orientation, positionMM, cameraRelativePose);
	outPose= camera.cameraToWorld * cameraRelativePose;
	return true;
}

static StencilPoseSolver make_desk_solver()
{
	StencilPoseSolver solver;
	solver.setCamera(make_test_camera());
	solver.setMesh(make_desk_mesh());
	return solver;
}

// ---- Test cases ----

bool stencil_pose_test_exact_points()
{
	UNIT_TEST_BEGIN("exact pairs return the pose they came from")

	const StencilPoseSolver solver= make_desk_solver();
	const glm::dmat4 truth= make_pose(glm::dvec3(0.02, 0.01, -0.03), 25.0, 4.0);
	const std::vector<StencilPointPair> pairs= make_pairs(make_test_camera(), truth, get_desk_points());

	// From nowhere near, and from the four pairs the solve needs at least
	const glm::dmat4 farAway= make_pose(glm::dvec3(2.0, 1.0, 3.0), 170.0);
	for (size_t pairCount : {(size_t)4, (size_t)6, pairs.size()})
	{
		const std::vector<StencilPointPair> used(pairs.end() - pairCount, pairs.end());
		const StencilPoseResult result= solver.solvePoints(used, farAway, false);
		success&= UNIT_TEST_CHECK(result.status == eStencilPoseStatus::solved);
		success&= UNIT_TEST_CHECK(get_position_error(result.modelToWorld, truth) < 1e-4);
		success&= UNIT_TEST_CHECK(get_rotation_error_degrees(result.modelToWorld, truth) < 0.05);
		success&= UNIT_TEST_CHECK(result.pairErrors.size() == pairCount);
		success&= UNIT_TEST_CHECK(result.meanPairError < 0.01);
	}

	const std::vector<StencilPointPair> tooFew(pairs.begin(), pairs.begin() + 3);
	success&= UNIT_TEST_CHECK(solver.solvePoints(tooFew, truth, false).status == eStencilPoseStatus::notEnoughInput);

	UNIT_TEST_COMPLETE()
}

bool stencil_pose_test_more_points_beat_four()
{
	UNIT_TEST_BEGIN("eight noisy pairs beat the four pair solve")

	const StencilPoseCamera camera= make_test_camera();
	const StencilPoseSolver solver= make_desk_solver();
	const glm::dmat4 truth= make_pose(glm::dvec3(0.0, 0.0, 0.0), 10.0);
	const std::vector<StencilPointPair> exactPairs= make_pairs(camera, truth, get_desk_points());

	std::mt19937 random(7);
	std::normal_distribution<double> clickNoise(0.0, 2.0);
	std::vector<double> fourPairErrors, eightPairErrors, uprightErrors;
	for (int trial= 0; trial < 100; ++trial)
	{
		std::vector<StencilPointPair> pairs= exactPairs;
		for (StencilPointPair& pair : pairs)
		{
			pair.pixel+= glm::dvec2(clickNoise(random), clickNoise(random));
		}

		// A corner and a point along each axis, which is what the tool asked for
		glm::dmat4 fourPairPose(1.0);
		const bool bSolved=
			solve_with_pattern_transform(camera, {pairs[0], pairs[1], pairs[3], pairs[4]}, fourPairPose);
		fourPairErrors.push_back(bSolved ? get_worst_point_error(fourPairPose, truth) : 1.0);

		const StencilPoseResult eightPairs= solver.solvePoints(pairs, glm::dmat4(1.0), false);
		success&= UNIT_TEST_CHECK(eightPairs.status == eStencilPoseStatus::solved);
		eightPairErrors.push_back(get_worst_point_error(eightPairs.modelToWorld, truth));

		const StencilPoseResult upright= solver.solvePoints(pairs, glm::dmat4(1.0), true);
		success&= UNIT_TEST_CHECK(upright.status == eStencilPoseStatus::solved);
		uprightErrors.push_back(get_worst_point_error(upright.modelToWorld, truth));
	}

	const auto median= [](std::vector<double> values)
	{
		std::sort(values.begin(), values.end());
		return values[values.size() / 2];
	};
	fprintf(stdout, "      median worst corner error: four pairs %.1f mm, eight %.1f mm, eight upright %.1f mm\n",
			median(fourPairErrors) * 1000.0, median(eightPairErrors) * 1000.0, median(uprightErrors) * 1000.0);
	success&= UNIT_TEST_CHECK(median(eightPairErrors) < median(fourPairErrors) * 0.6);
	success&= UNIT_TEST_CHECK(median(uprightErrors) < median(eightPairErrors));

	UNIT_TEST_COMPLETE()
}

bool stencil_pose_test_bad_click_stands_out()
{
	UNIT_TEST_BEGIN("one bad click has the largest error")

	const StencilPoseSolver solver= make_desk_solver();
	const glm::dmat4 truth= make_pose(glm::dvec3(0.0, 0.0, 0.0), 10.0);
	const std::vector<StencilPointPair> exactPairs= make_pairs(make_test_camera(), truth, get_desk_points());

	for (size_t badIndex= 0; badIndex < exactPairs.size(); ++badIndex)
	{
		std::vector<StencilPointPair> pairs= exactPairs;
		pairs[badIndex].pixel+= glm::dvec2(30.0, -20.0);

		const StencilPoseResult result= solver.solvePoints(pairs, glm::dmat4(1.0), true);
		success&= UNIT_TEST_CHECK(result.status == eStencilPoseStatus::solved);
		if (result.pairErrors.size() != pairs.size())
		{
			success&= UNIT_TEST_CHECK(false);
			UNIT_TEST_COMPLETE()
		}
		const auto worst= std::max_element(result.pairErrors.begin(), result.pairErrors.end());
		success&= UNIT_TEST_CHECK((size_t)(worst - result.pairErrors.begin()) == badIndex);
	}

	UNIT_TEST_COMPLETE()
}

bool stencil_pose_test_upright_keeps_tilt()
{
	UNIT_TEST_BEGIN("upright keeps the model's tilt")

	const StencilPoseCamera camera= make_test_camera();
	const StencilPoseSolver solver= make_desk_solver();
	const glm::dvec3 up(0.0, 1.0, 0.0);

	for (double tilt : {0.0, 12.0})
	{
		const glm::dmat4 truth= make_pose(glm::dvec3(0.03, 0.02, -0.02), 130.0, tilt);
		const glm::dmat4 initial= make_pose(glm::dvec3(0.5, 0.3, -1.0), -60.0, tilt);
		const std::vector<StencilPointPair> exactPairs= make_pairs(camera, truth, get_desk_points());

		// Two pairs are enough when the tilt is known
		const StencilPoseResult twoPairs= solver.solvePoints({exactPairs[1], exactPairs[4]}, initial, true);
		success&= UNIT_TEST_CHECK(twoPairs.status == eStencilPoseStatus::solved);
		success&= UNIT_TEST_CHECK(twoPairs.meanPairError < 0.01);

		std::vector<StencilPointPair> noisyPairs= exactPairs;
		for (size_t i= 0; i < noisyPairs.size(); ++i)
		{
			noisyPairs[i].pixel+= glm::dvec2((i % 3) * 2.0 - 2.0, (i % 2) * 3.0 - 1.5);
		}
		for (const auto& pairs : {exactPairs, noisyPairs})
		{
			const StencilPoseResult result= solver.solvePoints(pairs, initial, true);
			success&= UNIT_TEST_CHECK(result.status == eStencilPoseStatus::solved);

			// The model sees world up in the same direction before and after
			const glm::dvec3 upBefore= glm::transpose(glm::dmat3(initial)) * up;
			const glm::dvec3 upAfter= glm::transpose(glm::dmat3(result.modelToWorld)) * up;
			success&= UNIT_TEST_CHECK(glm::length(upBefore - upAfter) < 1e-9);
			success&= UNIT_TEST_CHECK(get_rotation_error_degrees(result.modelToWorld, truth) < 2.0);
		}
	}

	UNIT_TEST_COMPLETE()
}

bool stencil_pose_test_points_in_a_line()
{
	UNIT_TEST_BEGIN("pairs along one line are undetermined")

	const StencilPoseSolver solver= make_desk_solver();
	const glm::dmat4 truth= make_pose(glm::dvec3(0.0), 10.0);
	const std::vector<StencilPointPair> pairs= make_pairs(make_test_camera(), truth,
														  {glm::dvec3(-0.12, 0.11, 0.05), glm::dvec3(-0.04, 0.11, 0.05),
														   glm::dvec3(0.04, 0.11, 0.05), glm::dvec3(0.12, 0.11, 0.05)});

	const StencilPoseResult result= solver.solvePoints(pairs, truth, false);
	success&= UNIT_TEST_CHECK(result.status == eStencilPoseStatus::undetermined);
	success&= UNIT_TEST_CHECK(result.modelToWorld == truth);

	UNIT_TEST_COMPLETE()
}

bool stencil_pose_test_outline_recovers_pose()
{
	UNIT_TEST_BEGIN("the outline refine recovers a displaced pose")

	const StencilPoseCamera camera= make_test_camera();
	const StencilPoseSolver solver= make_desk_solver();
	const glm::dmat4 truth= make_pose(glm::dvec3(0.01, 0.0, -0.01), 10.0);

	const std::vector<StencilOutline> wholeOutline= make_desk_outlines(camera, truth);
	// The left panel and the left end of the top are behind something
	const std::vector<StencilOutline> partOutline= {
		{wholeOutline[0].begin() + 2, wholeOutline[0].end()}, wholeOutline[1], wholeOutline[3]};

	double worstWhole= 0.0, worstPart= 0.0;
	for (int direction= 0; direction < 8; ++direction)
	{
		const double angle= glm::radians(direction * 45.0);
		const double turn= (direction % 2) ? 5.0 : -5.0;
		const glm::dvec3 offset(0.01 * std::cos(angle), 0.0, 0.01 * std::sin(angle));
		const glm::dmat4 initial= make_pose(glm::dvec3(truth[3]) + offset, 10.0 + turn);

		const StencilPoseResult whole= solver.refineOutline(wholeOutline, {}, initial, true);
		success&= UNIT_TEST_CHECK(whole.status == eStencilPoseStatus::solved);
		success&= UNIT_TEST_CHECK(whole.meanOutlineError < 0.5);
		worstWhole= std::max(worstWhole, get_worst_point_error(whole.modelToWorld, truth));

		const StencilPoseResult part= solver.refineOutline(partOutline, {}, initial, true);
		success&= UNIT_TEST_CHECK(part.status == eStencilPoseStatus::solved);
		worstPart= std::max(worstPart, get_worst_point_error(part.modelToWorld, truth));
	}
	fprintf(stdout, "      worst corner error: whole outline %.2f mm, part %.2f mm\n", worstWhole * 1000.0,
			worstPart * 1000.0);
	success&= UNIT_TEST_CHECK(worstWhole < 0.001);
	success&= UNIT_TEST_CHECK(worstPart < 0.001);

	UNIT_TEST_COMPLETE()
}

bool stencil_pose_test_outline_with_hand_error()
{
	UNIT_TEST_BEGIN("a hand traced outline improves a rough pose")

	const StencilPoseCamera camera= make_test_camera();
	const StencilPoseSolver solver= make_desk_solver();
	const glm::dmat4 truth= make_pose(glm::dvec3(0.0), 10.0);
	const glm::dmat4 initial= make_pose(glm::dvec3(0.008, 0.004, -0.006), 6.0, 2.0);

	std::mt19937 random(11);
	std::normal_distribution<double> traceNoise(0.0, 1.5);
	std::vector<double> errors;
	for (int trial= 0; trial < 10; ++trial)
	{
		std::vector<StencilOutline> outlines= make_desk_outlines(camera, truth);
		for (StencilOutline& outline : outlines)
		{
			for (glm::dvec2& pixel : outline)
			{
				pixel+= glm::dvec2(traceNoise(random), traceNoise(random));
			}
		}

		const StencilPoseResult result= solver.refineOutline(outlines, {}, initial, false);
		success&= UNIT_TEST_CHECK(result.status == eStencilPoseStatus::solved);
		errors.push_back(get_worst_point_error(result.modelToWorld, truth));
	}
	std::sort(errors.begin(), errors.end());
	fprintf(stdout, "      worst corner error: %.1f mm before, %.1f mm after (median)\n",
			get_worst_point_error(initial, truth) * 1000.0, errors[errors.size() / 2] * 1000.0);
	success&= UNIT_TEST_CHECK(errors[errors.size() / 2] < 0.004);

	UNIT_TEST_COMPLETE()
}

bool stencil_pose_test_bad_line_keeps_good_pose()
{
	UNIT_TEST_BEGIN("a line that fits no edge doesn't lose a good pose")

	const StencilPoseCamera camera= make_test_camera();
	const StencilPoseSolver solver= make_desk_solver();
	const glm::dmat4 truth= make_pose(glm::dvec3(0.0), 20.0);

	// Lines traced inside the front of the desk, where the model has no edge
	std::vector<StencilOutline> outlines= make_desk_outlines(camera, truth);
	const auto project= [&](const glm::dvec3& point)
	{ return project_point(camera, glm::dvec3(truth * glm::dvec4(point, 1.0))); };
	outlines.push_back({project(glm::dvec3(-0.09, 0.02, 0.05)), project(glm::dvec3(-0.09, 0.08, 0.05))});
	outlines.push_back({project(glm::dvec3(0.09, 0.02, 0.05)), project(glm::dvec3(0.09, 0.08, 0.05))});

	const StencilPoseResult result= solver.refineOutline(outlines, {}, truth, true);
	success&= UNIT_TEST_CHECK(result.status == eStencilPoseStatus::solved);
	fprintf(stdout, "      worst corner error: %.1f mm\n", get_worst_point_error(result.modelToWorld, truth) * 1000.0);
	success&= UNIT_TEST_CHECK(get_worst_point_error(result.modelToWorld, truth) < 0.004);

	UNIT_TEST_COMPLETE()
}

bool stencil_pose_test_single_line_is_undetermined()
{
	UNIT_TEST_BEGIN("a single straight line is undetermined")

	const StencilPoseCamera camera= make_test_camera();
	const StencilPoseSolver solver= make_desk_solver();
	const glm::dmat4 truth= make_pose(glm::dvec3(0.0), 10.0);
	const auto project= [&](const glm::dvec3& point)
	{ return project_point(camera, glm::dvec3(truth * glm::dvec4(point, 1.0))); };

	const StencilOutline line= {project(glm::dvec3(-0.08, 0.11, 0.05)), project(glm::dvec3(0.08, 0.11, 0.05))};
	const StencilPoseResult alone= solver.refineOutline({line}, {}, truth, true);
	success&= UNIT_TEST_CHECK(alone.status == eStencilPoseStatus::undetermined);
	success&= UNIT_TEST_CHECK(alone.modelToWorld == truth);

	// Clicked corners take away the motions the line leaves free
	const std::vector<glm::dvec3> points= get_desk_points();
	const StencilPoseResult withPairs=
		solver.refineOutline({line}, make_pairs(camera, truth, {points[1], points[2], points[4]}), truth, true);
	success&= UNIT_TEST_CHECK(withPairs.status == eStencilPoseStatus::solved);
	success&= UNIT_TEST_CHECK(get_worst_point_error(withPairs.modelToWorld, truth) < 0.001);

	// A line nowhere near the model
	const StencilPoseResult away=
		solver.refineOutline({{glm::dvec2(5.0, 5.0), glm::dvec2(90.0, 5.0)}}, {}, truth, true);
	success&= UNIT_TEST_CHECK(away.status == eStencilPoseStatus::noFit);

	success&= UNIT_TEST_CHECK(solver.refineOutline({}, {}, truth, true).status == eStencilPoseStatus::notEnoughInput);

	UNIT_TEST_COMPLETE()
}

bool stencil_pose_test_hidden_edges_are_left_out()
{
	UNIT_TEST_BEGIN("edges behind the model are left out")

	StencilPoseCamera camera= make_test_camera();
	camera.cameraToWorld= glm::translate(glm::dmat4(1.0), glm::dvec3(0.0, 0.0, 1.0));
	TriangleMesh mesh;
	append_box(glm::vec3(-0.1f), glm::vec3(0.1f), mesh);

	StencilPoseSolver solver;
	solver.setCamera(camera);
	success&= UNIT_TEST_CHECK(solver.setMesh(mesh));

	// Face on, only the front square shows: the back is behind it and smaller in the picture
	const std::vector<StencilEdgeSegment> segments= solver.computeVisibleEdges(glm::dmat4(1.0));
	success&= UNIT_TEST_CHECK(segments.size() == 4);
	const double halfWidth= camera.intrinsics.fx * 0.1 / 0.9;
	const double halfHeight= camera.intrinsics.fy * 0.1 / 0.9;
	for (const StencilEdgeSegment& segment : segments)
	{
		for (const glm::dvec2& end : {segment.start, segment.end})
		{
			success&= UNIT_TEST_CHECK(std::abs(std::abs(end.x - camera.intrinsics.cx) - halfWidth) < 0.1);
			success&= UNIT_TEST_CHECK(std::abs(std::abs(end.y - camera.intrinsics.cy) - halfHeight) < 0.1);
		}
	}

	UNIT_TEST_COMPLETE()
}

// ---- Test Suite ----

bool run_stencil_pose_solver_unit_tests()
{
	UNIT_TEST_MODULE_BEGIN("stencil_pose_solver")
	UNIT_TEST_MODULE_CALL_TEST(stencil_pose_test_exact_points);
	UNIT_TEST_MODULE_CALL_TEST(stencil_pose_test_more_points_beat_four);
	UNIT_TEST_MODULE_CALL_TEST(stencil_pose_test_bad_click_stands_out);
	UNIT_TEST_MODULE_CALL_TEST(stencil_pose_test_upright_keeps_tilt);
	UNIT_TEST_MODULE_CALL_TEST(stencil_pose_test_points_in_a_line);
	UNIT_TEST_MODULE_CALL_TEST(stencil_pose_test_outline_recovers_pose);
	UNIT_TEST_MODULE_CALL_TEST(stencil_pose_test_outline_with_hand_error);
	UNIT_TEST_MODULE_CALL_TEST(stencil_pose_test_bad_line_keeps_good_pose);
	UNIT_TEST_MODULE_CALL_TEST(stencil_pose_test_single_line_is_undetermined);
	UNIT_TEST_MODULE_CALL_TEST(stencil_pose_test_hidden_edges_are_left_out);
	UNIT_TEST_MODULE_END()
}
