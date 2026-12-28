// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "IVRDevice.h"
#include "MikanSteamVRDeviceFwd.h"
#include <string>

class MikanSteamVRDeviceMesh : public IVRDeviceMesh
{
public:
	MikanSteamVRDeviceMesh(MikanSteamVRDevice* ownerDevice, const std::string& componentName,
						   const std::string& renderModelName);

	virtual const char* getName() const override;
	virtual bool getMeshState(VRDevicePose& outRelativePose, bool& outIsVisible) const override;
	virtual IMkTriangulatedMeshConstPtr getTriangulatedMesh() const override;
	virtual IMkWireframeMeshConstPtr getWireframeMesh() const override;

	// Whether the render model the mesh draws has arrived from SteamVR
	bool isLoading() const;
	bool isLoaded() const;

private:
	MikanSteamVRDevice* m_ownerDevice= nullptr;
	std::string m_componentName;
	std::string m_renderModelName;
	class SteamVRRenderModelResource* m_renderModelResource= nullptr;
};
