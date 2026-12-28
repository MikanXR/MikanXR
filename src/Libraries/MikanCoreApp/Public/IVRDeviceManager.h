// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "VRDeviceMath.h"

#include <memory>
#include <stdint.h>
#include <string>

class IVRDeviceManagerListener
{
public:
	virtual ~IVRDeviceManagerListener() {};

	virtual void onActiveDeviceListChanged(class IVRDeviceManager* deviceManager)= 0;
	virtual void onDevicePropertyChanged(class IVRDeviceManager* deviceManager, int deviceId)= 0;
	virtual void onDevicePosesChanged(class IVRDeviceManager* deviceManager, int64_t newFrameId)= 0;
};

/// A change outside the editor that a tracking runtime needs before it can track, for the
/// person to agree to. It is not undone: the editor becomes the authority on the runtime's
/// tracking setup, and going back is done by hand from the backup.
struct VRRuntimeSetupRequest
{
	// The file of the runtime's that would be changed
	std::string settingsFilePath;
	// Where a copy of the file as it is now would be left
	std::string backupFilePath;
};

class IVRDeviceManager
{
public:
	IVRDeviceManager()= default;
	virtual ~IVRDeviceManager() {}

	virtual void addListener(IVRDeviceManagerListener* eventListener)= 0;
	virtual void removeListener(IVRDeviceManagerListener* eventListener)= 0;

	/// Whether the runtime's own configuration has to change before startup can succeed.
	/// Called before startup, on the thread startup is called on.
	virtual bool getRuntimeSetupRequest(VRRuntimeSetupRequest& /*outRequest*/) { return false; }
	/// Makes the change a setup request described. Called before startup, when agreed to.
	virtual bool applyRuntimeSetup(std::string& /*outError*/) { return true; }

	virtual bool startup(class IMkGraphicsContext* graphicsContext)= 0;
	/// Whether the runtime is reachable right now. A manager that has started keeps trying
	/// to reach a runtime that is not running yet or has quit.
	virtual bool isConnected() const { return true; }
	/// Makes a pose the origin of the runtime's own tracking space, as nearly as the runtime
	/// can hold it, with a play area around it. The origin is given in the tracking space
	/// as it is now. outNewTrackingSpaceToOrigin is what remains: the transform from the
	/// runtime's tracking space as it is afterward to the space that was asked for. False
	/// when the runtime keeps no origin of its own or could not change it, and its tracking
	/// space is then as it was. Main thread.
	virtual bool setTrackingOrigin(const VRDevicePose& /*originInTrackingSpace*/,
								   const VRPlayArea& /*playAreaAroundOrigin*/,
								   VRDevicePose& /*outNewTrackingSpaceToOrigin*/)
	{
		return false;
	}
	/// Whether the runtime's tracking space has an origin someone set, for the devices it
	/// tracks with now. False tells a person the space may have moved under their stage.
	virtual bool isTrackingOriginSet() const { return true; }

	virtual void update(float deltaTime)= 0;
	virtual void shutdown()= 0;

	virtual size_t getDeviceCount() const= 0;
	virtual class IVRDevice* getDeviceByIndex(size_t index)= 0;
	virtual class IVRDevice* getDeviceByPath(const char* devicePath)= 0;
};
using IVRDeviceManagerPtr= std::shared_ptr<IVRDeviceManager>;