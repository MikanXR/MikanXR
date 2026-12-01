#pragma once

#include "CalibrationPatternFinder.h"

// The fraction of a board's corners that a finder set to accept partial boards asks for
static constexpr float k_partialBoardMinCornerFraction= 1.f / 3.f;

// The points a ChArUco board's inner corners are solved against, numbered row by row as
// OpenCV numbers them: for a pose solve on the XZ plane in millimeters, for lens
// calibration on the XY plane in millimeters, and the pose solve's points again as the
// renderer wants them, in meters
void buildCharucoBoardGeometry(int charucoRows, int charucoCols, float charucoSquareLengthMM,
							   OpenCVCalibrationGeometry& outLensCalibrationGeometry,
							   OpenCVCalibrationGeometry& outSolvePnPGeometry,
							   OpenGLCalibrationGeometry& outOpenGLSolvePnPGeometry);

// Whether a set of found corners is enough to solve the board's pose from. A set short
// of the whole board also has to reach across at least half of the board's corner rows
// and half of its corner columns, so that corners bunched in one patch are refused.
bool isCharucoCornerSetUsable(const t_opencv_pointID_list& cornerIDs, int cornerRows, int cornerCols,
							  int minCornerCount);

class CalibrationPatternFinder_Charuco : public CalibrationPatternFinder
{
public:
	CalibrationPatternFinder_Charuco(VideoFrameDistortionView* distortionView, int charucoRows, int charucoCols,
									 float charucoSquareLengthMM, float charucoMarkerLengthMM,
									 eCharucoDictionaryType charucoDictionaryType);
	virtual ~CalibrationPatternFinder_Charuco();

	// A finder for the board the project's marker settings describe
	static CalibrationPatternFinder_Charuco* createFromMarkerSettings(
		VideoFrameDistortionView* distortionView, const class MarkerObjectSystemDefinition& markerSettings);
	// The same, for the project of the stage a camera belongs to
	static CalibrationPatternFinder_Charuco* createForCamera(CameraComponentConstPtr cameraComponent,
															 VideoFrameDistortionView* distortionView);

	// The number of inner corners the board has, and the number found in the last frame searched
	int getCornerCount() const;
	int getLastDetectedCornerCount() const;
	// The fewest corners a frame is accepted with. Every corner unless set lower.
	void setMinCornerCount(int minCornerCount);
	void acceptPartialBoards();

	virtual eCalibrationPatternType getCalibrationPatternType() const override
	{
		return eCalibrationPatternType::mode_charuco;
	}
	virtual bool findNewCalibrationPattern(const float minSeperationDist= 0.f) override;
	virtual bool fetchLastFoundCalibrationPattern(t_opencv_point2d_list& outImagePoints,
												  t_opencv_pointID_list& outImagePointIDs,
												  cv::Point2f outBoundingQuad[4]) override;
	virtual void renderCalibrationPattern2D() const override;
	virtual void renderSolvePnPPattern3D(const glm::mat4& xform) const override;

protected:
	class CharucoBoardData* m_markerData;
	int m_minCornerCount= 0;
	t_opencv_pointID_list m_lastValidImagePointIDs;
};
