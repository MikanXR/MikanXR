#pragma once

#include "IUsbVideoDevice.h"
#include "V4L2DeviceInfo.h"
#include "V4L2JpegDecoder.h"
#include "WorkerThread.h"

#include <atomic>
#include <vector>

/// The streaming half of an open capture device: the driver's memory-mapped
/// buffers and the thread that waits on them and hands each frame to the device
class V4L2VideoFrameStream : public WorkerThread
{
public:
	enum class State : int
	{
		Stopped,
		Running,
		Failed
	};

	/// bytesPerLine is the row stride the driver negotiated for the mode
	V4L2VideoFrameStream(class MikanV4L2VideoDevice* ownerDevice, int deviceFd, const V4L2DeviceFormatInfo& format,
						 size_t bytesPerLine);
	virtual ~V4L2VideoFrameStream();

	bool start();
	/// Returns once the receive thread has ended, so no frame is in delivery afterwards
	void stop();

	State getState() const { return m_state.load(); }

protected:
	virtual bool doWork() override;

private:
	struct MappedBuffer
	{
		void* start= nullptr;
		size_t length= 0;
	};

	bool mapBuffers();
	void unmapBuffers();
	void deliverFrame(const uint8_t* data, size_t byteCount);

	class MikanV4L2VideoDevice* m_ownerDevice;
	int m_deviceFd;
	V4L2DeviceFormatInfo m_format;
	size_t m_bytesPerLine;
	std::vector<MappedBuffer> m_buffers;
	V4L2JpegDecoder m_jpegDecoder;
	std::atomic<State> m_state{State::Stopped};
	bool m_bStreamOn= false;
};
