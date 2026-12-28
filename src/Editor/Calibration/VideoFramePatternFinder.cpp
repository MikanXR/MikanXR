// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "VideoFramePatternFinder.h"
#include "CalibrationPatternFinder_Aruco.h"
#include "CalibrationPatternFinder_Charuco.h"
#include "CalibrationRenderHelpers.h"
#include "CameraComponent.h"
#include "Colors.h"
#include "IEditorWindow.h"
#include "MarkerComponent.h"
#include "MarkerObjectSystem.h"
#include "MathOpenCV.h"
#include "MikanTextRenderer.h"
#include "ProjectManager.h"
#include "StageComponent.h"
#include "TextStyle.h"
#include "TrackingVolumeComponent.h"
#include "VideoFrameDistortionView.h"
#include "VideoSourceComponent.h"

#include <assert.h>
#include <vector>

#include "opencv2/core.hpp"

//-- helpers -----
static MarkerObjectSystemPtr getMarkerSystemForCamera(CameraComponentConstPtr cameraComponent)
{
	StageComponentConstPtr ownerStage= cameraComponent->getOwnerStageComponent();
	assert(ownerStage != nullptr);
	IEditorWindow* ownerWindow= ownerStage->getOwnerEditorWindow();
	assert(ownerWindow != nullptr);
	MarkerObjectSystemPtr markerSystem= ownerWindow->getProjectManager()->getSystemOfType<MarkerObjectSystem>();
	assert(markerSystem != nullptr);

	return markerSystem;
}

// Outlines each marker the detector found and writes its id at its center
static void drawDetectedMarkers(IMkGraphicsContext* graphicsContext, float frameWidth, float frameHeight,
								const std::vector<t_opencv_point2d_list>& markerCorners,
								const std::vector<int>& markerIds)
{
	TextStyle style= getDefaultTextStyle();
	style.horizontalAlignment= eHorizontalTextAlignment::Middle;
	style.verticalAlignment= eVerticalTextAlignment::Middle;
	style.color= Colors::Yellow;

	for (size_t quadIndex= 0; quadIndex < markerCorners.size(); quadIndex++)
	{
		const t_opencv_point2d_list& corners= markerCorners[quadIndex];

		drawQuadList2d(graphicsContext, frameWidth, frameHeight,
					   (float*)corners.data(), // cv::point2f is just two floats
					   (int)corners.size(), Colors::Yellow);

		if (quadIndex < markerIds.size())
		{
			cv::Point2f quadCenter;
			opencv_point2f_compute_average(corners, quadCenter);

			drawTextAtTrackerPosition(graphicsContext, style, frameWidth, frameHeight,
									  glm::vec2(quadCenter.x, quadCenter.y), L"%d", markerIds[quadIndex]);
		}
	}
}

//-- VideoFramePatternFinder -----
VideoFramePatternFinder::VideoFramePatternFinder(CalibrationPatternFinder* finder,
												 VideoFrameDistortionView* distortionView, bool bOwnsFinder)
	: m_finder(finder)
	, m_bOwnsFinder(bOwnsFinder)
	, m_arucoFinder(dynamic_cast<CalibrationPatternFinder_Aruco*>(finder))
	, m_charucoFinder(dynamic_cast<CalibrationPatternFinder_Charuco*>(finder))
	, m_distortionView(distortionView)
{
	assert(m_finder != nullptr);
}

VideoFramePatternFinder::~VideoFramePatternFinder()
{
	if (m_bOwnsFinder)
		delete m_finder;
}

VideoFramePatternFinder* VideoFramePatternFinder::createForOriginMarker(CameraComponentConstPtr cameraComponent,
																		VideoFrameDistortionView* distortionView)
{
	StageComponentConstPtr ownerStage= cameraComponent->getOwnerStageComponent();
	assert(ownerStage != nullptr);
	TrackingVolumeDefinitionConstPtr trackingVolume= ownerStage->getTrackingVolumeDefinitionConst();
	assert(trackingVolume != nullptr);

	return createForMarker(cameraComponent, distortionView, trackingVolume->getOriginMarker());
}

VideoFramePatternFinder* VideoFramePatternFinder::createForMarker(CameraComponentConstPtr cameraComponent,
																  VideoFrameDistortionView* distortionView,
																  MarkerDefinitionConstPtr markerDefinition)
{
	MarkerObjectSystemPtr markerSystem= getMarkerSystemForCamera(cameraComponent);
	assert(markerDefinition != nullptr);

	return new VideoFramePatternFinder(
		new CalibrationPatternFinder_Aruco(distortionView->getFrameWidth(), distortionView->getFrameHeight(),
										   markerDefinition->getLengthMM(), markerDefinition->getArucoId(),
										   markerSystem->getTypedDefinition()->getArucoDictionaryType()),
		distortionView);
}

VideoFramePatternFinder* VideoFramePatternFinder::createCharucoFromMarkerSettings(
	VideoFrameDistortionView* distortionView, const MarkerObjectSystemDefinition& markerSettings)
{
	return new VideoFramePatternFinder(
		new CalibrationPatternFinder_Charuco(
			distortionView->getFrameWidth(), distortionView->getFrameHeight(), markerSettings.getCharucoCols(),
			markerSettings.getCharucoRows(), markerSettings.getCharucoSquareLengthMM(),
			markerSettings.getCharucoMarkerLengthMM(), markerSettings.getCharucoDictionaryType()),
		distortionView);
}

VideoFramePatternFinder* VideoFramePatternFinder::createCharucoForCamera(CameraComponentConstPtr cameraComponent,
																		 VideoFrameDistortionView* distortionView)
{
	MarkerObjectSystemPtr markerSystem= getMarkerSystemForCamera(cameraComponent);

	return createCharucoFromMarkerSettings(distortionView, *markerSystem->getTypedDefinitionConst());
}

void VideoFramePatternFinder::feedGrayscaleFrame()
{
	if (m_distortionView == nullptr)
		return;

	// By default use the undistorted grayscale image unless explicitly disabled
	// (which should only be the case during distortion calibration)
	m_finder->setGrayscaleFrame(m_distortionView->isGrayscaleUndistortDisabled()
									? m_distortionView->getGrayscaleSourceBuffer()
									: m_distortionView->getGrayscaleUndistortBuffer());
}

bool VideoFramePatternFinder::findNewCalibrationPattern(const float minSeperationDist)
{
	feedGrayscaleFrame();

	return m_finder->findNewCalibrationPattern(minSeperationDist);
}

bool VideoFramePatternFinder::estimateNewCalibrationPatternPose(glm::dmat4& outCameraToPatternXform)
{
	if (m_distortionView != nullptr)
	{
		// Make sure mono camera intrinsics are available
		MikanVideoSourceIntrinsics cameraIntrinsics;
		m_distortionView->getVideoSourceComponent()->getCameraIntrinsics(cameraIntrinsics);
		if (cameraIntrinsics.intrinsics_type != MikanIntrinsicsType::MONO_CAMERA_INTRINSICS)
			return false;

		m_finder->setCameraIntrinsics(cameraIntrinsics.getMonoIntrinsics());
		feedGrayscaleFrame();
	}

	return m_finder->estimateNewCalibrationPatternPose(outCameraToPatternXform);
}

bool VideoFramePatternFinder::fetchLastFoundCalibrationPattern(t_opencv_point2d_list& outImagePoints,
															   t_opencv_pointID_list& outImagePointIDs,
															   cv::Point2f outBoundingQuad[4])
{
	return m_finder->fetchLastFoundCalibrationPattern(outImagePoints, outImagePointIDs, outBoundingQuad);
}

bool VideoFramePatternFinder::areCurrentImagePointsValid() const { return m_finder->areCurrentImagePointsValid(); }

float VideoFramePatternFinder::getFrameWidth() const
{
	return (m_distortionView != nullptr) ? (float)m_distortionView->getFrameWidth() : m_finder->getFrameWidth();
}

float VideoFramePatternFinder::getFrameHeight() const
{
	return (m_distortionView != nullptr) ? (float)m_distortionView->getFrameHeight() : m_finder->getFrameHeight();
}

void VideoFramePatternFinder::getOpenCVLensCalibrationGeometry(OpenCVCalibrationGeometry* outGeometry) const
{
	m_finder->getOpenCVLensCalibrationGeometry(outGeometry);
}

void VideoFramePatternFinder::getOpenCVSolvePnPGeometry(OpenCVCalibrationGeometry* outGeometry) const
{
	m_finder->getOpenCVSolvePnPGeometry(outGeometry);
}

void VideoFramePatternFinder::getOpenGLSolvePnPGeometry(OpenGLCalibrationGeometry* outGeometry) const
{
	m_finder->getOpenGLSolvePnPGeometry(outGeometry);
}

int VideoFramePatternFinder::getCornerCount() const
{
	return (m_charucoFinder != nullptr) ? m_charucoFinder->getCornerCount() : 0;
}

int VideoFramePatternFinder::getLastDetectedCornerCount() const
{
	return (m_charucoFinder != nullptr) ? m_charucoFinder->getLastDetectedCornerCount() : 0;
}

void VideoFramePatternFinder::acceptPartialBoards()
{
	if (m_charucoFinder != nullptr)
		m_charucoFinder->acceptPartialBoards();
}

void VideoFramePatternFinder::renderCalibrationPattern2D() const
{
	if (m_distortionView == nullptr)
		return;

	IMkGraphicsContext* graphicsContext= m_distortionView->getGraphicsContext();
	const float frameWidth= getFrameWidth();
	const float frameHeight= getFrameHeight();

	t_opencv_point2d_list imagePoints;
	cv::Point2f boundingQuad[4];
	if (m_finder->getCurrentCalibrationPattern(imagePoints, boundingQuad))
	{
		// Joining the points in order only reads as a board when all of them are there.
		// A ChArUco board seen in part shows the corners it has as points.
		if (m_charucoFinder != nullptr && (int)imagePoints.size() != m_charucoFinder->getCornerCount())
		{
			std::vector<glm::vec3> cornerPoints;
			for (const cv::Point2f& imagePoint : imagePoints)
				cornerPoints.push_back(glm::vec3(imagePoint.x, imagePoint.y, 0.f));

			drawPointList2d(graphicsContext, frameWidth, frameHeight, cornerPoints.data(), (int)cornerPoints.size(),
							Colors::Yellow, 4.f);
		}
		else
		{
			drawOpenCVChessBoard2D(graphicsContext, frameWidth, frameHeight,
								   (float*)imagePoints.data(), // cv::point2f is just two floats
								   (int)imagePoints.size(), true);
		}
	}

	// Draw every marker the detector found, the wanted ones or not
	if (m_arucoFinder != nullptr)
	{
		drawDetectedMarkers(graphicsContext, frameWidth, frameHeight, m_arucoFinder->getDetectedMarkerCorners(),
							m_arucoFinder->getDetectedMarkerIds());
	}
	else if (m_charucoFinder != nullptr)
	{
		drawDetectedMarkers(graphicsContext, frameWidth, frameHeight, m_charucoFinder->getDetectedMarkerCorners(),
							m_charucoFinder->getDetectedMarkerIds());
	}
}

void VideoFramePatternFinder::renderSolvePnPPattern3D(const glm::mat4& xform) const
{
	if (m_distortionView == nullptr || !m_finder->areCurrentImagePointsValid())
		return;

	OpenGLCalibrationGeometry patternGeometry;
	m_finder->getOpenGLSolvePnPGeometry(&patternGeometry);

	drawOpenCVChessBoard3D(m_distortionView->getGraphicsContext(), xform,
						   patternGeometry.points.data(), // glm::vec3 is just three floats
						   (int)patternGeometry.points.size(), true);
}
