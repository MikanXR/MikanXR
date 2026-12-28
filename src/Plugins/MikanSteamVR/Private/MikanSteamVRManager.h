// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "IVRDevice.h"
#include "IVRDeviceManager.h"
#include "MikanSteamVRDeviceFwd.h"
#include "SteamVRReconnectSchedule.h"

#include <memory>
#include <set>
#include <string>
#include <vector>

using SteamVRIdSet= std::set<int>;
using SteamVRIdSetIter= std::set<int>::iterator;

using SteamVRDeviceList= std::vector<IVRDevice*>;
using SteamVRDeviceListIter= std::vector<IVRDevicePtr*>::iterator;

class MikanSteamVRManager : public IVRDeviceManager
{
public:
	MikanSteamVRManager();
	virtual ~MikanSteamVRManager();

	// IVRDeviceManager
	virtual void addListener(IVRDeviceManagerListener* eventListener) override;
	virtual void removeListener(IVRDeviceManagerListener* eventListener) override;

	virtual bool getRuntimeSetupRequest(VRRuntimeSetupRequest& outRequest) override;
	virtual bool applyRuntimeSetup(std::string& outError) override;

	virtual bool startup(class IMkGraphicsContext* graphicsContext) override;
	virtual bool isConnected() const override;
	virtual bool setTrackingOrigin(const VRDevicePose& originInTrackingSpace, const VRPlayArea& playAreaAroundOrigin,
								   VRDevicePose& outNewTrackingSpaceToOrigin) override;
	virtual bool isTrackingOriginSet() const override;
	virtual void update(float deltaTime) override;
	virtual void shutdown() override;

	virtual size_t getDeviceCount() const override;
	virtual class IVRDevice* getDeviceByIndex(size_t index) override;
	virtual class IVRDevice* getDeviceByPath(const char* devicePath) override;

	// MikanSteamVRManager
	inline class IMkGraphicsContext* getOwnerContext() const { return m_ownerContext; }
	inline std::unique_ptr<class SteamVRResourceManager>& getResourceManager() { return m_resourceManager; }
	SteamVRDeviceList getActiveDevices() const;
	SteamVRDeviceList getActiveDevicesOfType(eVRDeviceType deviceType) const;
	// The pose sets on either side of the time delaySeconds before the newest set, for
	// one device. Both are the same set when that time falls on or outside of the history.
	bool getDevicePoseBracket(vr::TrackedDeviceIndex_t steamvrDeviceId, double delaySeconds,
							  const vr::TrackedDevicePose_t*& outOlderPose,
							  const vr::TrackedDevicePose_t*& outNewerPose, double& outBlend) const;
	// When the newest pose set was read, in seconds on the steady clock
	double getNewestPoseTimeSeconds() const;

protected:
	enum class eConnectionState : int
	{
		disconnected,
		// An attempt is running on its own thread, and the main thread leaves OpenVR alone
		connecting,
		connected,
	};

	void beginConnectAttempt(bool bMayStartRuntime);
	void pollConnectAttempt();
	void finishConnect();
	void disconnect();
	void pollRuntimeEvents();
	void updateLoadingMeshes();
	void addConnectedDeviceIdsOfClass(int deviceClassEnumValue);
	void handleTrackedDeviceActivated(vr::TrackedDeviceIndex_t deviceIndex);
	void handleTrackedDevicePropertyChanged(vr::TrackedDeviceIndex_t deviceIndex);
	void handleTrackedDeviceDeactivated(vr::TrackedDeviceIndex_t deviceIndex);
	void updateDevicePoses();

private:
	class IMkGraphicsContext* m_ownerContext;
	std::vector<IVRDeviceManagerListener*> m_listeners;
	eConnectionState m_connectionState= eConnectionState::disconnected;
	std::unique_ptr<struct SteamVRConnectAttempt> m_connectAttempt;
	SteamVRReconnectSchedule m_reconnectSchedule;
	// The last connection failure that was logged, so a runtime that stays away is reported once
	int m_loggedInitError= 0;
	std::unique_ptr<class DeviceSetPoseHistory> m_devicePoseHistory;
	int64_t m_vrFrameCounter;
	std::unique_ptr<class SteamVRResourceManager> m_resourceManager;
	SteamVRIdSet m_activeSteamVRDeviceIdSet;
	std::vector<MikanSteamVRDevicePtr> m_activeSteamVRDeviceList;
};