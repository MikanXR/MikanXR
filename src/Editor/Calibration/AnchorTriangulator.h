// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include "ComponentFwd.h"
#include "MikanTypeFwd.h"
#include "Transform.h"

#include <memory>
#include <string>

#include "glm/ext/quaternion_double.hpp"
#include "glm/ext/vector_double3.hpp"
#include "glm/ext/matrix_double4x4.hpp"

typedef int32_t MikanSpatialAnchorID;

struct AnchorTriangulatorInfo
{
	MikanSpatialAnchorID anchorId= -1;
	GlmTransform worldTransform;
	std::string anchorName;
};

class AnchorTriangulator
{
public:
	AnchorTriangulator(CameraComponentPtr cameraComponent, class VideoFrameDistortionView* distortionView);
	virtual ~AnchorTriangulator();

	bool hasFinishedInitialPointSampling() const;
	bool hasFinishedTriangulatedPointSampling() const;
	void resetCalibrationState();

	void sampleCameraPose();
	void sampleMouseScreenPosition();
	void computeCurrentTriangulation();
	bool computeAnchorTransform(AnchorTriangulatorInfo& anchorInfo);

	void renderInitialPoint2dSegements();
	void renderCurrentPointTriangulation();
	void renderInitialPoint3dRays();
	void renderAllTriangulatedPoints(bool bShowCameraFrustum);
	void renderAnchorTransform();

protected:
	glm::vec2 computeMouseScreenPosition() const;

	// Internal Calibration State
	struct AnchorTriangulationState* m_calibrationState;

	// Camera used for calibration
	CameraComponentPtr m_cameraComponent;

	// Video buffer state
	class VideoFrameDistortionView* m_distortionView;
};