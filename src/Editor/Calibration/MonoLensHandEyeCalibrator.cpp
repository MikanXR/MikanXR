// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "MonoLensHandEyeCalibrator.h"
#include "VideoFramePatternFinder.h"
#include "CalibrationRenderHelpers.h"
#include "CameraComponent.h"
#include "CameraMath.h"
#include "Colors.h"
#include "IEditorWindow.h"
#include "MarkerObjectSystem.h"
#include "MathGLM.h"
#include "MathTypeConversion.h"
#include "MathUtility.h"
#include "MikanLineRenderer.h"
#include "MikanTextRenderer.h"
#include "ProjectManager.h"
#include "StageComponent.h"
#include "TextStyle.h"
#include "VideoFrameDistortionView.h"
#include "VideoSourceComponent.h"

#include "glm/gtc/quaternion.hpp"

#include <algorithm>
#include <chrono>

// -- helpers -----
static double computeRotationAngleDegrees(const glm::dmat4& fromXform, const glm::dmat4& toXform)
{
	const glm::dquat fromRotation= glm::quat_cast(glm::dmat3(fromXform));
	const glm::dquat toRotation= glm::quat_cast(glm::dmat3(toXform));
	const glm::dquat relativeRotation= glm::normalize(glm::conjugate(fromRotation) * toRotation);

	return glm::degrees(2.0 * acos(std::min(fabs(relativeRotation.w), 1.0)));
}

static double computeTranslationDistance(const glm::dmat4& fromXform, const glm::dmat4& toXform)
{
	return glm::length(glm::dvec3(toXform[3]) - glm::dvec3(fromXform[3]));
}

// -- calibration state -----
struct MonoLensHandEyeCalibrationState
{
	// Static Input
	MikanMonoIntrinsics inputCameraIntrinsics;
	int desiredSampleCount= 0;

	// Computed every frame
	HandEyeSample currentSample;
	bool bCurrentSampleValid= false;
	eHandEyeCaptureHint captureHint= eHandEyeCaptureHint::patternNotVisible;

	// Where and when the puck last came to rest
	glm::dmat4 restPuckXform_VRSpace= glm::dmat4(1.0);
	double restStartSeconds= 0.0;
	bool bHasRestPose= false;

	// Sample State
	std::vector<HandEyeSample> samples;
	double rotationCoverageDegrees= 0.0;

	// Result
	HandEyeSolveResults solveResults;

	void init(const MikanMonoIntrinsics& intrinsics, int sampleCount)
	{
		inputCameraIntrinsics= intrinsics;
		desiredSampleCount= sampleCount;

		resetCalibration();
	}

	void resetCalibration()
	{
		currentSample= HandEyeSample();
		bCurrentSampleValid= false;
		captureHint= eHandEyeCaptureHint::patternNotVisible;

		bHasRestPose= false;

		samples.clear();
		rotationCoverageDegrees= 0.0;

		solveResults= HandEyeSolveResults();
	}

	// True once the puck has stayed where it came to rest for long enough
	bool updateStillness(const glm::dmat4& puckXform_VRSpace, double timeSeconds)
	{
		const bool bMoved= !bHasRestPose
						   || computeTranslationDistance(restPuckXform_VRSpace, puckXform_VRSpace)
								  > MonoLensHandEyeCalibrator::k_stillnessMaxTranslation
						   || computeRotationAngleDegrees(restPuckXform_VRSpace, puckXform_VRSpace)
								  > MonoLensHandEyeCalibrator::k_stillnessMaxRotationDegrees;

		if (bMoved)
		{
			restPuckXform_VRSpace= puckXform_VRSpace;
			restStartSeconds= timeSeconds;
			bHasRestPose= true;
		}

		return (timeSeconds - restStartSeconds) >= MonoLensHandEyeCalibrator::k_stillnessDurationSeconds;
	}

	bool isNewOrientation(const glm::dmat4& puckXform_VRSpace) const
	{
		for (const HandEyeSample& sample : samples)
		{
			if (computeRotationAngleDegrees(sample.cameraPuckXform_VRSpace, puckXform_VRSpace)
				< MonoLensHandEyeCalibrator::k_minSampleRotationDegrees)
			{
				return false;
			}
		}

		return true;
	}

	bool hasEnoughSamples() const { return (int)samples.size() >= desiredSampleCount; }
	bool hasEnoughRotationCoverage() const { return rotationCoverageDegrees >= k_handEyeMinRotationCoverageDegrees; }
};

//-- MonoLensHandEyeCalibrator ----
MonoLensHandEyeCalibrator::MonoLensHandEyeCalibrator(CameraComponentPtr cameraComponent,
													 VRDevicePoseViewPtr cameraPuckPoseView,
													 VideoFrameDistortionView* distortionView, int desiredSampleCount)
	: m_calibrationState(new MonoLensHandEyeCalibrationState)
	, m_cameraComponent(cameraComponent)
	, m_cameraPuckPose_VRSystemSpace(cameraPuckPoseView)
	, m_distortionView(distortionView)
{
	// Views from varied angles rarely show every corner of the board, so take what is found
	m_patternFinder= VideoFramePatternFinder::createCharucoForCamera(cameraComponent, distortionView);
	m_patternFinder->acceptPartialBoards();

	// Get the current camera intrinsics being used by the video source
	MikanVideoSourceIntrinsics cameraIntrinsics;
	cameraComponent->getApertureIntrinsics(cameraIntrinsics);
	assert(cameraIntrinsics.intrinsics_type == MikanIntrinsicsType::MONO_CAMERA_INTRINSICS);

	m_calibrationState->init(cameraIntrinsics.getMonoIntrinsics(), desiredSampleCount);
}

MonoLensHandEyeCalibrator::MonoLensHandEyeCalibrator(const MikanMonoIntrinsics& cameraIntrinsics,
													 int desiredSampleCount)
	: m_calibrationState(new MonoLensHandEyeCalibrationState)
	, m_cameraComponent(nullptr)
	, m_cameraPuckPose_VRSystemSpace(nullptr)
{
	m_calibrationState->init(cameraIntrinsics, desiredSampleCount);
}

MonoLensHandEyeCalibrator::~MonoLensHandEyeCalibrator()
{
	delete m_patternFinder;
	delete m_calibrationState;
}

bool MonoLensHandEyeCalibrator::fetchCameraPuckVRSpacePose(glm::dmat4& outPose) const
{
	assert(m_cameraPuckPose_VRSystemSpace->getPoseSpace() == eVRDevicePoseSpace::VRTrackingSystemPose);
	return m_cameraPuckPose_VRSystemSpace->getPose(m_cameraComponent, outPose);
}

bool MonoLensHandEyeCalibrator::fetchPatternView(HandEyeSample& outSample) const
{
	// Look for the calibration pattern in the latest video frame
	if (!m_patternFinder->estimateNewCalibrationPatternPose(outSample.apertureToPatternXform))
		return false;

	cv::Point2f boundingQuad[4];
	t_opencv_pointID_list imagePointIDs;
	if (!m_patternFinder->fetchLastFoundCalibrationPattern(outSample.imagePoints, imagePointIDs, boundingQuad))
		return false;

	// The finder reports the corners it found, which may not be all of them
	OpenGLCalibrationGeometry patternGeometry;
	m_patternFinder->getOpenGLSolvePnPGeometry(&patternGeometry);

	return selectCalibrationGeometryPoints(patternGeometry, imagePointIDs, outSample.patternPoints);
}

double MonoLensHandEyeCalibrator::fetchTimeSeconds() const
{
	const auto now= std::chrono::steady_clock::now().time_since_epoch();

	return std::chrono::duration<double>(now).count();
}

int MonoLensHandEyeCalibrator::getCapturedSampleCount() const { return (int)m_calibrationState->samples.size(); }

int MonoLensHandEyeCalibrator::getDesiredSampleCount() const { return m_calibrationState->desiredSampleCount; }

float MonoLensHandEyeCalibrator::getRotationCoverageFraction() const
{
	return (float)std::min(m_calibrationState->rotationCoverageDegrees / k_handEyeMinRotationCoverageDegrees, 1.0);
}

int MonoLensHandEyeCalibrator::getFrameWidth() const
{
	return (int)m_calibrationState->inputCameraIntrinsics.pixel_width;
}

int MonoLensHandEyeCalibrator::getDetectedCornerCount() const
{
	return (m_patternFinder != nullptr) ? m_patternFinder->getLastDetectedCornerCount() : 0;
}

int MonoLensHandEyeCalibrator::getBoardCornerCount() const
{
	return (m_patternFinder != nullptr) ? m_patternFinder->getCornerCount() : 0;
}

eHandEyeCaptureHint MonoLensHandEyeCalibrator::getCaptureHint() const { return m_calibrationState->captureHint; }

const HandEyeSolveResults& MonoLensHandEyeCalibrator::getSolveResults() const
{
	return m_calibrationState->solveResults;
}

bool MonoLensHandEyeCalibrator::hasFinishedSampling() const
{
	return m_calibrationState->hasEnoughSamples() && m_calibrationState->hasEnoughRotationCoverage();
}

float MonoLensHandEyeCalibrator::getCalibrationProgress() const
{
	const float sampleFraction=
		(float)m_calibrationState->samples.size() / (float)m_calibrationState->desiredSampleCount;

	return std::min(sampleFraction, 1.f);
}

void MonoLensHandEyeCalibrator::resetCalibrationState() { m_calibrationState->resetCalibration(); }

bool MonoLensHandEyeCalibrator::computeCalibrationSample()
{
	MonoLensHandEyeCalibrationState* state= m_calibrationState;

	// Mark the last view as invalid
	state->bCurrentSampleValid= false;
	state->currentSample= HandEyeSample();

	// A puck that is not tracked has not come to rest anywhere
	if (!fetchCameraPuckVRSpacePose(state->currentSample.cameraPuckXform_VRSpace))
	{
		state->bHasRestPose= false;
		state->captureHint= eHandEyeCaptureHint::patternNotVisible;
		return false;
	}

	const bool bIsStill= state->updateStillness(state->currentSample.cameraPuckXform_VRSpace, fetchTimeSeconds());

	if (!fetchPatternView(state->currentSample))
	{
		state->captureHint= eHandEyeCaptureHint::patternNotVisible;
		return false;
	}

	state->bCurrentSampleValid= true;

	// Say what the capture is waiting on
	const bool bIsNewOrientation= state->isNewOrientation(state->currentSample.cameraPuckXform_VRSpace);
	if (bIsNewOrientation && bIsStill)
	{
		state->captureHint= eHandEyeCaptureHint::captured;
	}
	else if (state->hasEnoughSamples() && !state->hasEnoughRotationCoverage())
	{
		state->captureHint= eHandEyeCaptureHint::rotateAboutAnotherAxis;
	}
	else if (!bIsNewOrientation)
	{
		state->captureHint= eHandEyeCaptureHint::moveToNewAngle;
	}
	else
	{
		state->captureHint= eHandEyeCaptureHint::holdStill;
	}

	return true;
}

bool MonoLensHandEyeCalibrator::hasValidCalibrationSample() const { return m_calibrationState->bCurrentSampleValid; }

void MonoLensHandEyeCalibrator::recordCalibrationSample()
{
	MonoLensHandEyeCalibrationState* state= m_calibrationState;

	// Only a view of the pattern from a rig at rest at a new orientation is kept
	if (!state->bCurrentSampleValid || state->captureHint != eHandEyeCaptureHint::captured)
		return;

	state->samples.push_back(state->currentSample);
	state->rotationCoverageDegrees= computeHandEyeRotationCoverageDegrees(state->samples);
}

bool MonoLensHandEyeCalibrator::getLastCameraPuckToApertureXform(glm::mat4& outCameraPuckToApertureXform) const
{
	if (m_calibrationState->solveResults.bIsValid)
	{
		outCameraPuckToApertureXform= glm::mat4(m_calibrationState->solveResults.cameraPuckToApertureXform);
		return true;
	}

	return false;
}

bool MonoLensHandEyeCalibrator::computeCameraPuckToApertureOffset(MikanQuatd& outRotationOffset,
																  MikanVector3d& outTranslationOffset)
{
	MonoLensHandEyeCalibrationState* state= m_calibrationState;

	if (!computeHandEyeCameraPuckToApertureXform(state->inputCameraIntrinsics, state->samples, state->solveResults))
		return false;

	const glm::dmat4& cameraPuckToApertureXform= state->solveResults.cameraPuckToApertureXform;
	const glm::dquat rotationOffset= glm::quat_cast(glm::dmat3(cameraPuckToApertureXform));
	const glm::dvec3 translationOffset= glm::dvec3(cameraPuckToApertureXform[3]);

	outRotationOffset= cv_quatd_to_MikanQuatd(glm_dquat_to_cv_quatd(rotationOffset));
	outTranslationOffset= cv_vec3d_to_MikanVector3d(glm_dvec3_to_cv_vec3d(translationOffset));

	return true;
}

void MonoLensHandEyeCalibrator::renderApertureSpaceCalibrationState()
{
	const MonoLensHandEyeCalibrationState* state= m_calibrationState;
	IMkGraphicsContext* graphicsContext= m_cameraComponent->getGraphicsContext();

	// Draw the most recently found pattern in camera space
	m_patternFinder->renderCalibrationPattern2D();

	// Draw the camera relative transform of the pattern (computed from solvePnP)
	if (state->bCurrentSampleValid)
	{
		const glm::mat4 apertureToPatternXform= glm::mat4(state->currentSample.apertureToPatternXform);

		m_patternFinder->renderSolvePnPPattern3D(apertureToPatternXform);
		drawTransformedAxes(graphicsContext, apertureToPatternXform, 0.1f);
		drawTextAtWorldPosition(graphicsContext, getDefaultTextStyle(), glm_mat4_get_position(apertureToPatternXform),
								L"Pattern (Aperture Space)");
	}
}

void MonoLensHandEyeCalibrator::renderVRSpaceCalibrationState()
{
	const MonoLensHandEyeCalibrationState* state= m_calibrationState;
	IMkGraphicsContext* graphicsContext= m_cameraComponent->getGraphicsContext();
	TextStyle style= getDefaultTextStyle();

	// Draw the camera puck transform
	glm::mat4 cameraPuckXform_VRSpace;
	if (!m_cameraPuckPose_VRSystemSpace->getPose(m_cameraComponent, cameraPuckXform_VRSpace))
		return;

	drawTransformedAxes(graphicsContext, cameraPuckXform_VRSpace, 0.1f);
	drawTextAtWorldPosition(graphicsContext, style, glm_mat4_get_position(cameraPuckXform_VRSpace),
							L"Camera Puck (VR Space)");

	// The pattern and the aperture are only placed in VR space once the solve has run
	if (!state->solveResults.bIsValid)
		return;

	const glm::mat4 patternXform_VRSpace= glm::mat4(state->solveResults.patternXform_VRSpace);
	const glm::mat4 apertureXform_VRSpace=
		glm_composite_xform(glm::mat4(state->solveResults.cameraPuckToApertureXform), cameraPuckXform_VRSpace);

	m_patternFinder->renderSolvePnPPattern3D(patternXform_VRSpace);

	const float hfov_radians= degrees_to_radians(state->inputCameraIntrinsics.hfov);
	const float vfov_radians= degrees_to_radians(state->inputCameraIntrinsics.vfov);
	const float zNear= fmaxf(state->inputCameraIntrinsics.znear, 0.1f);
	const float zFar= fminf(state->inputCameraIntrinsics.zfar, 2.0f);
	drawTransformedFrustum(graphicsContext, apertureXform_VRSpace, hfov_radians, vfov_radians, zNear, zFar,
						   Colors::Yellow);
	drawTransformedAxes(graphicsContext, apertureXform_VRSpace, 0.1f);
	drawTextAtWorldPosition(graphicsContext, style, glm_mat4_get_position(apertureXform_VRSpace),
							L"Aperture (VR Space)");
}
