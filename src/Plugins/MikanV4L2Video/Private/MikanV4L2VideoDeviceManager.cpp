#include "MikanV4L2VideoDeviceManager.h"

#include "Logger.h"
#include "MikanV4L2VideoDevice.h"

#include <algorithm>
#include <cerrno>
#include <cstring>

#include <sys/inotify.h>
#include <unistd.h>

namespace
{
// A camera's nodes appear a moment before their permissions are set and their
// stable names are linked, and a camera has several nodes. Waiting this long
// after the last change turns one plug or unplug into one rebuild that sees
// the settled folder.
const float k_rebuildDelaySeconds= 1.f;
} // namespace

MikanV4L2VideoDeviceManager::~MikanV4L2VideoDeviceManager() { MikanV4L2VideoDeviceManager::shutdown(); }

void MikanV4L2VideoDeviceManager::addListener(IUsbVideoDeviceManagerListener* eventListener)
{
	auto it= std::find(m_eventListeners.begin(), m_eventListeners.end(), eventListener);
	if (it == m_eventListeners.end())
	{
		m_eventListeners.push_back(eventListener);
	}
}

void MikanV4L2VideoDeviceManager::removeListener(IUsbVideoDeviceManagerListener* eventListener)
{
	auto it= std::find(m_eventListeners.begin(), m_eventListeners.end(), eventListener);
	if (it != m_eventListeners.end())
	{
		m_eventListeners.erase(it);
	}
}

bool MikanV4L2VideoDeviceManager::startup()
{
	// Enumeration is what every consumer needs. Hotplug is a convenience on top
	// of it, so losing the watch leaves a working manager with a static list.
	rebuildDeviceList();

	m_watchFd= inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
	if (m_watchFd < 0 || inotify_add_watch(m_watchFd, V4L2DeviceUtils::k_deviceFolder, IN_CREATE | IN_DELETE) < 0)
	{
		MIKAN_LOG_WARNING("MikanV4L2VideoDeviceManager::startup")
			<< "Unable to watch " << V4L2DeviceUtils::k_deviceFolder
			<< ", camera arrival and removal will not be noticed: " << strerror(errno);

		if (m_watchFd >= 0)
		{
			close(m_watchFd);
			m_watchFd= -1;
		}
	}

	return true;
}

void MikanV4L2VideoDeviceManager::update(float deltaTime)
{
	if (pollDeviceFolderChanged())
	{
		m_rebuildDelaySeconds= k_rebuildDelaySeconds;
	}

	if (m_rebuildDelaySeconds >= 0.f)
	{
		m_rebuildDelaySeconds-= deltaTime;
		if (m_rebuildDelaySeconds < 0.f)
		{
			rebuildDeviceList();
		}
	}
}

void MikanV4L2VideoDeviceManager::shutdown()
{
	if (m_watchFd >= 0)
	{
		close(m_watchFd);
		m_watchFd= -1;
	}
}

size_t MikanV4L2VideoDeviceManager::getDeviceCount() const { return m_deviceMap.size(); }

IUsbVideoDevice* MikanV4L2VideoDeviceManager::getDeviceByIndex(size_t index)
{
	if (index < m_deviceMap.size())
	{
		auto it= m_deviceMap.begin();
		std::advance(it, index);
		return it->second.get();
	}

	return nullptr;
}

IUsbVideoDevice* MikanV4L2VideoDeviceManager::getDeviceByPath(const char* devicePath)
{
	auto it= m_deviceMap.find(devicePath);
	if (it != m_deviceMap.end())
	{
		return it->second.get();
	}

	return nullptr;
}

bool MikanV4L2VideoDeviceManager::pollDeviceFolderChanged()
{
	if (m_watchFd < 0)
		return false;

	bool bCameraNodeChanged= false;

	// The folder holds every device on the machine, so the events are filtered
	// down to the camera nodes
	alignas(inotify_event) char eventBuffer[4096];
	for (;;)
	{
		const ssize_t byteCount= read(m_watchFd, eventBuffer, sizeof(eventBuffer));
		if (byteCount <= 0)
			break;

		for (ssize_t offset= 0; offset < byteCount;)
		{
			const inotify_event* event= reinterpret_cast<const inotify_event*>(eventBuffer + offset);

			if (event->len > 0
				&& strncmp(event->name, V4L2DeviceUtils::k_deviceNodePrefix,
						   strlen(V4L2DeviceUtils::k_deviceNodePrefix))
					   == 0)
			{
				bCameraNodeChanged= true;
			}

			offset+= (ssize_t)(sizeof(inotify_event) + event->len);
		}
	}

	return bCameraNodeChanged;
}

void MikanV4L2VideoDeviceManager::rebuildDeviceList()
{
	m_deviceList.rebuild();

	// Remove devices that are no longer present. A camera unplugged and plugged
	// back in before the rebuild is present under the same name, and what
	// gives it away is that its capture ended. It is removed too, so the
	// device made for it below starts from a clean state.
	for (auto it= m_deviceMap.begin(); it != m_deviceMap.end();)
	{
		if (!m_deviceList.isDevicePresent(it->first) || it->second->hasStreamFailed())
		{
			// Ensure the device is properly shutdown and listeners notified before removal
			it->second->notifyVideoDeviceDisconnected();

			MIKAN_LOG_INFO("MikanV4L2VideoDeviceManager") << "Device removed: " << it->first;
			it= m_deviceMap.erase(it);
		}
		else
		{
			++it;
		}
	}

	// Create any new devices that are not already in the map
	for (const V4L2DeviceInfo& deviceInfo : m_deviceList.getDevices())
	{
		if (m_deviceMap.find(deviceInfo.devicePath) == m_deviceMap.end())
		{
			m_deviceMap[deviceInfo.devicePath]= std::make_shared<MikanV4L2VideoDevice>(deviceInfo);

			MIKAN_LOG_INFO("MikanV4L2VideoDeviceManager")
				<< "New device added: " << deviceInfo.friendlyName << " (" << deviceInfo.devicePath << ", "
				<< deviceInfo.formats.size() << " modes)";
		}
	}

	// Notify all listeners that the device list has changed
	for (IUsbVideoDeviceManagerListener* listener : m_eventListeners)
	{
		listener->onConnectedDeviceListChanged();
	}
}
