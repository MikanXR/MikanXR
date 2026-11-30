#include "MikanV4L2VideoDevice.h"

#include "Logger.h"
#include "V4L2DeviceList.h"
#include "V4L2VideoFrameStream.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <filesystem>

#include <fcntl.h>
#include <linux/videodev2.h>
#include <unistd.h>

namespace
{
// A setting, and the control that hands it over to the camera's own
// adjustment. Writing the setting only takes effect while that is switched to manual.
struct V4L2SettingControl
{
	uint32_t controlId;
	uint32_t automaticControlId; // 0 when the setting has no automatic mode
	int manualValue;             // The automatic control's value that means "manual"
};

bool getSettingControl(const eVideoSettingType settingType, V4L2SettingControl& outControl)
{
	switch (settingType)
	{
	case eVideoSettingType::Brightness:
		outControl= {V4L2_CID_BRIGHTNESS, 0, 0};
		return true;
	case eVideoSettingType::Contrast:
		outControl= {V4L2_CID_CONTRAST, 0, 0};
		return true;
	case eVideoSettingType::Hue:
		outControl= {V4L2_CID_HUE, V4L2_CID_HUE_AUTO, 0};
		return true;
	case eVideoSettingType::Saturation:
		outControl= {V4L2_CID_SATURATION, 0, 0};
		return true;
	case eVideoSettingType::Sharpness:
		outControl= {V4L2_CID_SHARPNESS, 0, 0};
		return true;
	case eVideoSettingType::Gamma:
		outControl= {V4L2_CID_GAMMA, 0, 0};
		return true;
	case eVideoSettingType::WhiteBalance:
		outControl= {V4L2_CID_WHITE_BALANCE_TEMPERATURE, V4L2_CID_AUTO_WHITE_BALANCE, 0};
		return true;
	case eVideoSettingType::RedBalance:
		outControl= {V4L2_CID_RED_BALANCE, V4L2_CID_AUTO_WHITE_BALANCE, 0};
		return true;
	case eVideoSettingType::BlueBalance:
		outControl= {V4L2_CID_BLUE_BALANCE, V4L2_CID_AUTO_WHITE_BALANCE, 0};
		return true;
	case eVideoSettingType::Gain:
		outControl= {V4L2_CID_GAIN, V4L2_CID_AUTOGAIN, 0};
		return true;
	case eVideoSettingType::Pan:
		outControl= {V4L2_CID_PAN_ABSOLUTE, 0, 0};
		return true;
	case eVideoSettingType::Tilt:
		outControl= {V4L2_CID_TILT_ABSOLUTE, 0, 0};
		return true;
	case eVideoSettingType::Zoom:
		outControl= {V4L2_CID_ZOOM_ABSOLUTE, 0, 0};
		return true;
	case eVideoSettingType::Exposure:
		outControl= {V4L2_CID_EXPOSURE_ABSOLUTE, V4L2_CID_EXPOSURE_AUTO, V4L2_EXPOSURE_MANUAL};
		return true;
	case eVideoSettingType::Iris:
		outControl= {V4L2_CID_IRIS_ABSOLUTE, 0, 0};
		return true;
	case eVideoSettingType::Focus:
		outControl= {V4L2_CID_FOCUS_ABSOLUTE, V4L2_CID_FOCUS_AUTO, 0};
		return true;
	// V4L2 has no green balance and no roll
	default:
		return false;
	}
}
} // namespace

MikanV4L2VideoDevice::MikanV4L2VideoDevice(const V4L2DeviceInfo& deviceInfo)
	: m_deviceInfo(deviceInfo)
{
}

MikanV4L2VideoDevice::~MikanV4L2VideoDevice() { MikanV4L2VideoDevice::close(); }

// -- Device Listener
void MikanV4L2VideoDevice::addListener(IUsbVideoDeviceListener* listener)
{
	std::lock_guard<std::mutex> lock(m_listenerMutex);
	m_listeners.insert(listener);
}

// Takes the same lock the frame fan-out holds, so a listener removed here is
// never entered by a frame that was already being delivered
void MikanV4L2VideoDevice::removeListener(IUsbVideoDeviceListener* listener)
{
	std::lock_guard<std::mutex> lock(m_listenerMutex);
	m_listeners.erase(listener);
}

// -- Device Properties
const char* MikanV4L2VideoDevice::getDevicePath() const { return m_deviceInfo.devicePath.c_str(); }

const char* MikanV4L2VideoDevice::getFriendlyName() const { return m_deviceInfo.friendlyName.c_str(); }

// -- Device Activation
bool MikanV4L2VideoDevice::getIsOpen() const { return m_deviceFd >= 0; }

bool MikanV4L2VideoDevice::open()
{
	if (getIsOpen())
		return true;

	if (m_currentVideoModeIndex < 0 || m_currentVideoModeIndex >= (int)m_deviceInfo.formats.size())
	{
		MIKAN_LOG_ERROR("MikanV4L2VideoDevice::open") << "No video mode is set for " << m_deviceInfo.devicePath;
		return false;
	}

	// The stable name is resolved again here, since the node behind it gets a
	// new number when the camera is replugged
	std::error_code errorCode;
	const std::filesystem::path deviceNode= std::filesystem::canonical(m_deviceInfo.devicePath, errorCode);
	if (errorCode)
	{
		MIKAN_LOG_ERROR("MikanV4L2VideoDevice::open") << m_deviceInfo.devicePath << " is not present";
		return false;
	}

	const int fd= ::open(deviceNode.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0)
	{
		MIKAN_LOG_ERROR("MikanV4L2VideoDevice::open") << "Unable to open " << deviceNode << ": " << strerror(errno);
		return false;
	}

	const V4L2DeviceFormatInfo& formatInfo= m_deviceInfo.formats[m_currentVideoModeIndex];

	v4l2_format format= {};
	format.type= V4L2_BUF_TYPE_VIDEO_CAPTURE;
	format.fmt.pix.width= (uint32_t)formatInfo.width;
	format.fmt.pix.height= (uint32_t)formatInfo.height;
	format.fmt.pix.pixelformat= formatInfo.pixelFormat;
	format.fmt.pix.field= V4L2_FIELD_ANY;
	if (V4L2DeviceUtils::retryIoctl(fd, VIDIOC_S_FMT, &format) != 0)
	{
		// EBUSY here is another program holding the camera
		MIKAN_LOG_ERROR("MikanV4L2VideoDevice::open")
			<< "Unable to set mode " << formatInfo.modeName << " on " << deviceNode << ": " << strerror(errno);
		::close(fd);
		return false;
	}

	// A driver answers a mode it cannot do with the nearest one it can
	if (format.fmt.pix.pixelformat != formatInfo.pixelFormat || (int)format.fmt.pix.width != formatInfo.width
		|| (int)format.fmt.pix.height != formatInfo.height)
	{
		MIKAN_LOG_ERROR("MikanV4L2VideoDevice::open")
			<< deviceNode << " would not take mode " << formatInfo.modeName << " as asked";
		::close(fd);
		return false;
	}

	// The frame rate is a request. A camera that ignores it runs at its default for the size.
	v4l2_streamparm streamParameters= {};
	streamParameters.type= V4L2_BUF_TYPE_VIDEO_CAPTURE;
	streamParameters.parm.capture.timeperframe.numerator= (uint32_t)formatInfo.frameRateDenominator;
	streamParameters.parm.capture.timeperframe.denominator= (uint32_t)formatInfo.frameRateNumerator;
	if (V4L2DeviceUtils::retryIoctl(fd, VIDIOC_S_PARM, &streamParameters) != 0)
	{
		MIKAN_LOG_WARNING("MikanV4L2VideoDevice::open")
			<< deviceNode << " did not take the frame rate of " << formatInfo.modeName;
	}

	m_deviceFd= fd;
	m_frameStream= std::make_unique<V4L2VideoFrameStream>(this, fd, formatInfo, format.fmt.pix.bytesperline);

	MIKAN_LOG_INFO("MikanV4L2VideoDevice::open")
		<< "Opened " << m_deviceInfo.friendlyName << " at " << deviceNode << " in mode " << formatInfo.modeName;

	return true;
}

void MikanV4L2VideoDevice::close()
{
	// Stopping joins the receive thread, so no frame is in delivery once this returns
	if (m_frameStream)
	{
		m_frameStream->stop();
		m_frameStream.reset();
	}

	if (m_deviceFd >= 0)
	{
		::close(m_deviceFd);
		m_deviceFd= -1;
	}
}

// -- Video Mode
size_t MikanV4L2VideoDevice::getAvailableVideoModesCount() const { return m_deviceInfo.formats.size(); }

bool MikanV4L2VideoDevice::getVideoModeProperties(size_t index, UsbVideoModeProperties& outProperties) const
{
	if (index >= m_deviceInfo.formats.size())
		return false;

	const V4L2DeviceFormatInfo& formatInfo= m_deviceInfo.formats[index];

	outProperties.index= index;
	outProperties.name= formatInfo.modeName.c_str();
	outProperties.width= formatInfo.width;
	outProperties.height= formatInfo.height;
	outProperties.frame_rate_numerator= formatInfo.frameRateNumerator;
	outProperties.frame_rate_demonenator= formatInfo.frameRateDenominator;
	outProperties.format= formatInfo.formatName.c_str();
	outProperties.colorimetry= formatInfo.colorimetry;

	return true;
}

int MikanV4L2VideoDevice::getVideoModeIndex() const { return m_currentVideoModeIndex; }

const char* MikanV4L2VideoDevice::getVideoModeName() const
{
	if (m_currentVideoModeIndex >= 0 && m_currentVideoModeIndex < (int)m_deviceInfo.formats.size())
	{
		return m_deviceInfo.formats[m_currentVideoModeIndex].modeName.c_str();
	}

	return nullptr;
}

bool MikanV4L2VideoDevice::setVideoModeByName(const char* szVideoModeName)
{
	if (szVideoModeName == nullptr)
		return false;

	const int desiredModeIndex= m_deviceInfo.findFormatByName(szVideoModeName);
	if (desiredModeIndex < 0)
		return false;

	return setVideoModeByIndex((size_t)desiredModeIndex);
}

bool MikanV4L2VideoDevice::setVideoModeByIndex(size_t desiredModeIndex)
{
	if ((int)desiredModeIndex == m_currentVideoModeIndex || desiredModeIndex >= m_deviceInfo.formats.size())
		return false;

	// A mode is applied when the device is opened, so the owner reopens after this
	close();

	m_currentVideoModeIndex= (int)desiredModeIndex;

	notifyVideoModePropertiesChanged();

	return true;
}

// -- Camera Settings
bool MikanV4L2VideoDevice::isVideoSettingSupported(const eVideoSettingType property_type) const
{
	VideoSettingConstraint constraint;

	return getVideoSettingConstraint(property_type, constraint) && constraint.max_value > constraint.min_value;
}

bool MikanV4L2VideoDevice::getVideoSettingConstraint(const eVideoSettingType property_type,
													 VideoSettingConstraint& outConstraint) const
{
	V4L2SettingControl settingControl;
	if (!getIsOpen() || !getSettingControl(property_type, settingControl))
		return false;

	v4l2_queryctrl query= {};
	query.id= settingControl.controlId;
	if (V4L2DeviceUtils::retryIoctl(m_deviceFd, VIDIOC_QUERYCTRL, &query) != 0
		|| (query.flags & V4L2_CTRL_FLAG_DISABLED) != 0)
	{
		return false;
	}

	outConstraint.min_value= query.minimum;
	outConstraint.max_value= query.maximum;
	outConstraint.stepping_delta= query.step;
	outConstraint.default_value= query.default_value;
	outConstraint.is_automatic= false;

	if (settingControl.automaticControlId != 0)
	{
		v4l2_control automaticControl= {};
		automaticControl.id= settingControl.automaticControlId;
		if (V4L2DeviceUtils::retryIoctl(m_deviceFd, VIDIOC_G_CTRL, &automaticControl) == 0)
		{
			outConstraint.is_automatic= automaticControl.value != settingControl.manualValue;
		}
	}

	return true;
}

void MikanV4L2VideoDevice::setVideoSetting(const eVideoSettingType property_type, int desired_value)
{
	V4L2SettingControl settingControl;
	if (!getIsOpen() || !getSettingControl(property_type, settingControl))
		return;

	// A camera ignores a written value while it is adjusting the setting itself
	if (settingControl.automaticControlId != 0)
	{
		v4l2_control automaticControl= {};
		automaticControl.id= settingControl.automaticControlId;
		automaticControl.value= settingControl.manualValue;
		V4L2DeviceUtils::retryIoctl(m_deviceFd, VIDIOC_S_CTRL, &automaticControl);
	}

	v4l2_control control= {};
	control.id= settingControl.controlId;
	control.value= desired_value;
	if (V4L2DeviceUtils::retryIoctl(m_deviceFd, VIDIOC_S_CTRL, &control) != 0)
	{
		MIKAN_LOG_WARNING("MikanV4L2VideoDevice::setVideoSetting")
			<< m_deviceInfo.friendlyName << " refused control " << settingControl.controlId << " = " << desired_value
			<< ": " << strerror(errno);
	}
}

int MikanV4L2VideoDevice::getVideoSetting(const eVideoSettingType property_type) const
{
	V4L2SettingControl settingControl;
	if (!getIsOpen() || !getSettingControl(property_type, settingControl))
		return 0;

	v4l2_control control= {};
	control.id= settingControl.controlId;
	if (V4L2DeviceUtils::retryIoctl(m_deviceFd, VIDIOC_G_CTRL, &control) != 0)
		return 0;

	return control.value;
}

// -- Video Streaming
eVideoStreamingStatus MikanV4L2VideoDevice::startVideoStream()
{
	if (!getIsOpen())
		return eVideoStreamingStatus::failed;

	m_frameStream->start();

	return getVideoStreamingStatus();
}

eVideoStreamingStatus MikanV4L2VideoDevice::getVideoStreamingStatus() const
{
	if (!getIsOpen())
		return eVideoStreamingStatus::failed;

	switch (m_frameStream->getState())
	{
	case V4L2VideoFrameStream::State::Running:
		return eVideoStreamingStatus::started;
	case V4L2VideoFrameStream::State::Stopped:
		return eVideoStreamingStatus::stopped;
	case V4L2VideoFrameStream::State::Failed:
	default:
		return eVideoStreamingStatus::failed;
	}
}

void MikanV4L2VideoDevice::stopVideoStream()
{
	if (getIsOpen())
	{
		m_frameStream->stop();
	}
}

bool MikanV4L2VideoDevice::hasStreamFailed() const
{
	return m_frameStream && m_frameStream->getState() == V4L2VideoFrameStream::State::Failed;
}

// The main thread notifications walk a copy of the set, since a listener may
// remove itself in response
void MikanV4L2VideoDevice::notifyVideoDeviceDisconnected()
{
	close();

	std::set<IUsbVideoDeviceListener*> listeners;
	{
		std::lock_guard<std::mutex> lock(m_listenerMutex);
		listeners= m_listeners;
	}
	for (IUsbVideoDeviceListener* listener : listeners)
	{
		listener->notifyVideoDeviceDisconnected(this);
	}
}

void MikanV4L2VideoDevice::notifyVideoModePropertiesChanged()
{
	std::set<IUsbVideoDeviceListener*> listeners;
	{
		std::lock_guard<std::mutex> lock(m_listenerMutex);
		listeners= m_listeners;
	}
	for (IUsbVideoDeviceListener* listener : listeners)
	{
		listener->notifyVideoModePropertiesChanged(this);
	}
}

void MikanV4L2VideoDevice::notifyVideoFrameReceived(const UsbVideoFrameBuffer& bufferInfo)
{
	std::lock_guard<std::mutex> lock(m_listenerMutex);
	for (IUsbVideoDeviceListener* listener : m_listeners)
	{
		listener->notifyVideoFrameReceived(bufferInfo);
	}
}
