#include "V4L2DeviceList.h"

#include "Logger.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <set>

#include <fcntl.h>
#include <linux/videodev2.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace
{
const char* k_stableNameFolder= "/dev/v4l/by-id";

void appendFormatModes(int fd, const v4l2_fmtdesc& formatDesc, const char* formatName, V4L2DeviceInfo& deviceInfo)
{
	v4l2_frmsizeenum frameSize= {};
	frameSize.pixel_format= formatDesc.pixelformat;

	for (frameSize.index= 0; V4L2DeviceUtils::retryIoctl(fd, VIDIOC_ENUM_FRAMESIZES, &frameSize) == 0;
		 ++frameSize.index)
	{
		// Webcams and capture cards list discrete sizes. A stepwise range names
		// no particular mode to offer.
		if (frameSize.type != V4L2_FRMSIZE_TYPE_DISCRETE)
			break;

		v4l2_frmivalenum frameInterval= {};
		frameInterval.pixel_format= formatDesc.pixelformat;
		frameInterval.width= frameSize.discrete.width;
		frameInterval.height= frameSize.discrete.height;

		for (frameInterval.index= 0; V4L2DeviceUtils::retryIoctl(fd, VIDIOC_ENUM_FRAMEINTERVALS, &frameInterval) == 0;
			 ++frameInterval.index)
		{
			if (frameInterval.type != V4L2_FRMIVAL_TYPE_DISCRETE)
				break;

			V4L2DeviceFormatInfo formatInfo;
			formatInfo.pixelFormat= formatDesc.pixelformat;
			formatInfo.formatName= formatName;
			formatInfo.width= (int)frameSize.discrete.width;
			formatInfo.height= (int)frameSize.discrete.height;
			// The driver reports the time one frame takes, which is the frame rate inverted
			formatInfo.frameRateNumerator= (int)frameInterval.discrete.denominator;
			formatInfo.frameRateDenominator= (int)frameInterval.discrete.numerator;
			formatInfo.modeName=
				V4L2FormatUtils::makeVideoModeName(formatInfo.width, formatInfo.height, formatInfo.frameRateNumerator,
												   formatInfo.frameRateDenominator, formatInfo.formatName);

			// Ask what the driver would deliver for this mode, without changing the device
			v4l2_format tryFormat= {};
			tryFormat.type= V4L2_BUF_TYPE_VIDEO_CAPTURE;
			tryFormat.fmt.pix.width= frameSize.discrete.width;
			tryFormat.fmt.pix.height= frameSize.discrete.height;
			tryFormat.fmt.pix.pixelformat= formatDesc.pixelformat;
			tryFormat.fmt.pix.field= V4L2_FIELD_ANY;
			if (V4L2DeviceUtils::retryIoctl(fd, VIDIOC_TRY_FMT, &tryFormat) == 0)
			{
				formatInfo.colorimetry= V4L2FormatUtils::makeColorimetry(
					formatDesc.pixelformat, tryFormat.fmt.pix.colorspace, tryFormat.fmt.pix.ycbcr_enc,
					tryFormat.fmt.pix.quantization, tryFormat.fmt.pix.xfer_func);
			}

			deviceInfo.formats.push_back(formatInfo);
		}
	}
}

bool fetchDeviceInfo(const std::string& devicePath, const std::string& deviceNode, V4L2DeviceInfo& outDeviceInfo)
{
	const int fd= open(deviceNode.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0)
	{
		MIKAN_LOG_WARNING("V4L2DeviceList") << "Unable to open " << deviceNode << ": " << strerror(errno);
		return false;
	}

	bool bIsCaptureDevice= false;

	v4l2_capability capability= {};
	if (V4L2DeviceUtils::retryIoctl(fd, VIDIOC_QUERYCAP, &capability) == 0)
	{
		// A camera has more than one node, and only one of them captures video.
		// device_caps describes this node, where capabilities describes the whole device.
		const uint32_t nodeCaps=
			(capability.capabilities & V4L2_CAP_DEVICE_CAPS) ? capability.device_caps : capability.capabilities;

		if ((nodeCaps & V4L2_CAP_VIDEO_CAPTURE) && (nodeCaps & V4L2_CAP_STREAMING))
		{
			outDeviceInfo.devicePath= devicePath;
			outDeviceInfo.deviceNode= deviceNode;
			outDeviceInfo.friendlyName= reinterpret_cast<const char*>(capability.card);
			outDeviceInfo.formats.clear();

			v4l2_fmtdesc formatDesc= {};
			formatDesc.type= V4L2_BUF_TYPE_VIDEO_CAPTURE;
			for (formatDesc.index= 0; V4L2DeviceUtils::retryIoctl(fd, VIDIOC_ENUM_FMT, &formatDesc) == 0;
				 ++formatDesc.index)
			{
				const char* formatName= V4L2FormatUtils::getSupportedFormatName(formatDesc.pixelformat);
				if (formatName != nullptr)
				{
					appendFormatModes(fd, formatDesc, formatName, outDeviceInfo);
				}
			}

			bIsCaptureDevice= !outDeviceInfo.formats.empty();
		}
	}

	close(fd);

	return bIsCaptureDevice;
}
} // namespace

namespace V4L2DeviceUtils
{
int retryIoctl(int fd, unsigned long request, void* arg)
{
	int result;

	do
	{
		result= ioctl(fd, request, arg);
	} while (result == -1 && errno == EINTR);

	return result;
}
} // namespace V4L2DeviceUtils

void V4L2DeviceList::rebuild()
{
	m_devices.clear();

	std::error_code errorCode;
	std::set<std::string> namedNodes;

	// The names under by-id come from the camera's USB identity and serial
	// number, so they stay the same across replugging and reboots, where the
	// videoN numbers are handed out in arrival order
	std::vector<std::filesystem::path> stableNames;
	for (const auto& entry : std::filesystem::directory_iterator(k_stableNameFolder, errorCode))
	{
		stableNames.push_back(entry.path());
	}
	std::sort(stableNames.begin(), stableNames.end());

	for (const std::filesystem::path& stableName : stableNames)
	{
		const std::filesystem::path deviceNode= std::filesystem::canonical(stableName, errorCode);
		if (errorCode)
			continue;

		namedNodes.insert(deviceNode.string());

		V4L2DeviceInfo deviceInfo;
		if (fetchDeviceInfo(stableName.string(), deviceNode.string(), deviceInfo))
		{
			m_devices.push_back(deviceInfo);
		}
	}

	// A node with no stable name (a virtual camera, or a system without the
	// udev rules that make them) is listed by its node
	std::vector<std::filesystem::path> deviceNodes;
	for (const auto& entry : std::filesystem::directory_iterator(V4L2DeviceUtils::k_deviceFolder, errorCode))
	{
		if (entry.path().filename().string().rfind(V4L2DeviceUtils::k_deviceNodePrefix, 0) == 0)
		{
			deviceNodes.push_back(entry.path());
		}
	}
	std::sort(deviceNodes.begin(), deviceNodes.end());

	for (const std::filesystem::path& deviceNode : deviceNodes)
	{
		if (namedNodes.count(deviceNode.string()) > 0)
			continue;

		V4L2DeviceInfo deviceInfo;
		if (fetchDeviceInfo(deviceNode.string(), deviceNode.string(), deviceInfo))
		{
			m_devices.push_back(deviceInfo);
		}
	}
}

bool V4L2DeviceList::isDevicePresent(const std::string& devicePath) const
{
	return std::any_of(m_devices.begin(), m_devices.end(),
					   [&devicePath](const V4L2DeviceInfo& deviceInfo) { return deviceInfo.devicePath == devicePath; });
}
