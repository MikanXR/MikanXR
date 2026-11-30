#pragma once

#include "IUsbVideoDevice.h"
#include "V4L2DeviceInfo.h"

#include <memory>
#include <mutex>
#include <set>

class MikanV4L2VideoDevice : public IUsbVideoDevice
{
public:
	explicit MikanV4L2VideoDevice(const V4L2DeviceInfo& deviceInfo);
	virtual ~MikanV4L2VideoDevice();

	// -- Device Listener
	virtual void addListener(IUsbVideoDeviceListener* listener) override;
	virtual void removeListener(IUsbVideoDeviceListener* listener) override;

	// -- Device Properties
	virtual const char* getDevicePath() const override;
	virtual const char* getFriendlyName() const override;

	// -- Device Activation
	virtual bool getIsOpen() const override;
	virtual bool open() override;
	virtual void close() override;

	// -- Video Mode
	virtual size_t getAvailableVideoModesCount() const override;
	virtual bool getVideoModeProperties(size_t index, UsbVideoModeProperties& outProperties) const override;
	virtual int getVideoModeIndex() const override;
	virtual const char* getVideoModeName() const override;
	virtual bool setVideoModeByName(const char* szVideoModeName) override;
	virtual bool setVideoModeByIndex(size_t index) override;

	// -- Camera Settings
	virtual bool isVideoSettingSupported(const eVideoSettingType property_type) const override;
	virtual bool getVideoSettingConstraint(const eVideoSettingType property_type,
										   VideoSettingConstraint& outConstraint) const override;
	virtual void setVideoSetting(const eVideoSettingType property_type, int desired_value) override;
	virtual int getVideoSetting(const eVideoSettingType property_type) const override;

	// -- Video Streaming
	virtual eVideoStreamingStatus startVideoStream() override;
	virtual eVideoStreamingStatus getVideoStreamingStatus() const override;
	virtual void stopVideoStream() override;

	/// True once capture has ended on its own, which is how an unplugged camera shows up
	bool hasStreamFailed() const;

	void notifyVideoDeviceDisconnected();
	void notifyVideoFrameReceived(const UsbVideoFrameBuffer& bufferInfo);

protected:
	void notifyVideoModePropertiesChanged();

private:
	V4L2DeviceInfo m_deviceInfo;
	int m_currentVideoModeIndex= -1;
	int m_deviceFd= -1;
	std::unique_ptr<class V4L2VideoFrameStream> m_frameStream;

	// Mutated on the main thread, walked on the receive thread for every frame
	std::mutex m_listenerMutex;
	std::set<IUsbVideoDeviceListener*> m_listeners;
};
