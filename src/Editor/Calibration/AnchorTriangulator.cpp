// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#include "AnchorComponent.h"
#include "CalibrationRenderHelpers.h"
#include "CalibrationPatternFinder.h"
#include "CameraComponent.h"
#include "CameraMath.h"
#include "Colors.h"
#include "MikanLineRenderer.h"
#include "MikanTextRenderer.h"
#include "InputManager.h"
#include "IEditorWindow.h"
#include "AnchorTriangulator.h"
#include "AnchorObjectSystem.h"
#include "MathTypeConversion.h"
#include "MathOpenCV.h"
#include "MathUtility.h"
#include "MathGLM.h"
#include "TransformComponent.h"
#include "TextStyle.h"
#include "VideoFrameDistortionView.h"

#include <algorithm>
#include <atomic>
#include <thread>

#include "opencv2/opencv.hpp"
#include "opencv2/calib3d/calib3d.hpp"

static const glm::vec3 k_anchorRayColors[3]= {Colors::Red, Colors::Green, Colors::Blue};

struct AnchorTriangulationState
{
	// Static Input
	MikanMonoIntrinsics inputCameraIntrinsics;

	// Sample State
	glm::vec2 initialPointSamples[3]= {};
	glm::mat4 initialCameraPoseSample= glm::mat4(1.f);
	int initialPointSampleCount= 0;
	glm::vec3 lastWorldTriangulatedPoint= glm::vec3(0.f);
	glm::vec3 triangulatedPointSamples[3]= {};
	int triangulatedPointSampleCount= 0;

	// Output State
	glm::mat4 anchorWorldXform= glm::mat4(1.f);

	void init(CameraComponentPtr cameraComponent)
	{
		// Get the current mono camera intrinsics being used by the video source
		MikanVideoSourceIntrinsics cameraIntrinsics;
		cameraComponent->getApertureIntrinsics(cameraIntrinsics);
		inputCameraIntrinsics= cameraIntrinsics.getMonoIntrinsics();

		initialCameraPoseSample= glm::mat4(1.f);
		resetCalibration();
	}

	void resetCalibration()
	{
		initialPointSamples[0]= glm::vec2();
		initialPointSamples[1]= glm::vec2();
		initialPointSamples[2]= glm::vec2();
		initialPointSampleCount= 0;
		lastWorldTriangulatedPoint= glm::vec3();
		triangulatedPointSamples[0]= glm::vec3();
		triangulatedPointSamples[1]= glm::vec3();
		triangulatedPointSamples[2]= glm::vec3();
		triangulatedPointSampleCount= 0;
		anchorWorldXform= glm::mat4(1.f);
	}
};

//-- MonoDistortionCalibrator ----
AnchorTriangulator::AnchorTriangulator(CameraComponentPtr cameraComponent, VideoFrameDistortionView* distortionView)
	: m_calibrationState(new AnchorTriangulationState)
	, m_cameraComponent(cameraComponent)
	, m_distortionView(distortionView)
{
	// Private calibration state
	m_calibrationState->init(cameraComponent);
}

AnchorTriangulator::~AnchorTriangulator() { delete m_calibrationState; }

bool AnchorTriangulator::hasFinishedInitialPointSampling() const
{
	return m_calibrationState->initialPointSampleCount >= 3;
}

bool AnchorTriangulator::hasFinishedTriangulatedPointSampling() const
{
	return m_calibrationState->triangulatedPointSampleCount >= 3;
}

void AnchorTriangulator::resetCalibrationState() { m_calibrationState->resetCalibration(); }

void AnchorTriangulator::sampleMouseScreenPosition()
{
	const glm::vec2 pointSample= computeMouseScreenPosition();

	if (m_calibrationState->initialPointSampleCount < 3)
	{
		const int sampleCount= m_calibrationState->initialPointSampleCount;

		m_calibrationState->initialPointSamples[sampleCount]= pointSample;
		m_calibrationState->initialPointSampleCount= sampleCount + 1;
	}
	else if (m_calibrationState->triangulatedPointSampleCount < 3)
	{
		const int sampleCount= m_calibrationState->triangulatedPointSampleCount;

		m_calibrationState->triangulatedPointSamples[sampleCount]= m_calibrationState->lastWorldTriangulatedPoint;
		m_calibrationState->triangulatedPointSampleCount= sampleCount + 1;
	}
}

glm::vec2 AnchorTriangulator::computeMouseScreenPosition() const
{
	int frameWidth= 0, frameHeight= 0;
	if (!m_cameraComponent->getAperturePixelDimensions(frameWidth, frameHeight))
		return glm::vec2();

	IEditorWindow* window= m_cameraComponent->getOwnerEditorWindow();

	int mouseScreenX= 0, mouseScreenY;
	window->getInputManager()->getMouseScreenPosition(mouseScreenX, mouseScreenY);

	const float screenWidth= window->getWidth();
	const float screenHeight= window->getHeight();

	glm::vec2 pointSample(((float)mouseScreenX * frameWidth) / screenWidth,
						  ((float)mouseScreenY * frameHeight) / screenHeight);

	return pointSample;
}

void AnchorTriangulator::sampleCameraPose()
{
	glm::mat4 glm_camera_xform;
	if (m_cameraComponent->getWorldSpaceAperturePose(glm_camera_xform))
	{
		m_calibrationState->initialCameraPoseSample= glm_camera_xform;
	}
}

void AnchorTriangulator::computeCurrentTriangulation()
{
	const int sampleIndex= m_calibrationState->triangulatedPointSampleCount;
	if (sampleIndex >= 3)
		return;

	// Compute a ray for the initial sample pixel
	glm::vec3 initialPointRayStart;
	glm::vec3 initialPointRayDirection;
	computeCameraRayAtPixel(m_calibrationState->inputCameraIntrinsics, m_calibrationState->initialCameraPoseSample,
							m_calibrationState->initialPointSamples[sampleIndex], initialPointRayStart,
							initialPointRayDirection);

	// Compute a ray for triangulating new sample pixel
	glm::mat4 triangulatingCameraXform;
	if (m_cameraComponent->getWorldSpaceAperturePose(triangulatingCameraXform))
	{
		const glm::vec2 triangulatingPointSample= computeMouseScreenPosition();
		glm::vec3 triangulatingPointRayStart;
		glm::vec3 triangulatingPointRayDirection;
		computeCameraRayAtPixel(m_calibrationState->inputCameraIntrinsics, triangulatingCameraXform,
								triangulatingPointSample, triangulatingPointRayStart, triangulatingPointRayDirection);

		// Triangulate the two points by finding the point on the
		// initial ray closest to the triangulating ray
		float closestTime;
		glm::vec3 closesPoint;
		if (glm_closest_point_on_ray_to_ray(initialPointRayStart, initialPointRayDirection, triangulatingPointRayStart,
											triangulatingPointRayDirection, closestTime, closesPoint)
			&& closestTime >= 0.f)
		{
			m_calibrationState->lastWorldTriangulatedPoint= closesPoint;
		}
	}
}

bool AnchorTriangulator::computeAnchorTransform(AnchorTriangulatorInfo& anchorInfo)
{
	if (m_calibrationState->triangulatedPointSampleCount < 3)
		return false;

	// Compute the anchor world transform
	const glm::vec3 origin= m_calibrationState->triangulatedPointSamples[0];
	const glm::vec3 xAxis= glm::normalize(m_calibrationState->triangulatedPointSamples[1] - origin);
	const glm::vec3 uncorrectedYAxis= glm::normalize(m_calibrationState->triangulatedPointSamples[2] - origin);
	const glm::vec3 zAxis= glm::normalize(glm::cross(xAxis, uncorrectedYAxis));
	const glm::vec3 yAxis= glm::normalize(glm::cross(zAxis, xAxis));

	m_calibrationState->anchorWorldXform=
		glm::mat4(glm::vec4(xAxis, 0.f), glm::vec4(yAxis, 0.f), glm::vec4(zAxis, 0.f), glm::vec4(origin, 1.f));
	anchorInfo.worldTransform= m_calibrationState->anchorWorldXform;

	return true;
}

void AnchorTriangulator::renderInitialPoint2dSegements()
{
	int frameWidth= 0, frameHeight= 0;
	if (!m_cameraComponent->getAperturePixelDimensions(frameWidth, frameHeight))
		return;

	IMkGraphicsContext* graphicsContext= m_cameraComponent->getGraphicsContext();

	glm::vec3 glm_points[3];
	const int pointCount= m_calibrationState->initialPointSampleCount;

	for (int i= 0; i < pointCount; i++)
	{
		const glm::vec2& imagePoint= m_calibrationState->initialPointSamples[i];

		glm_points[i]= glm::vec3(imagePoint.x, imagePoint.y, 0.5f);

		TextStyle style= getDefaultTextStyle();
		style.horizontalAlignment= eHorizontalTextAlignment::Middle;
		style.verticalAlignment= eVerticalTextAlignment::Bottom;
		drawTextAtCameraPosition(graphicsContext, style, frameWidth, frameHeight, glm_points[i], L"P%d", i);
	}

	if (pointCount >= 2)
	{
		drawSegment2d(graphicsContext, frameWidth, frameHeight, glm_points[0], glm_points[1], Colors::Red,
					  Colors::Green);
	}

	if (pointCount >= 3)
	{
		drawSegment2d(graphicsContext, frameWidth, frameHeight, glm_points[0], glm_points[2], Colors::Red,
					  Colors::Blue);
	}

	drawPointList2d(graphicsContext, frameWidth, frameHeight, glm_points, pointCount, Colors::Yellow, 2.f);
}

void AnchorTriangulator::renderInitialPoint3dRays()
{
	IMkGraphicsContext* graphicsContext= m_cameraComponent->getGraphicsContext();
	const glm::mat4 glmCameraXform= m_calibrationState->initialCameraPoseSample;

	// Draw the frustum for the initial camera pose
	const float hfov_radians= degrees_to_radians(m_calibrationState->inputCameraIntrinsics.hfov);
	const float vfov_radians= degrees_to_radians(m_calibrationState->inputCameraIntrinsics.vfov);
	const float zNear= fmaxf(m_calibrationState->inputCameraIntrinsics.znear, 0.1f);
	const float zFar= fminf(m_calibrationState->inputCameraIntrinsics.zfar, 2.0f);
	drawTransformedFrustum(graphicsContext, glmCameraXform, hfov_radians, vfov_radians, zNear, zFar, Colors::Yellow);
	drawTransformedAxes(graphicsContext, glmCameraXform, 0.1f);

	// Draw the rays corresponding to each pixel sample
	for (int i= 0; i < 3; i++)
	{
		// Get the next image point
		const glm::vec2& imagePoint= m_calibrationState->initialPointSamples[i];

		// Compute a ray for each sample pixel
		glm::vec3 rayStart;
		glm::vec3 rayDirection;
		computeCameraRayAtPixel(m_calibrationState->inputCameraIntrinsics, glmCameraXform, imagePoint, rayStart,
								rayDirection);
		glm::vec3 rayEnd= rayStart + rayDirection * 1000.f;

		drawSegment(graphicsContext, glm::mat4(1.f), rayStart, rayEnd, k_anchorRayColors[i]);
	}
}

void AnchorTriangulator::renderCurrentPointTriangulation()
{
	int frameWidth= 0, frameHeight= 0;
	if (!m_cameraComponent->getAperturePixelDimensions(frameWidth, frameHeight))
		return;

	if (m_calibrationState->initialPointSampleCount < 3)
		return;

	IMkGraphicsContext* graphicsContext= m_cameraComponent->getGraphicsContext();

	// Get the next image point
	const int sampleIndex= m_calibrationState->triangulatedPointSampleCount;
	const glm::vec2& imagePoint= m_calibrationState->initialPointSamples[sampleIndex];

	// Draw the ray for the current initial sample point we are trying to triangulate
	glm::vec3 initialPointRayStart;
	glm::vec3 initialPointRayDirection;
	computeCameraRayAtPixel(m_calibrationState->inputCameraIntrinsics, m_calibrationState->initialCameraPoseSample,
							m_calibrationState->initialPointSamples[sampleIndex], initialPointRayStart,
							initialPointRayDirection);
	glm::vec3 initialPointRayEnd= initialPointRayStart + initialPointRayDirection * 1000.f;
	drawSegment(graphicsContext, glm::mat4(1.f), initialPointRayStart, initialPointRayEnd,
				k_anchorRayColors[sampleIndex]);

	// Draw the most recently computed triangulation
	drawPoint(graphicsContext, glm::mat4(1.f), m_calibrationState->lastWorldTriangulatedPoint, Colors::Yellow, 5.f);

	// Draw the label for the current point index
	TextStyle style= getDefaultTextStyle();
	style.horizontalAlignment= eHorizontalTextAlignment::Middle;
	style.verticalAlignment= eVerticalTextAlignment::Bottom;
	drawTextAtCameraPosition(graphicsContext, style, frameWidth, frameHeight,
							 m_calibrationState->lastWorldTriangulatedPoint, L"P%d", sampleIndex);
}

void AnchorTriangulator::renderAllTriangulatedPoints(bool bShowCameraFrustum)
{
	IMkGraphicsContext* graphicsContext= m_cameraComponent->getGraphicsContext();

	const glm::vec3 p0= m_calibrationState->triangulatedPointSamples[0];
	const glm::vec3 p1= m_calibrationState->triangulatedPointSamples[1];
	const glm::vec3 p2= m_calibrationState->triangulatedPointSamples[2];

	drawSegment(graphicsContext, glm::mat4(1.f), p0, p1, Colors::Red);
	drawSegment(graphicsContext, glm::mat4(1.f), p0, p2, Colors::Green);

	TextStyle style= getDefaultTextStyle();
	for (int i= 0; i < 3; i++)
	{
		drawTextAtWorldPosition(graphicsContext, style, m_calibrationState->triangulatedPointSamples[i], L"P%d", i);
	}

	if (bShowCameraFrustum)
	{
		// Draw the most recently derived camera transform derived from the mat puck
		glm::mat4 glm_camera_xform;
		if (m_cameraComponent->getWorldSpaceAperturePose(glm_camera_xform))
		{
			const float hfov_radians= degrees_to_radians(m_calibrationState->inputCameraIntrinsics.hfov);
			const float vfov_radians= degrees_to_radians(m_calibrationState->inputCameraIntrinsics.vfov);
			const float zNear= fmaxf(m_calibrationState->inputCameraIntrinsics.znear, 0.1f);
			const float zFar= fminf(m_calibrationState->inputCameraIntrinsics.zfar, 2.0f);

			drawTransformedFrustum(graphicsContext, glm_camera_xform, hfov_radians, vfov_radians, zNear, zFar,
								   Colors::Yellow);
			drawTransformedAxes(graphicsContext, glm_camera_xform, 0.1f);
		}
	}
}

void AnchorTriangulator::renderAnchorTransform()
{
	IMkGraphicsContext* graphicsContext= m_cameraComponent->getGraphicsContext();

	drawTransformedAxes(graphicsContext, m_calibrationState->anchorWorldXform, 0.1f, 0.1f, 0.1f);
}