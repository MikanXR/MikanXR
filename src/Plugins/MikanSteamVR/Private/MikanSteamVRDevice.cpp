// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "MikanSteamVRDevice.h"
#include "MikanSteamVRManager.h"
#include "MikanSteamVRMath.h"
#include "MikanSteamVRDeviceMesh.h"
#include "MikanSteamVRDeviceSocket.h"
#include "SteamVRDeviceProperties.h"

#include "openvr.h"

MikanSteamVRDevice::MikanSteamVRDevice(MikanSteamVRManager* ownerDeviceManager,
									   vr::TrackedDeviceIndex_t steamvrDeviceId)
	: m_ownerDeviceManager(ownerDeviceManager)
	, m_deviceProperties(new SteamVRDeviceProperties(steamvrDeviceId))
{
}

MikanSteamVRDevice::~MikanSteamVRDevice() { delete m_deviceProperties; }

size_t MikanSteamVRDevice::getDeviceIndex() const { return m_deviceProperties->getSteamVRDeviceIndex(); }

eVRDeviceType MikanSteamVRDevice::getDeviceType() const
{
	switch (m_deviceProperties->getSteamVRDeviceClass())
	{
	case vr::TrackedDeviceClass_HMD:
		return eVRDeviceType::HMD;
	case vr::TrackedDeviceClass_Controller:
		return eVRDeviceType::VRController;
	case vr::TrackedDeviceClass_GenericTracker:
		return eVRDeviceType::VRTracker;
	default:
		return eVRDeviceType::INVALID;
	}
}

const char* MikanSteamVRDevice::getDevicePath() const { return m_deviceProperties->getDevicePath().c_str(); }

bool MikanSteamVRDevice::getDevicePose(double delaySeconds, VRDevicePose& outPose) const
{
	const vr::TrackedDevicePose_t* olderRawPose= nullptr;
	const vr::TrackedDevicePose_t* newerRawPose= nullptr;
	double blend= 0.0;
	if (!m_ownerDeviceManager->getDevicePoseBracket(m_deviceProperties->getSteamVRDeviceIndex(), delaySeconds,
													olderRawPose, newerRawPose, blend))
	{
		return false;
	}

	// A pose between two samples is only known when the device was tracked at both
	if (!vr_TrackedDevicePose_isTracked(*olderRawPose) || !vr_TrackedDevicePose_isTracked(*newerRawPose))
		return false;

	// Convert the raw poses to our VRDevicePose format
	const VRDevicePose olderPose=
		glm_mat4_to_VRDevicePose(vr_HmdMatrix34_to_glm_mat4(olderRawPose->mDeviceToAbsoluteTracking));
	if (olderRawPose == newerRawPose)
	{
		outPose= olderPose;
		return true;
	}

	const VRDevicePose newerPose=
		glm_mat4_to_VRDevicePose(vr_HmdMatrix34_to_glm_mat4(newerRawPose->mDeviceToAbsoluteTracking));
	outPose= VRDevicePose_interpolate(olderPose, newerPose, (float)blend);

	return true;
}

double MikanSteamVRDevice::getNewestPoseTimeSeconds() const { return m_ownerDeviceManager->getNewestPoseTimeSeconds(); }

const char* MikanSteamVRDevice::getSerialNumber() const { return m_deviceProperties->getSerialNumber().c_str(); }

const char* MikanSteamVRDevice::getTrackingSystem() const { return m_deviceProperties->getTrackingSystem().c_str(); }

const char* MikanSteamVRDevice::getTrackerRole() const { return m_deviceProperties->getTrackingRole().c_str(); }

const char* MikanSteamVRDevice::getModelLabel() const { return m_deviceProperties->getModelLabel().c_str(); }

const char* MikanSteamVRDevice::getModelNumber() const { return m_deviceProperties->getModelNumber().c_str(); }

const char* MikanSteamVRDevice::getManufacturerName() const
{
	return m_deviceProperties->getManufacturerName().c_str();
}

size_t MikanSteamVRDevice::getSocketCount() const { return m_sockets.size(); }

IVRDeviceSocket* MikanSteamVRDevice::geSocketByIndex(size_t socketIndex) const
{
	if (socketIndex < m_sockets.size())
	{
		auto it= m_sockets.begin();
		std::advance(it, socketIndex);
		return it->second.get();
	}
	return nullptr;
}

IVRDeviceSocket* MikanSteamVRDevice::getSocketByName(const char* socketName) const
{
	auto it= m_sockets.find(socketName);
	if (it != m_sockets.end())
	{
		return it->second.get();
	}
	return nullptr;
}

size_t MikanSteamVRDevice::getMeshCount() const { return m_meshes.size(); }

IVRDeviceMesh* MikanSteamVRDevice::getMeshByIndex(size_t meshIndex) const
{
	if (meshIndex < m_meshes.size())
	{
		auto it= m_meshes.begin();
		std::advance(it, meshIndex);
		return it->second.get();
	}
	return nullptr;
}

IVRDeviceMesh* MikanSteamVRDevice::getMeshByName(const char* meshName) const
{
	auto it= m_meshes.find(meshName);
	if (it != m_meshes.end())
	{
		return it->second.get();
	}
	return nullptr;
}

void MikanSteamVRDevice::updateProperties()
{
	// Fetch existing state to see what changes
	const std::string oldRenderModelName= m_deviceProperties->getRenderModelName();

	// Fetch all the device properties again
	m_deviceProperties->updateProperties();

	// If the render model name changed, rebuild the child render components
	if (m_deviceProperties->getRenderModelName() != oldRenderModelName)
	{
		rebuildComponents();
	}
}

void MikanSteamVRDevice::rebuildComponents()
{
	// Clean up any previous render components
	disposeComponents();

	// Create render components for the device
	if (m_deviceProperties != nullptr)
	{
		for (const auto& definition : m_deviceProperties->getRenderComponentDefinitions())
		{
			if (definition.isRenderable)
			{
				m_loadingMeshes.insert(
					{definition.componentName, std::make_shared<MikanSteamVRDeviceMesh>(this, definition.componentName,
																						definition.renderModelName)});
			}
			else
			{
				m_sockets.insert({definition.componentName,
								  std::make_shared<MikanSteamVRDeviceSocket>(this, definition.componentName)});
			}
		}
	}
}

bool MikanSteamVRDevice::updateLoadingMeshes()
{
	bool bMeshesChanged= false;

	for (auto it= m_loadingMeshes.begin(); it != m_loadingMeshes.end();)
	{
		if (it->second->isLoading())
		{
			++it;
			continue;
		}

		// A model that failed to load leaves the device without that mesh
		if (it->second->isLoaded())
		{
			m_meshes.insert(*it);
			bMeshesChanged= true;
		}
		it= m_loadingMeshes.erase(it);
	}

	return bMeshesChanged;
}

void MikanSteamVRDevice::disposeComponents()
{
	m_loadingMeshes.clear();
	m_meshes.clear();
	m_sockets.clear();
}