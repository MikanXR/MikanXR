#pragma once

#include "IUsbVideoDevice.h"
#include "IUsbVideoDeviceManager.h"
#include "V4L2DeviceList.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

using MikanV4L2VideoDevicePtr= std::shared_ptr<class MikanV4L2VideoDevice>;

class MikanV4L2VideoDeviceManager : public IUsbVideoDeviceManager
{
public:
	MikanV4L2VideoDeviceManager()= default;
	virtual ~MikanV4L2VideoDeviceManager();

	// IUsbVideoDeviceManager
	virtual void addListener(IUsbVideoDeviceManagerListener* eventListener) override;
	virtual void removeListener(IUsbVideoDeviceManagerListener* eventListener) override;

	virtual bool startup() override;
	virtual void update(float deltaTime) override;
	virtual void shutdown() override;

	virtual size_t getDeviceCount() const override;
	virtual class IUsbVideoDevice* getDeviceByIndex(size_t index) override;
	virtual class IUsbVideoDevice* getDeviceByPath(const char* devicePath) override;

protected:
	void rebuildDeviceList();
	bool pollDeviceFolderChanged();

private:
	std::vector<IUsbVideoDeviceManagerListener*> m_eventListeners;
	V4L2DeviceList m_deviceList;
	std::map<std::string, MikanV4L2VideoDevicePtr> m_deviceMap;

	// Watches the device folder for camera nodes arriving and leaving
	int m_watchFd= -1;
	// Counts down from the last change seen, and the list is rebuilt when it runs out
	float m_rebuildDelaySeconds= -1.f;
};
