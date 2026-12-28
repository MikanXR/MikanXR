// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "CharucoPartialBoardTests.h"
#include "CalibrationPatternFinder_Charuco.h"
#include "CameraMath.h"
#include "MathTypeConversion.h"
#include "MikanVideoSourceTypes.h"
#include "unit_test.h"

#include "opencv2/opencv.hpp"
#include "opencv2/core/quaternion.hpp"
#include "opencv2/objdetect/charuco_detector.hpp"

#include <math.h>

// ---- Helpers ----

static const int k_boardRows= 8;
static const int k_boardCols= 11;
static const int k_cornerRows= k_boardRows - 1;
static const int k_cornerCols= k_boardCols - 1;
static const float k_squareLengthMM= 16.f;
static const float k_markerLengthMM= 12.f;
static const int k_frameWidth= 1280;
static const int k_frameHeight= 720;

static cv::aruco::CharucoBoard make_test_board()
{
	return cv::aruco::CharucoBoard(cv::Size(k_boardCols, k_boardRows), k_squareLengthMM * k_millimeters_to_meters,
								   k_markerLengthMM * k_millimeters_to_meters,
								   cv::aruco::getPredefinedDictionary(cv::aruco::DICT_6X6_250));
}

static MikanMonoIntrinsics make_test_intrinsics()
{
	MikanMonoIntrinsics intrinsics;
	createMonoIntrinsicsFromPinhole(k_frameWidth, k_frameHeight, 900.0, 900.0, 640.0, 360.0, intrinsics);

	return intrinsics;
}

// A camera frame holding the board on a gray table, as a camera half a meter away and
// tilted well off its normal sees it. The board's printed image is placed by projecting
// its outline through that pose, so the frame is one a real pinhole camera could take.
static cv::Mat make_oblique_board_frame()
{
	const int pixelsPerSquare= 100;
	cv::Mat boardImage;
	make_test_board().generateImage(cv::Size(k_boardCols * pixelsPerSquare, k_boardRows * pixelsPerSquare), boardImage);

	const float boardWidth= float(k_boardCols) * k_squareLengthMM * k_millimeters_to_meters;
	const float boardHeight= float(k_boardRows) * k_squareLengthMM * k_millimeters_to_meters;
	const std::vector<cv::Point3f> boardOutline= {
		{0.f, 0.f, 0.f}, {boardWidth, 0.f, 0.f}, {boardWidth, boardHeight, 0.f}, {0.f, boardHeight, 0.f}};
	const std::vector<cv::Point2f> boardImageCorners= {{0.f, 0.f},
													   {float(boardImage.cols), 0.f},
													   {float(boardImage.cols), float(boardImage.rows)},
													   {0.f, float(boardImage.rows)}};

	const cv::Vec3d rotationVector(-0.6, 0.35, 0.1);
	const cv::Vec3d translation(-0.11, -0.04, 0.42);
	std::vector<cv::Point2f> frameCorners;
	cv::projectPoints(boardOutline, rotationVector, translation,
					  MikanMatrix3d_to_cv_mat33d(make_test_intrinsics().undistorted_camera_matrix), cv::noArray(),
					  frameCorners);

	cv::Mat frame(k_frameHeight, k_frameWidth, CV_8UC1, cv::Scalar(128));
	cv::warpPerspective(boardImage, frame, cv::getPerspectiveTransform(boardImageCorners, frameCorners), frame.size(),
						cv::INTER_LINEAR, cv::BORDER_TRANSPARENT);

	return frame;
}

static void detect_corners(const cv::Mat& frame, t_opencv_point2d_list& outCorners, t_opencv_pointID_list& outCornerIDs)
{
	cv::aruco::CharucoDetector detector(make_test_board());
	std::vector<t_opencv_point2d_list> markerCorners;
	std::vector<int> markerIDs;
	detector.detectBoard(frame, outCorners, outCornerIDs, markerCorners, markerIDs);
}

// The board's pose from the corners found, each paired with its model point by id
static bool solve_board_pose(const t_opencv_point2d_list& corners, const t_opencv_pointID_list& cornerIDs,
							 cv::Quatd& outOrientation, cv::Vec3d& outPositionMM, double& outMeanError)
{
	OpenCVCalibrationGeometry lensGeometry, solvePnPGeometry;
	OpenGLCalibrationGeometry openGLGeometry;
	buildCharucoBoardGeometry(k_boardRows, k_boardCols, k_squareLengthMM, lensGeometry, solvePnPGeometry,
							  openGLGeometry);

	t_opencv_point3d_list objectPointsMM;
	if (!selectCalibrationGeometryPoints(solvePnPGeometry, cornerIDs, objectPointsMM))
		return false;

	return computeOpenCVCameraRelativePatternTransform(make_test_intrinsics(), corners, objectPointsMM, outOrientation,
													   outPositionMM, &outMeanError);
}

// ---- Test cases ----

bool charuco_partial_board_test_select_points_by_id()
{
	UNIT_TEST_BEGIN("point ids pick their model points from both layouts")

	OpenCVCalibrationGeometry lensGeometry, solvePnPGeometry;
	OpenGLCalibrationGeometry openGLGeometry;
	buildCharucoBoardGeometry(k_boardRows, k_boardCols, k_squareLengthMM, lensGeometry, solvePnPGeometry,
							  openGLGeometry);
	success&= UNIT_TEST_CHECK((int)solvePnPGeometry.points.size() == k_cornerRows * k_cornerCols);

	// The third corner of the second row, then the first corner of the board
	const t_opencv_pointID_list cornerIDs= {k_cornerCols + 2, 0};

	t_opencv_point3d_list objectPointsMM;
	success&= UNIT_TEST_CHECK(selectCalibrationGeometryPoints(solvePnPGeometry, cornerIDs, objectPointsMM));
	success&= UNIT_TEST_CHECK(objectPointsMM.size() == 2);
	success&= UNIT_TEST_CHECK(fabs(objectPointsMM[0].x - 2.f * k_squareLengthMM) < 1e-4f
							  && fabs(objectPointsMM[0].z + k_squareLengthMM) < 1e-4f);
	success&= UNIT_TEST_CHECK(fabs(objectPointsMM[1].x) < 1e-4f && fabs(objectPointsMM[1].z) < 1e-4f);

	t_opengl_point3d_list openGLPoints;
	success&= UNIT_TEST_CHECK(selectCalibrationGeometryPoints(openGLGeometry, cornerIDs, openGLPoints));
	success&= UNIT_TEST_CHECK(fabs(openGLPoints[0].x - 2.f * k_squareLengthMM * k_millimeters_to_meters) < 1e-6f
							  && fabs(openGLPoints[0].z - k_squareLengthMM * k_millimeters_to_meters) < 1e-6f);

	// An id the board does not have is refused
	success&= UNIT_TEST_CHECK(
		!selectCalibrationGeometryPoints(solvePnPGeometry, {k_cornerRows * k_cornerCols}, objectPointsMM));
	success&= UNIT_TEST_CHECK(!selectCalibrationGeometryPoints(solvePnPGeometry, {-1}, objectPointsMM));

	UNIT_TEST_COMPLETE()
}

bool charuco_partial_board_test_corner_set_rule()
{
	UNIT_TEST_BEGIN("too few corners or corners in one patch are refused")

	const int cornerCount= k_cornerRows * k_cornerCols;
	const int minCornerCount= 24;

	t_opencv_pointID_list allCorners;
	for (int cornerID= 0; cornerID < cornerCount; ++cornerID)
		allCorners.push_back(cornerID);

	// Every corner, under either rule
	success&= UNIT_TEST_CHECK(isCharucoCornerSetUsable(allCorners, k_cornerRows, k_cornerCols, cornerCount));
	success&= UNIT_TEST_CHECK(isCharucoCornerSetUsable(allCorners, k_cornerRows, k_cornerCols, minCornerCount));

	// One corner short of a rule that wants them all
	t_opencv_pointID_list oneMissing(allCorners.begin(), allCorners.end() - 1);
	success&= UNIT_TEST_CHECK(!isCharucoCornerSetUsable(oneMissing, k_cornerRows, k_cornerCols, cornerCount));
	success&= UNIT_TEST_CHECK(isCharucoCornerSetUsable(oneMissing, k_cornerRows, k_cornerCols, minCornerCount));

	// Thirty corners in the first three rows reach across the board but not down it
	t_opencv_pointID_list threeRows(allCorners.begin(), allCorners.begin() + 3 * k_cornerCols);
	success&= UNIT_TEST_CHECK(!isCharucoCornerSetUsable(threeRows, k_cornerRows, k_cornerCols, minCornerCount));

	// Twenty eight corners in the first four columns reach down the board but not across it
	t_opencv_pointID_list fourCols;
	for (int row= 0; row < k_cornerRows; ++row)
		for (int col= 0; col < 4; ++col)
			fourCols.push_back(row * k_cornerCols + col);
	success&= UNIT_TEST_CHECK(!isCharucoCornerSetUsable(fourCols, k_cornerRows, k_cornerCols, minCornerCount));

	// Every other corner reaches both ways
	t_opencv_pointID_list everyOther;
	for (int cornerID= 0; cornerID < cornerCount; cornerID+= 2)
		everyOther.push_back(cornerID);
	success&= UNIT_TEST_CHECK(isCharucoCornerSetUsable(everyOther, k_cornerRows, k_cornerCols, minCornerCount));

	success&= UNIT_TEST_CHECK(!isCharucoCornerSetUsable({}, k_cornerRows, k_cornerCols, 1));

	UNIT_TEST_COMPLETE()
}

// A board with part of it hidden has to give the pose the whole board gives, which it
// only does when each found corner is paired with its own model point
bool charuco_partial_board_test_occluded_pose()
{
	UNIT_TEST_BEGIN("a partly hidden board gives the whole board's pose")

	const cv::Mat frame= make_oblique_board_frame();

	t_opencv_point2d_list allCorners;
	t_opencv_pointID_list allCornerIDs;
	detect_corners(frame, allCorners, allCornerIDs);
	success&= UNIT_TEST_CHECK((int)allCorners.size() == k_cornerRows * k_cornerCols);

	// Something lying across one end of the board
	cv::Mat occludedFrame= frame.clone();
	cv::rectangle(occludedFrame, cv::Rect(0, 0, k_frameWidth * 2 / 5, k_frameHeight), cv::Scalar(128), cv::FILLED);

	t_opencv_point2d_list foundCorners;
	t_opencv_pointID_list foundCornerIDs;
	detect_corners(occludedFrame, foundCorners, foundCornerIDs);
	fprintf(stdout, "      corners found: %d whole, %d partly hidden\n", (int)allCorners.size(),
			(int)foundCorners.size());
	success&= UNIT_TEST_CHECK(foundCorners.size() < allCorners.size());
	success&= UNIT_TEST_CHECK(isCharucoCornerSetUsable(foundCornerIDs, k_cornerRows, k_cornerCols, 24));

	cv::Quatd wholeOrientation, partialOrientation;
	cv::Vec3d wholePositionMM, partialPositionMM;
	double wholeMeanError= 0.0, partialMeanError= 0.0;
	success&=
		UNIT_TEST_CHECK(solve_board_pose(allCorners, allCornerIDs, wholeOrientation, wholePositionMM, wholeMeanError));
	success&= UNIT_TEST_CHECK(
		solve_board_pose(foundCorners, foundCornerIDs, partialOrientation, partialPositionMM, partialMeanError));

	const double positionDifferenceMM= cv::norm(wholePositionMM - partialPositionMM);
	const double rotationDifferenceDegrees=
		2.0 * acos(fmin(fabs(wholeOrientation.dot(partialOrientation)), 1.0)) * 180.0 / CV_PI;
	fprintf(stdout, "      pose differs by %.2f mm and %.3f deg, mean error %.3f px whole and %.3f px partly hidden\n",
			positionDifferenceMM, rotationDifferenceDegrees, wholeMeanError, partialMeanError);

	success&= UNIT_TEST_CHECK(partialMeanError < 1.0);
	success&= UNIT_TEST_CHECK(positionDifferenceMM < 2.0);
	success&= UNIT_TEST_CHECK(rotationDifferenceDegrees < 0.5);

	UNIT_TEST_COMPLETE()
}

// ---- Module entry ----

bool run_charuco_partial_board_unit_tests()
{
	UNIT_TEST_MODULE_BEGIN("charuco_partial_board")
	UNIT_TEST_MODULE_CALL_TEST(charuco_partial_board_test_select_points_by_id);
	UNIT_TEST_MODULE_CALL_TEST(charuco_partial_board_test_corner_set_rule);
	UNIT_TEST_MODULE_CALL_TEST(charuco_partial_board_test_occluded_pose);
	UNIT_TEST_MODULE_END()
}
