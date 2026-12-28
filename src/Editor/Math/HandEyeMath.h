// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

// -- includes -----
#include "CameraMath.h"
#include "OpenCVFwd.h"

#include "glm/ext/matrix_double4x4.hpp"

#include <vector>

// The fewest samples a hand-eye solve is attempted with, before or after outlier rejection
static constexpr int k_handEyeMinSampleCount= 6;
// The smallest rotation coverage a solve is attempted with (see computeHandEyeRotationCoverageDegrees)
static constexpr double k_handEyeMinRotationCoverageDegrees= 15.0;

// One view of a stationary calibration pattern from a tracked camera rig
struct HandEyeSample
{
	// The camera's tracking puck pose in VR tracking space
	glm::dmat4 cameraPuckXform_VRSpace= glm::dmat4(1.0);
	// The pattern's pose in aperture space (meters), as the pattern finder estimates it
	glm::dmat4 apertureToPatternXform= glm::dmat4(1.0);
	// Matched one to one: undistorted image points in pixels, and the same
	// corners' pattern points in the pattern's own frame, in meters
	t_opencv_point2d_list imagePoints;
	t_opengl_point3d_list patternPoints;
};

enum class eHandEyeSolveStatus : int
{
	success,
	tooFewSamples,
	insufficientRotation,
	solveFailed,
};

struct HandEyeSolveResults
{
	// The aperture's pose relative to the camera puck
	glm::dmat4 cameraPuckToApertureXform= glm::dmat4(1.0);
	// The stationary pattern's pose in VR tracking space
	glm::dmat4 patternXform_VRSpace= glm::dmat4(1.0);
	// Reprojection error of the closed-form solve the refinement started from
	double seedRmsReprojectionErrorPixels= 0.0;
	// Reprojection error of the refined solve, over the samples it kept
	double rmsReprojectionErrorPixels= 0.0;
	double rotationCoverageDegrees= 0.0;
	// One entry per input sample, in input order
	std::vector<double> sampleRmsErrorPixels;
	std::vector<bool> sampleRejected;
	eHandEyeSolveStatus status= eHandEyeSolveStatus::solveFailed;
	bool bIsValid= false;
};

// How far the puck rotations between samples spread about their second strongest axis,
// as a root mean square angle in degrees. The puck-to-aperture translation is only
// solvable when the rig has rotated about at least two non-parallel axes, so rotation
// about a single axis scores 0 however wide it is.
double computeHandEyeRotationCoverageDegrees(const std::vector<HandEyeSample>& samples);

// Projects pattern points through a pattern pose in aperture space to undistorted
// image points in pixels, origin at the top left. False if a point is not in front
// of the camera.
bool projectPatternPointsToPixels(const struct MikanMonoIntrinsics& intrinsics,
								  const glm::dmat4& apertureToPatternXform, const t_opengl_point3d_list& patternPoints,
								  t_opencv_point2d_list& outImagePoints);

// Solves the camera puck to aperture transform from views of a stationary pattern,
// with the pattern's pose in VR tracking space as a second unknown. Every sample
// satisfies cameraPuckXform_VRSpace * cameraPuckToApertureXform * apertureToPatternXform
// = patternXform_VRSpace. A closed-form hand-eye solve seeds a fit that minimizes
// the reprojection error of every pattern point, and samples that fit far worse
// than the rest (a bumped pattern, a tracking glitch) are dropped before a refit.
bool computeHandEyeCameraPuckToApertureXform(const struct MikanMonoIntrinsics& intrinsics,
											 const std::vector<HandEyeSample>& samples,
											 HandEyeSolveResults& outResults);
