// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "CalibrationPatternFinder.h"
#include "ComponentFwd.h"
#include "ObjectSystemConfigFwd.h"

#include "glm/ext/matrix_float4x4.hpp"
#include "glm/ext/matrix_double4x4.hpp"

// A calibration pattern finder at work on a video view. The finder itself knows only a
// grayscale frame and a lens, so this hands it the view's frame and the video source's
// lens before each search, and draws what it found over the view.
class VideoFramePatternFinder
{
public:
	// Takes ownership of the finder unless told it is borrowed, as one that belongs to a
	// calibrator is. A finder with no view is handed nothing and draws nothing, which suits
	// a test finder that makes its own poses.
	VideoFramePatternFinder(CalibrationPatternFinder* finder, class VideoFrameDistortionView* distortionView,
							bool bOwnsFinder= true);
	~VideoFramePatternFinder();

	// A finder for the origin marker of the stage a camera belongs to
	static VideoFramePatternFinder* createForOriginMarker(CameraComponentConstPtr cameraComponent,
														  class VideoFrameDistortionView* distortionView);
	// A finder for an explicit marker definition (e.g., a utility marker)
	static VideoFramePatternFinder* createForMarker(CameraComponentConstPtr cameraComponent,
													class VideoFrameDistortionView* distortionView,
													MarkerDefinitionConstPtr markerDefinition);
	// A finder for the ChArUco board the project's marker settings describe
	static VideoFramePatternFinder* createCharucoFromMarkerSettings(
		class VideoFrameDistortionView* distortionView, const class MarkerObjectSystemDefinition& markerSettings);
	// The same, for the project of the stage a camera belongs to
	static VideoFramePatternFinder* createCharucoForCamera(CameraComponentConstPtr cameraComponent,
														   class VideoFrameDistortionView* distortionView);

	inline CalibrationPatternFinder* getFinder() const { return m_finder; }
	inline class VideoFrameDistortionView* getDistortionView() const { return m_distortionView; }

	bool findNewCalibrationPattern(const float minSeperationDist= 0.f);
	bool estimateNewCalibrationPatternPose(glm::dmat4& outCameraToPatternXform);
	bool fetchLastFoundCalibrationPattern(t_opencv_point2d_list& outImagePoints,
										  t_opencv_pointID_list& outImagePointIDs, cv::Point2f outBoundingQuad[4]);
	bool areCurrentImagePointsValid() const;

	// The size of the frames being searched. A video view only learns its frame size from
	// the first frame it processes, which can come after this finder is made, so the size
	// is read from the view each time it is asked for.
	float getFrameWidth() const;
	float getFrameHeight() const;

	void getOpenCVLensCalibrationGeometry(OpenCVCalibrationGeometry* outGeometry) const;
	void getOpenCVSolvePnPGeometry(OpenCVCalibrationGeometry* outGeometry) const;
	void getOpenGLSolvePnPGeometry(OpenGLCalibrationGeometry* outGeometry) const;

	// For a ChArUco finder, the number of inner corners the board has, and the number found
	// in the last frame searched. Zero for any other pattern.
	int getCornerCount() const;
	int getLastDetectedCornerCount() const;
	// Lets a ChArUco finder take a board seen in part. Nothing for any other pattern.
	void acceptPartialBoards();

	void renderCalibrationPattern2D() const;
	void renderSolvePnPPattern3D(const glm::mat4& xform) const;

protected:
	// Points the finder at the frame the view holds now
	void feedGrayscaleFrame();

	CalibrationPatternFinder* m_finder;
	bool m_bOwnsFinder;
	// The finder again when it is of that kind, null otherwise
	class CalibrationPatternFinder_Aruco* m_arucoFinder;
	class CalibrationPatternFinder_Charuco* m_charucoFinder;

	class VideoFrameDistortionView* m_distortionView;
};
