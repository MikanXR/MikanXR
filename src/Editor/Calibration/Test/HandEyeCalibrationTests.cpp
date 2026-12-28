// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "HandEyeCalibrationTests.h"
#include "CameraMath.h"
#include "HandEyeMath.h"
#include "MathGLM.h"
#include "MathTypeConversion.h"
#include "MathUtility.h"
#include "MikanVideoSourceTypes.h"
#include "TestMonoLensHandEyeCalibrator.h"
#include "TestNoise.h"
#include "unit_test.h"

#include "opencv2/calib3d.hpp"
#include "opencv2/core/quaternion.hpp"

#include "glm/gtc/matrix_transform.hpp"
#include "glm/gtc/quaternion.hpp"

#include <algorithm>
#include <math.h>
#include <random>

// ---- Helpers ----

static const int k_boardCornerCols= 7;
static const int k_boardCornerRows= 5;
static const float k_boardSquareLengthMM= 40.f;

static MikanMonoIntrinsics make_test_intrinsics()
{
	MikanMonoIntrinsics intrinsics;
	createMonoIntrinsicsFromPinhole(1280, 720, 900.0, 900.0, 640.0, 360.0, intrinsics);

	return intrinsics;
}

// The corner layout a ChArUco finder solves poses against: on the XZ plane, in millimeters
static t_opencv_point3d_list make_opencv_board_points()
{
	t_opencv_point3d_list points;
	for (int row= 0; row < k_boardCornerRows; ++row)
	{
		for (int col= 0; col < k_boardCornerCols; ++col)
		{
			points.push_back(cv::Point3f(float(col) * k_boardSquareLengthMM, 0.f, -float(row) * k_boardSquareLengthMM));
		}
	}

	return points;
}

// The same corners as the finder hands them to the renderer: Y and Z negated, in meters
static t_opengl_point3d_list make_opengl_board_points()
{
	t_opengl_point3d_list points;
	for (const cv::Point3f& point : make_opencv_board_points())
	{
		points.push_back(glm::vec3(point.x * k_millimeters_to_meters, -point.y * k_millimeters_to_meters,
								   -point.z * k_millimeters_to_meters));
	}

	return points;
}

static glm::dvec3 get_board_center()
{
	return glm::dvec3(0.5 * double(k_boardCornerCols - 1) * k_boardSquareLengthMM * k_millimeters_to_meters, 0.0,
					  0.5 * double(k_boardCornerRows - 1) * k_boardSquareLengthMM * k_millimeters_to_meters);
}

static glm::dmat4 make_test_puck_to_aperture_xform()
{
	const glm::dmat4 rotation=
		glm::rotate(glm::dmat4(1.0), glm::radians(20.0), glm::normalize(glm::dvec3(0.3, 1.0, 0.2)));
	const glm::dmat4 translation= glm::translate(glm::dmat4(1.0), glm::dvec3(0.03, -0.08, 0.05));

	return translation * rotation;
}

// A board lying face up on a table somewhere in the tracking volume
static glm::dmat4 make_test_pattern_xform()
{
	const glm::dmat4 rotation= glm::rotate(glm::dmat4(1.0), glm::radians(35.0), glm::dvec3(0.0, 1.0, 0.0));
	const glm::dmat4 translation= glm::translate(glm::dmat4(1.0), glm::dvec3(0.4, 0.75, -1.2));

	return translation * rotation;
}

// An aperture pose in the pattern's frame that looks at the board center from above
static glm::dmat4 make_aperture_xform_PatternSpace(double azimuthDegrees, double elevationDegrees, double distance,
												   double rollDegrees)
{
	const double azimuth= glm::radians(azimuthDegrees);
	const double elevation= glm::radians(elevationDegrees);
	const glm::dvec3 center= get_board_center();
	const glm::dvec3 eye=
		center + distance * glm::dvec3(cos(elevation) * cos(azimuth), sin(elevation), cos(elevation) * sin(azimuth));

	const glm::dmat4 lookAtXform= glm::inverse(glm::lookAt(eye, center, glm::dvec3(0.0, 1.0, 0.0)));
	const glm::dmat4 roll= glm::rotate(glm::dmat4(1.0), glm::radians(rollDegrees), glm::dvec3(0.0, 0.0, 1.0));

	return lookAtXform * roll;
}

static HandEyeSample make_sample(const MikanMonoIntrinsics& intrinsics, const glm::dmat4& cameraPuckToApertureXform,
								 const glm::dmat4& patternXform_VRSpace, const glm::dmat4& apertureXform_PatternSpace)
{
	const glm::dmat4 apertureXform_VRSpace= patternXform_VRSpace * apertureXform_PatternSpace;

	HandEyeSample sample;
	sample.cameraPuckXform_VRSpace= apertureXform_VRSpace * glm::inverse(cameraPuckToApertureXform);
	sample.apertureToPatternXform= glm::inverse(apertureXform_PatternSpace);
	sample.patternPoints= make_opengl_board_points();
	projectPatternPointsToPixels(intrinsics, sample.apertureToPatternXform, sample.patternPoints, sample.imagePoints);

	return sample;
}

// Views spread over azimuth, elevation, distance, and roll
static std::vector<HandEyeSample> make_varied_samples(const MikanMonoIntrinsics& intrinsics, int sampleCount)
{
	const glm::dmat4 cameraPuckToApertureXform= make_test_puck_to_aperture_xform();
	const glm::dmat4 patternXform_VRSpace= make_test_pattern_xform();

	std::vector<HandEyeSample> samples;
	for (int i= 0; i < sampleCount; ++i)
	{
		const double azimuthDegrees= 20.0 + 23.0 * double(i);
		const double elevationDegrees= 35.0 + 10.0 * double(i % 4);
		const double distance= 0.6 + 0.08 * double(i % 5);
		const double rollDegrees= -30.0 + 15.0 * double(i % 5);

		samples.push_back(
			make_sample(intrinsics, cameraPuckToApertureXform, patternXform_VRSpace,
						make_aperture_xform_PatternSpace(azimuthDegrees, elevationDegrees, distance, rollDegrees)));
	}

	return samples;
}

static double get_translation_error(const glm::dmat4& a, const glm::dmat4& b)
{
	return glm::length(glm::dvec3(a[3]) - glm::dvec3(b[3]));
}

static double get_rotation_error_degrees(const glm::dmat4& a, const glm::dmat4& b)
{
	const glm::dquat relative= glm::quat_cast(glm::dmat3(glm::inverse(a) * b));

	return glm::degrees(2.0 * acos(fmin(fabs(relative.w), 1.0)));
}

static glm::dmat4 perturb_xform(const glm::dmat4& xform, std::mt19937& generator, double translationSigma,
								double rotationSigmaDegrees)
{
	// Each draw is its own statement, since the order arguments are evaluated in is unspecified
	glm::dvec3 axis;
	axis.x= sample_unit_normal(generator);
	axis.y= sample_unit_normal(generator);
	axis.z= sample_unit_normal(generator);
	axis= glm::normalize(axis);
	const double angle= glm::radians(rotationSigmaDegrees) * sample_unit_normal(generator);
	glm::dvec3 offset;
	offset.x= translationSigma * sample_unit_normal(generator);
	offset.y= translationSigma * sample_unit_normal(generator);
	offset.z= translationSigma * sample_unit_normal(generator);

	return glm::translate(glm::dmat4(1.0), offset) * xform * glm::rotate(glm::dmat4(1.0), angle, axis);
}

// ---- Test cases ----

// The pinhole projection of the renderer's point layout through an aperture space
// pose has to land on the pixels OpenCV projects its own layout and pose to
bool hand_eye_test_projection_round_trip()
{
	UNIT_TEST_BEGIN("projection matches OpenCV through the pose conversion")

	const MikanMonoIntrinsics intrinsics= make_test_intrinsics();

	// A board tilted toward a camera that sees it off center, in OpenCV camera space
	const cv::Quatd tilt= cv::Quatd::createFromAngleAxis(glm::radians(-70.0), cv::Vec3d(1.0, 0.0, 0.0));
	const cv::Quatd yaw= cv::Quatd::createFromAngleAxis(glm::radians(15.0), cv::Vec3d(0.0, 1.0, 0.0));
	const cv::Quatd orientation= yaw * tilt;
	const cv::Vec3d positionMM(-100.0, 50.0, 800.0);

	cv::Vec3d rotationVector;
	cv::Rodrigues(orientation.toRotMat3x3(), rotationVector);

	std::vector<cv::Point3d> opencvPoints;
	for (const cv::Point3f& point : make_opencv_board_points())
		opencvPoints.push_back(cv::Point3d(point.x, point.y, point.z));

	std::vector<cv::Point2d> expectedImagePoints;
	cv::projectPoints(opencvPoints, rotationVector, positionMM,
					  MikanMatrix3d_to_cv_mat33d(intrinsics.undistorted_camera_matrix), cv::noArray(),
					  expectedImagePoints);

	glm::dmat4 apertureToPatternXform;
	convertOpenCVCameraRelativePoseToGLMMat(orientation, positionMM, apertureToPatternXform);

	t_opencv_point2d_list imagePoints;
	success&= UNIT_TEST_CHECK(
		projectPatternPointsToPixels(intrinsics, apertureToPatternXform, make_opengl_board_points(), imagePoints));
	success&= UNIT_TEST_CHECK(imagePoints.size() == expectedImagePoints.size());

	double maxError= 0.0;
	for (size_t i= 0; i < imagePoints.size() && i < expectedImagePoints.size(); ++i)
	{
		maxError= fmax(maxError, fabs(imagePoints[i].x - expectedImagePoints[i].x));
		maxError= fmax(maxError, fabs(imagePoints[i].y - expectedImagePoints[i].y));
	}
	fprintf(stdout, "      max projection difference: %.6f px\n", maxError);
	success&= UNIT_TEST_CHECK(maxError < 0.01);

	UNIT_TEST_COMPLETE()
}

bool hand_eye_test_exact_recovery()
{
	UNIT_TEST_BEGIN("exact samples recover both transforms")

	const MikanMonoIntrinsics intrinsics= make_test_intrinsics();
	const std::vector<HandEyeSample> samples= make_varied_samples(intrinsics, 15);

	HandEyeSolveResults results;
	success&= UNIT_TEST_CHECK(computeHandEyeCameraPuckToApertureXform(intrinsics, samples, results));
	success&= UNIT_TEST_CHECK(results.status == eHandEyeSolveStatus::success);

	const double offsetError=
		get_translation_error(results.cameraPuckToApertureXform, make_test_puck_to_aperture_xform());
	const double offsetRotationError=
		get_rotation_error_degrees(results.cameraPuckToApertureXform, make_test_puck_to_aperture_xform());
	const double patternError= get_translation_error(results.patternXform_VRSpace, make_test_pattern_xform());
	fprintf(stdout, "      coverage %.1f deg, offset error %.2e m %.2e deg, pattern error %.2e m, rms %.2e px\n",
			results.rotationCoverageDegrees, offsetError, offsetRotationError, patternError,
			results.rmsReprojectionErrorPixels);

	// Image points are stored as floats, which bounds how exact the recovery can be
	success&= UNIT_TEST_CHECK(offsetError < 1e-6);
	success&= UNIT_TEST_CHECK(offsetRotationError < 1e-4);
	success&= UNIT_TEST_CHECK(patternError < 1e-6);
	success&= UNIT_TEST_CHECK(results.rmsReprojectionErrorPixels < 1e-3);

	UNIT_TEST_COMPLETE()
}

bool hand_eye_test_noisy_recovery()
{
	UNIT_TEST_BEGIN("noisy samples recover the offset within tolerance")

	const MikanMonoIntrinsics intrinsics= make_test_intrinsics();

	// One draw of the noise says little about the solver, so the bounds are on the
	// median and the worst of many draws
	const int k_noiseDrawCount= 200;
	std::vector<double> offsetErrors;
	std::vector<double> offsetRotationErrors;
	for (int drawIndex= 0; drawIndex < k_noiseDrawCount; ++drawIndex)
	{
		std::vector<HandEyeSample> samples= make_varied_samples(intrinsics, 15);

		// Tracker noise of a millimeter and a tenth of a degree, a pattern pose estimate
		// of similar quality, and a third of a pixel on each corner
		std::mt19937 generator(1234 + drawIndex);
		for (HandEyeSample& sample : samples)
		{
			sample.cameraPuckXform_VRSpace= perturb_xform(sample.cameraPuckXform_VRSpace, generator, 0.001, 0.1);
			sample.apertureToPatternXform= perturb_xform(sample.apertureToPatternXform, generator, 0.001, 0.1);
			for (cv::Point2f& imagePoint : sample.imagePoints)
			{
				imagePoint.x+= 0.3f * static_cast<float>(sample_unit_normal(generator));
				imagePoint.y+= 0.3f * static_cast<float>(sample_unit_normal(generator));
			}
		}

		HandEyeSolveResults results;
		success&= UNIT_TEST_CHECK(computeHandEyeCameraPuckToApertureXform(intrinsics, samples, results));
		success&= UNIT_TEST_CHECK(results.rmsReprojectionErrorPixels <= results.seedRmsReprojectionErrorPixels);

		offsetErrors.push_back(
			get_translation_error(results.cameraPuckToApertureXform, make_test_puck_to_aperture_xform()));
		offsetRotationErrors.push_back(
			get_rotation_error_degrees(results.cameraPuckToApertureXform, make_test_puck_to_aperture_xform()));
	}

	std::sort(offsetErrors.begin(), offsetErrors.end());
	std::sort(offsetRotationErrors.begin(), offsetRotationErrors.end());
	const double medianOffsetError= offsetErrors[k_noiseDrawCount / 2];
	const double medianOffsetRotationError= offsetRotationErrors[k_noiseDrawCount / 2];
	fprintf(stdout, "      offset error over %d noise draws: median %.2f mm %.3f deg, worst %.2f mm %.3f deg\n",
			k_noiseDrawCount, medianOffsetError * 1000.0, medianOffsetRotationError, offsetErrors.back() * 1000.0,
			offsetRotationErrors.back());

	// Every view looks at the board's center, so swinging the aperture about that point
	// barely moves the corners in the image. The error collects along that swing, which
	// is why it is several times what averaging the tracker noise alone would leave.
	success&= UNIT_TEST_CHECK(medianOffsetError < 0.004);
	success&= UNIT_TEST_CHECK(medianOffsetRotationError < 0.4);
	success&= UNIT_TEST_CHECK(offsetErrors.back() < 0.016);
	success&= UNIT_TEST_CHECK(offsetRotationErrors.back() < 1.5);

	UNIT_TEST_COMPLETE()
}

// A rig that only pans leaves the offset along the pan axis unsolvable
bool hand_eye_test_single_axis_rotation_refused()
{
	UNIT_TEST_BEGIN("rotation about one axis is refused")

	const MikanMonoIntrinsics intrinsics= make_test_intrinsics();
	const glm::dmat4 cameraPuckToApertureXform= make_test_puck_to_aperture_xform();
	const glm::dmat4 patternXform_VRSpace= make_test_pattern_xform();

	std::vector<HandEyeSample> samples;
	for (int i= 0; i < 12; ++i)
	{
		samples.push_back(make_sample(intrinsics, cameraPuckToApertureXform, patternXform_VRSpace,
									  make_aperture_xform_PatternSpace(15.0 * double(i), 45.0, 0.8, 0.0)));
	}

	const double coverageDegrees= computeHandEyeRotationCoverageDegrees(samples);
	fprintf(stdout, "      coverage %.2e deg\n", coverageDegrees);
	success&= UNIT_TEST_CHECK(coverageDegrees < 1e-3);

	HandEyeSolveResults results;
	success&= UNIT_TEST_CHECK(!computeHandEyeCameraPuckToApertureXform(intrinsics, samples, results));
	success&= UNIT_TEST_CHECK(results.status == eHandEyeSolveStatus::insufficientRotation);
	success&= UNIT_TEST_CHECK(!results.bIsValid);

	UNIT_TEST_COMPLETE()
}

bool hand_eye_test_too_few_samples_refused()
{
	UNIT_TEST_BEGIN("too few samples are refused")

	const MikanMonoIntrinsics intrinsics= make_test_intrinsics();
	const std::vector<HandEyeSample> samples= make_varied_samples(intrinsics, k_handEyeMinSampleCount - 1);

	HandEyeSolveResults results;
	success&= UNIT_TEST_CHECK(!computeHandEyeCameraPuckToApertureXform(intrinsics, samples, results));
	success&= UNIT_TEST_CHECK(results.status == eHandEyeSolveStatus::tooFewSamples);

	UNIT_TEST_COMPLETE()
}

// One sample taken after the board was bumped must not drag the solve with it
bool hand_eye_test_moved_pattern_rejected()
{
	UNIT_TEST_BEGIN("a sample of a moved pattern is rejected")

	const MikanMonoIntrinsics intrinsics= make_test_intrinsics();
	std::vector<HandEyeSample> samples= make_varied_samples(intrinsics, 15);

	const int movedIndex= 6;
	const glm::dmat4 movedPatternXform_VRSpace=
		glm::translate(glm::dmat4(1.0), glm::dvec3(0.05, 0.0, 0.03)) * make_test_pattern_xform();
	const glm::dmat4 apertureXform_VRSpace=
		samples[movedIndex].cameraPuckXform_VRSpace * make_test_puck_to_aperture_xform();
	samples[movedIndex].apertureToPatternXform= glm::inverse(apertureXform_VRSpace) * movedPatternXform_VRSpace;
	projectPatternPointsToPixels(intrinsics, samples[movedIndex].apertureToPatternXform,
								 samples[movedIndex].patternPoints, samples[movedIndex].imagePoints);

	HandEyeSolveResults results;
	success&= UNIT_TEST_CHECK(computeHandEyeCameraPuckToApertureXform(intrinsics, samples, results));

	int rejectedCount= 0;
	for (bool bRejected : results.sampleRejected)
		rejectedCount+= bRejected ? 1 : 0;

	const double offsetError=
		get_translation_error(results.cameraPuckToApertureXform, make_test_puck_to_aperture_xform());
	fprintf(stdout, "      rejected %d, offset error %.2e m, moved sample error %.1f px\n", rejectedCount, offsetError,
			results.sampleRmsErrorPixels[movedIndex]);

	success&= UNIT_TEST_CHECK(results.sampleRejected[movedIndex]);
	success&= UNIT_TEST_CHECK(rejectedCount == 1);
	success&= UNIT_TEST_CHECK(offsetError < 1e-5);

	UNIT_TEST_COMPLETE()
}

// A view is only kept once the rig has come to rest at an orientation not yet sampled
bool hand_eye_calibrator_test_capture_gates()
{
	UNIT_TEST_BEGIN("calibrator keeps only resting views at new orientations")

	const MikanMonoIntrinsics intrinsics= make_test_intrinsics();
	const std::vector<HandEyeSample> views= make_varied_samples(intrinsics, 2);
	TestMonoLensHandEyeCalibrator calibrator(intrinsics, 15);

	// Just arrived: not at rest yet
	calibrator.setView(views[0]);
	calibrator.setTimeSeconds(0.0);
	success&= UNIT_TEST_CHECK(calibrator.computeCalibrationSample());
	success&= UNIT_TEST_CHECK(calibrator.getCaptureHint() == eHandEyeCaptureHint::holdStill);
	calibrator.recordCalibrationSample();
	success&= UNIT_TEST_CHECK(calibrator.getCapturedSampleCount() == 0);

	// At rest for long enough, with tracking jitter inside the stillness bounds
	HandEyeSample jitteredView= views[0];
	jitteredView.cameraPuckXform_VRSpace=
		glm::translate(glm::dmat4(1.0), glm::dvec3(0.0005, 0.0, 0.0)) * views[0].cameraPuckXform_VRSpace;
	calibrator.setView(jitteredView);
	calibrator.setTimeSeconds(0.6);
	success&= UNIT_TEST_CHECK(calibrator.computeCalibrationSample());
	success&= UNIT_TEST_CHECK(calibrator.getCaptureHint() == eHandEyeCaptureHint::captured);
	calibrator.recordCalibrationSample();
	success&= UNIT_TEST_CHECK(calibrator.getCapturedSampleCount() == 1);

	// Still there: the same orientation is not sampled twice
	calibrator.setTimeSeconds(0.7);
	success&= UNIT_TEST_CHECK(calibrator.computeCalibrationSample());
	success&= UNIT_TEST_CHECK(calibrator.getCaptureHint() == eHandEyeCaptureHint::moveToNewAngle);
	calibrator.recordCalibrationSample();
	success&= UNIT_TEST_CHECK(calibrator.getCapturedSampleCount() == 1);

	// A new orientation, with the pattern out of view until the rig has settled
	calibrator.setView(views[1]);
	calibrator.setPatternVisible(false);
	calibrator.setTimeSeconds(1.0);
	success&= UNIT_TEST_CHECK(!calibrator.computeCalibrationSample());
	success&= UNIT_TEST_CHECK(calibrator.getCaptureHint() == eHandEyeCaptureHint::patternNotVisible);
	calibrator.recordCalibrationSample();
	success&= UNIT_TEST_CHECK(calibrator.getCapturedSampleCount() == 1);

	calibrator.setPatternVisible(true);
	calibrator.setTimeSeconds(1.6);
	success&= UNIT_TEST_CHECK(calibrator.computeCalibrationSample());
	success&= UNIT_TEST_CHECK(calibrator.getCaptureHint() == eHandEyeCaptureHint::captured);
	calibrator.recordCalibrationSample();
	success&= UNIT_TEST_CHECK(calibrator.getCapturedSampleCount() == 2);
	success&= UNIT_TEST_CHECK(!calibrator.hasFinishedSampling());

	UNIT_TEST_COMPLETE()
}

bool hand_eye_calibrator_test_capture_and_solve()
{
	UNIT_TEST_BEGIN("calibrator solves the offset from its captured views")

	const MikanMonoIntrinsics intrinsics= make_test_intrinsics();
	const std::vector<HandEyeSample> views= make_varied_samples(intrinsics, 15);
	TestMonoLensHandEyeCalibrator calibrator(intrinsics, (int)views.size());

	glm::mat4 unusedXform;
	success&= UNIT_TEST_CHECK(!calibrator.getLastCameraPuckToApertureXform(unusedXform));

	double timeSeconds= 0.0;
	for (const HandEyeSample& view : views)
	{
		// Arrive, then rest
		calibrator.setView(view);
		calibrator.setTimeSeconds(timeSeconds);
		calibrator.computeCalibrationSample();
		calibrator.recordCalibrationSample();

		timeSeconds+= 1.0;
		calibrator.setTimeSeconds(timeSeconds);
		calibrator.computeCalibrationSample();
		calibrator.recordCalibrationSample();
	}

	success&= UNIT_TEST_CHECK(calibrator.getCapturedSampleCount() == (int)views.size());
	success&= UNIT_TEST_CHECK(calibrator.hasFinishedSampling());

	MikanQuatd rotationOffset;
	MikanVector3d translationOffset;
	success&= UNIT_TEST_CHECK(calibrator.computeCameraPuckToApertureOffset(rotationOffset, translationOffset));

	const glm::dmat4 expectedXform= make_test_puck_to_aperture_xform();
	const glm::dquat expectedRotation= glm::quat_cast(glm::dmat3(expectedXform));
	const glm::dquat solvedRotation(rotationOffset.w, rotationOffset.x, rotationOffset.y, rotationOffset.z);
	success&= UNIT_TEST_CHECK(fabs(translationOffset.x - expectedXform[3].x) < 1e-6
							  && fabs(translationOffset.y - expectedXform[3].y) < 1e-6
							  && fabs(translationOffset.z - expectedXform[3].z) < 1e-6);
	success&= UNIT_TEST_CHECK(fabs(glm::dot(expectedRotation, solvedRotation)) > 1.0 - 1e-9);
	success&= UNIT_TEST_CHECK(calibrator.getLastCameraPuckToApertureXform(unusedXform));

	UNIT_TEST_COMPLETE()
}

// ---- Module entry ----

bool run_hand_eye_calibration_unit_tests()
{
	UNIT_TEST_MODULE_BEGIN("hand_eye_calibration")
	UNIT_TEST_MODULE_CALL_TEST(hand_eye_test_projection_round_trip);
	UNIT_TEST_MODULE_CALL_TEST(hand_eye_test_exact_recovery);
	UNIT_TEST_MODULE_CALL_TEST(hand_eye_test_noisy_recovery);
	UNIT_TEST_MODULE_CALL_TEST(hand_eye_test_single_axis_rotation_refused);
	UNIT_TEST_MODULE_CALL_TEST(hand_eye_test_too_few_samples_refused);
	UNIT_TEST_MODULE_CALL_TEST(hand_eye_test_moved_pattern_rejected);
	UNIT_TEST_MODULE_CALL_TEST(hand_eye_calibrator_test_capture_gates);
	UNIT_TEST_MODULE_CALL_TEST(hand_eye_calibrator_test_capture_and_solve);
	UNIT_TEST_MODULE_END()
}
