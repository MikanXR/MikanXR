#include "CalibrationPatternFinder_Charuco.h"
#include "CalibrationRenderHelpers.h"
#include "CameraComponent.h"
#include "CameraMath.h"
#include "Colors.h"
#include "IEditorWindow.h"
#include "MarkerObjectSystem.h"
#include "MathOpenCV.h"
#include "MathUtility.h"
#include "MathTypeConversion.h"
#include "MikanTextRenderer.h"
#include "ProjectManager.h"
#include "StageComponent.h"
#include "TextStyle.h"
#include "VideoFrameDistortionView.h"

#include <algorithm>
#include <cmath>

#include "opencv2/opencv.hpp"
#include "opencv2/calib3d/calib3d.hpp"
#include "opencv2/objdetect/aruco_detector.hpp"
#include "opencv2/objdetect/charuco_detector.hpp"

//-- CharucoBoardData -----
class CharucoBoardData
{
public:
	CharucoBoardData()= default;

	int rows= 0;
	int cols= 0;
	float squareLengthMM= 0.f;
	float markerLengthMM= 0.f;

	cv::Ptr<cv::aruco::CharucoDetector> detector;
	t_opencv_point2d_list charucoCorners;
	std::vector<int> charucoIds;
	std::vector<t_opencv_point2d_list> markerCorners;
	std::vector<int> markerVisibleIds;
};

//-- helpers -----
void buildCharucoBoardGeometry(int charucoRows, int charucoCols, float charucoSquareLengthMM,
							   OpenCVCalibrationGeometry& outLensCalibrationGeometry,
							   OpenCVCalibrationGeometry& outSolvePnPGeometry,
							   OpenGLCalibrationGeometry& outOpenGLSolvePnPGeometry)
{
	outLensCalibrationGeometry.points.clear();
	outSolvePnPGeometry.points.clear();
	outOpenGLSolvePnPGeometry.points.clear();

	const int cornerRows= charucoRows - 1;
	const int cornerCols= charucoCols - 1;

	for (int row= 0; row < cornerRows; ++row)
	{
		for (int col= 0; col < cornerCols; ++col)
		{
			// Solve PnP points are on the XZ Plane
			cv::Point3f openCVSolvePnPPoint(float(col) * charucoSquareLengthMM, 0.f,
											-float(row) * charucoSquareLengthMM);
			// Lens calibration points are on the XY Plane
			cv::Point3f openCVLensCalibrationPoint(float(col) * charucoSquareLengthMM,
												   float(row) * charucoSquareLengthMM, 0.f);

			// OpenCV -> OpenGL coordinate system transform
			// Rendering world units in meters, not mm
			glm::vec3 openGLPoint(openCVSolvePnPPoint.x * k_millimeters_to_meters,
								  -openCVSolvePnPPoint.y * k_millimeters_to_meters,
								  -openCVSolvePnPPoint.z * k_millimeters_to_meters);

			outLensCalibrationGeometry.points.push_back(openCVLensCalibrationPoint);
			outSolvePnPGeometry.points.push_back(openCVSolvePnPPoint);
			outOpenGLSolvePnPGeometry.points.push_back(openGLPoint);
		}
	}
}

bool isCharucoCornerSetUsable(const t_opencv_pointID_list& cornerIDs, int cornerRows, int cornerCols,
							  int minCornerCount)
{
	const int cornerCount= cornerRows * cornerCols;
	const int foundCount= (int)cornerIDs.size();
	if (foundCount == 0 || foundCount < minCornerCount)
		return false;
	if (foundCount >= cornerCount)
		return true;

	// Corner ids run along each row in turn
	int minRow= cornerRows, maxRow= -1, minCol= cornerCols, maxCol= -1;
	for (int cornerID : cornerIDs)
	{
		const int row= cornerID / cornerCols;
		const int col= cornerID % cornerCols;

		minRow= std::min(minRow, row);
		maxRow= std::max(maxRow, row);
		minCol= std::min(minCol, col);
		maxCol= std::max(maxCol, col);
	}

	return 2 * (maxRow - minRow + 1) >= cornerRows && 2 * (maxCol - minCol + 1) >= cornerCols;
}

//-- CalibrationPatternFinder_Charuco -----
CalibrationPatternFinder_Charuco::CalibrationPatternFinder_Charuco(VideoFrameDistortionView* distortionView,
																   int charucoRows, int charucoCols,
																   float charucoSquareLengthMM,
																   float charucoMarkerLengthMM,
																   eCharucoDictionaryType charucoDictionaryType)
	: CalibrationPatternFinder(distortionView)
	, m_markerData(new CharucoBoardData())
{
	buildCharucoBoardGeometry(charucoRows, charucoCols, charucoSquareLengthMM, m_opencvLensCalibrationGeometry,
							  m_opencvSolvePnPGeometry, m_openglSolvePnPGeometry);
	m_minCornerCount= (charucoRows - 1) * (charucoCols - 1);

	ArucoDictionaryPtr dictionary= getArucoDictionary(charucoDictionaryType);
	cv::aruco::CharucoBoard board(cv::Size(charucoCols, charucoRows), charucoSquareLengthMM * k_millimeters_to_meters,
								  charucoMarkerLengthMM * k_millimeters_to_meters, *dictionary.get());
	m_markerData->detector= cv::makePtr<cv::aruco::CharucoDetector>(board);
	m_markerData->rows= charucoRows;
	m_markerData->cols= charucoCols;
	m_markerData->squareLengthMM= charucoSquareLengthMM;
	m_markerData->markerLengthMM= charucoMarkerLengthMM;
}

CalibrationPatternFinder_Charuco::~CalibrationPatternFinder_Charuco() { delete m_markerData; }

CalibrationPatternFinder_Charuco* CalibrationPatternFinder_Charuco::createFromMarkerSettings(
	VideoFrameDistortionView* distortionView, const MarkerObjectSystemDefinition& markerSettings)
{
	return new CalibrationPatternFinder_Charuco(
		distortionView, markerSettings.getCharucoRows(), markerSettings.getCharucoCols(),
		markerSettings.getCharucoSquareLengthMM(), markerSettings.getCharucoMarkerLengthMM(),
		markerSettings.getCharucoDictionaryType());
}

CalibrationPatternFinder_Charuco* CalibrationPatternFinder_Charuco::createForCamera(
	CameraComponentConstPtr cameraComponent, VideoFrameDistortionView* distortionView)
{
	StageComponentConstPtr ownerStage= cameraComponent->getOwnerStageComponent();
	assert(ownerStage != nullptr);
	IEditorWindow* ownerWindow= ownerStage->getOwnerEditorWindow();
	assert(ownerWindow != nullptr);
	MarkerObjectSystemPtr markerSystem= ownerWindow->getProjectManager()->getSystemOfType<MarkerObjectSystem>();

	return createFromMarkerSettings(distortionView, *markerSystem->getTypedDefinitionConst());
}

int CalibrationPatternFinder_Charuco::getCornerCount() const
{
	return (m_markerData->cols - 1) * (m_markerData->rows - 1);
}

int CalibrationPatternFinder_Charuco::getLastDetectedCornerCount() const
{
	return (int)m_markerData->charucoCorners.size();
}

void CalibrationPatternFinder_Charuco::setMinCornerCount(int minCornerCount)
{
	m_minCornerCount= std::clamp(minCornerCount, 1, getCornerCount());
}

void CalibrationPatternFinder_Charuco::acceptPartialBoards()
{
	setMinCornerCount((int)std::ceil(k_partialBoardMinCornerFraction * (float)getCornerCount()));
}

bool CalibrationPatternFinder_Charuco::findNewCalibrationPattern(const float minSeperationDist)
{
	// Clear out the previous images points
	bool bImagePointsValid= false;
	m_currentImagePoints.clear();

	// Fetch the source image buffer we are searching for the pattern in
	cv::Mat* gsSourceBuffer= getGrayscaleVideoFrameInput();
	if (gsSourceBuffer == nullptr)
		return false;

	// Find Charuco marker corners in the source image
	m_markerData->markerCorners.clear();
	m_markerData->markerVisibleIds.clear();
	m_markerData->detector->detectBoard(*gsSourceBuffer, m_markerData->charucoCorners, m_markerData->charucoIds,
										m_markerData->markerCorners, m_markerData->markerVisibleIds);
	const bool bFoundMarkers= m_markerData->markerVisibleIds.size() > 0;

	if (bFoundMarkers)
	{
		// Remember the last valid captured points
		m_currentImagePoints= m_markerData->charucoCorners;

		// Take the corners when there are enough of them, spread widely enough
		if (isCharucoCornerSetUsable(m_markerData->charucoIds, m_markerData->rows - 1, m_markerData->cols - 1,
									 m_minCornerCount))
		{
			// If there was a prior image point set,
			// see if this new set is far enough away to be considered unique
			if (m_lastValidImagePoints.size() > 0 && minSeperationDist > 0.f)
			{
				// Only a corner found in both sets can be compared
				float errorSum= 0.f;
				int sharedCornerCount= 0;
				for (size_t cornerIndex= 0; cornerIndex < m_markerData->charucoIds.size(); ++cornerIndex)
				{
					const auto lastIt= std::find(m_lastValidImagePointIDs.begin(), m_lastValidImagePointIDs.end(),
												 m_markerData->charucoIds[cornerIndex]);
					if (lastIt == m_lastValidImagePointIDs.end())
						continue;

					const size_t lastIndex= (size_t)std::distance(m_lastValidImagePointIDs.begin(), lastIt);

					errorSum+= (float)cv::norm(m_currentImagePoints[cornerIndex] - m_lastValidImagePoints[lastIndex]);
					sharedCornerCount++;
				}

				bImagePointsValid= sharedCornerCount == 0 || errorSum >= (float)sharedCornerCount * minSeperationDist;
			}
			else
			{
				// We don't have previous capture.
				bImagePointsValid= true;
			}
		}
	}

	// Re-clear out the image points if we decided the latest captured onces are invalid
	if (!bImagePointsValid)
	{
		m_currentImagePoints.clear();
	}

	return bImagePointsValid;
}

bool CalibrationPatternFinder_Charuco::fetchLastFoundCalibrationPattern(t_opencv_point2d_list& outImagePoints,
																		t_opencv_pointID_list& outImagePointIDs,
																		cv::Point2f outBoundingQuad[4])
{
	// If it's a valid new location, append it to the board list
	if (areCurrentImagePointsValid())
	{
		// The number of corners in a row is one less than the number of squares
		const int cornerCols= m_markerData->cols - 1;
		const int cornerCount= (int)m_currentImagePoints.size();

		// Keep track of the corners of all of the chessboards we sample
		if (cornerCount == getCornerCount())
		{
			outBoundingQuad[0]= m_currentImagePoints[0];
			outBoundingQuad[1]= m_currentImagePoints[cornerCols - 1];
			outBoundingQuad[2]= m_currentImagePoints[cornerCount - 1];
			outBoundingQuad[3]= m_currentImagePoints[cornerCount - cornerCols];
		}
		else
		{
			// A board seen in part has no fixed corner points, so bound the points it does have
			cv::minAreaRect(m_currentImagePoints).points(outBoundingQuad);
		}

		outImagePoints.clear();
		for (const auto& imagePoint : m_currentImagePoints)
		{
			outImagePoints.push_back(imagePoint);
		}

		outImagePointIDs= m_markerData->charucoIds;

		// Remember the last valid captured points
		m_lastValidImagePoints= m_currentImagePoints;
		m_lastValidImagePointIDs= m_markerData->charucoIds;

		return true;
	}

	return false;
}

void CalibrationPatternFinder_Charuco::renderCalibrationPattern2D() const
{
	IMkGraphicsContext* graphicsContext= getDistortionView()->getGraphicsContext();

	// The base draw joins the corners in order, which only reads as a board when all of them
	// are there. A board seen in part shows the corners it has as points.
	if ((int)m_currentImagePoints.size() == getCornerCount())
	{
		CalibrationPatternFinder::renderCalibrationPattern2D();
	}
	else if (areCurrentImagePointsValid())
	{
		std::vector<glm::vec3> cornerPoints;
		for (const cv::Point2f& imagePoint : m_currentImagePoints)
			cornerPoints.push_back(glm::vec3(imagePoint.x, imagePoint.y, 0.f));

		drawPointList2d(graphicsContext, getFrameWidth(), getFrameHeight(), cornerPoints.data(),
						(int)cornerPoints.size(), Colors::Yellow, 4.f);
	}

	// Draw the marker corners, if any
	TextStyle style= getDefaultTextStyle();
	style.horizontalAlignment= eHorizontalTextAlignment::Middle;
	style.verticalAlignment= eVerticalTextAlignment::Middle;
	style.color= Colors::Yellow;

	static int debugDrawIndex= -1;

	for (int quadIndex= 0; quadIndex < m_markerData->markerCorners.size(); quadIndex++)
	{
		if (debugDrawIndex != -1 && debugDrawIndex != quadIndex)
			continue;

		const t_opencv_point2d_list& corners= m_markerData->markerCorners[quadIndex];

		drawQuadList2d(graphicsContext, getFrameWidth(), getFrameHeight(),
					   (float*)corners.data(), // cv::point2f is just two floats
					   (int)corners.size(), Colors::Yellow);

		if (quadIndex < m_markerData->markerVisibleIds.size())
		{
			int markerId= m_markerData->markerVisibleIds[quadIndex];

			cv::Point2f quadCenter;
			opencv_point2f_compute_average(corners, quadCenter);

			drawTextAtTrackerPosition(graphicsContext, style, getFrameWidth(), getFrameHeight(),
									  glm::vec2(quadCenter.x, quadCenter.y), L"%d", markerId);
		}
	}
}

void CalibrationPatternFinder_Charuco::renderSolvePnPPattern3D(const glm::mat4& xform) const
{
	CalibrationPatternFinder::renderSolvePnPPattern3D(xform);
}
