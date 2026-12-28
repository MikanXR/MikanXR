// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "TestShadowScene.h"
#include "MikanCameraEvents.h"

#include <glm/gtc/matrix_transform.hpp>

// The rig, in meters. Its origin is where the cube starts.
static const float k_rigDistance= 1.5f;  // in front of the camera
static const float k_rigDrop= 0.15f;     // under the camera, so the floor is seen from above
static const float k_floorDrop= 0.25f;   // the floor, under the origin
static const float k_wallDistance= 0.5f; // the wall, behind the origin
static const float k_cubeHalfExtent= 0.1f;
// The light a fully shadowed pixel keeps, so the video stays readable under the shadow
static const float k_minLight= 0.35f;

static glm::vec3 toGlm(const MikanVector3f& v) { return glm::vec3(v.x, v.y, v.z); }

void TestShadowScene::placeFromCamera(const MikanCameraNewFrameEvent& newFrameEvent)
{
	const glm::vec3 worldUp(0.0f, 1.0f, 0.0f);
	const glm::vec3 cameraPosition= toGlm(newFrameEvent.camera_position);
	const glm::vec3 cameraForward= toGlm(newFrameEvent.camera_forward);

	// The camera's heading on the horizontal. A camera that looks straight up or down has none,
	// and its up axis then points the way it would look if it tilted level.
	glm::vec3 heading= cameraForward - worldUp * glm::dot(cameraForward, worldUp);
	if (glm::dot(heading, heading) < 1e-4f)
	{
		const glm::vec3 cameraUp= toGlm(newFrameEvent.camera_up);
		heading= cameraUp - worldUp * glm::dot(cameraUp, worldUp);
		if (glm::dot(cameraForward, worldUp) > 0.0f)
			heading= -heading;
	}
	if (glm::dot(heading, heading) < 1e-4f)
		heading= glm::vec3(0.0f, 0.0f, -1.0f);

	m_forward= glm::normalize(heading);
	m_up= worldUp;
	m_right= glm::normalize(glm::cross(m_forward, m_up));
	m_origin= cameraPosition + m_forward * k_rigDistance - m_up * k_rigDrop;
	m_bIsPlaced= true;
}

glm::mat4 TestShadowScene::getCubePose(const MikanVector3f& cubeOffset, float timeSeconds) const
{
	const glm::vec3 cubePosition= m_origin + m_right * cubeOffset.x + m_up * cubeOffset.y + m_forward * cubeOffset.z;

	return glm::translate(glm::mat4(1.0f), cubePosition)
		   * glm::rotate(glm::mat4(1.0f), timeSeconds * 0.7f, glm::vec3(0.0f, 0.0f, 1.0f))
		   * glm::rotate(glm::mat4(1.0f), timeSeconds * 2.0f, glm::vec3(0.0f, 1.0f, 0.0f))
		   * glm::rotate(glm::mat4(1.0f), timeSeconds, glm::vec3(1.0f, 0.0f, 0.0f));
}

glm::mat4 TestShadowScene::getCubeTransform(const MikanVector3f& cubeOffset, float timeSeconds) const
{
	return getCubePose(cubeOffset, timeSeconds) * glm::scale(glm::mat4(1.0f), glm::vec3(k_cubeHalfExtent));
}

TestShadowConstants TestShadowScene::makeConstants(const MikanCameraNewFrameEvent& newFrameEvent,
												   const MikanVector3f& cubeOffset, float timeSeconds) const
{
	const glm::vec3 cameraForward= glm::normalize(toGlm(newFrameEvent.camera_forward));
	const glm::vec3 cameraUp= glm::normalize(toGlm(newFrameEvent.camera_up));
	const glm::vec3 cameraRight= glm::normalize(glm::cross(cameraForward, cameraUp));

	// The intrinsics are in pixels, with the principal point measured from the picture's top left
	const float fx= (float)newFrameEvent.focal_length.x;
	const float fy= (float)newFrameEvent.focal_length.y;
	const float cx= (float)newFrameEvent.principal_point.x;
	const float cy= (float)newFrameEvent.principal_point.y;
	const float width= (float)newFrameEvent.pixel_size.x;
	const float height= (float)newFrameEvent.pixel_size.y;

	// The light is above the rig, on the camera's side of it and to its left, low enough that
	// the cube's shadow crosses the floor and reaches the wall
	const glm::vec3 lightDirection= glm::normalize(m_up * 0.5f - m_right * 0.4f - m_forward * 0.75f);

	TestShadowConstants constants= {};
	constants.worldToBox= glm::inverse(getCubePose(cubeOffset, timeSeconds));
	constants.boxHalfExtents= glm::vec4(glm::vec3(k_cubeHalfExtent), 0.0f);
	constants.cameraPosition= glm::vec4(toGlm(newFrameEvent.camera_position), 1.0f);
	constants.rayTopLeft= glm::vec4(cameraForward - cameraRight * (cx / fx) + cameraUp * (cy / fy), 0.0f);
	constants.rayAcross= glm::vec4(cameraRight * (width / fx), 0.0f);
	constants.rayDown= glm::vec4(-cameraUp * (height / fy), 0.0f);
	constants.floorPoint= glm::vec4(m_origin - m_up * k_floorDrop, 1.0f);
	constants.floorNormal= glm::vec4(m_up, 0.0f);
	constants.wallPoint= glm::vec4(m_origin + m_forward * k_wallDistance, 1.0f);
	constants.wallNormal= glm::vec4(-m_forward, 0.0f);
	constants.lightDirection= glm::vec4(lightDirection, k_minLight);

	return constants;
}
