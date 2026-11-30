#pragma once

#include "V4L2DeviceInfo.h"

#include <string>
#include <vector>

/// The capture devices present right now, found by walking the device folder
class V4L2DeviceList
{
public:
	void rebuild();

	const std::vector<V4L2DeviceInfo>& getDevices() const { return m_devices; }
	bool isDevicePresent(const std::string& devicePath) const;

private:
	std::vector<V4L2DeviceInfo> m_devices;
};

namespace V4L2DeviceUtils
{
/// Where the kernel puts every device node, and what a video node's name starts with
inline constexpr const char* k_deviceFolder= "/dev";
inline constexpr const char* k_deviceNodePrefix= "video";

/// ioctl that retries when a signal interrupts the call
int retryIoctl(int fd, unsigned long request, void* arg);
} // namespace V4L2DeviceUtils
