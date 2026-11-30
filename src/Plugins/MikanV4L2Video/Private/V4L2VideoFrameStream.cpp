#include "V4L2VideoFrameStream.h"

#include "Logger.h"
#include "MikanV4L2VideoDevice.h"
#include "V4L2DeviceList.h"

#include <cerrno>
#include <cstring>

#include <linux/videodev2.h>
#include <poll.h>
#include <sys/mman.h>

namespace
{
const unsigned int k_requestedBufferCount= 4;
const int k_pollTimeoutMilliseconds= 100;
} // namespace

V4L2VideoFrameStream::V4L2VideoFrameStream(MikanV4L2VideoDevice* ownerDevice, int deviceFd,
										   const V4L2DeviceFormatInfo& format, size_t bytesPerLine)
	: WorkerThread("V4L2VideoFrameStream")
	, m_ownerDevice(ownerDevice)
	, m_deviceFd(deviceFd)
	, m_format(format)
	, m_bytesPerLine(bytesPerLine)
{
}

V4L2VideoFrameStream::~V4L2VideoFrameStream() { V4L2VideoFrameStream::stop(); }

bool V4L2VideoFrameStream::start()
{
	if (m_state.load() == State::Running)
		return true;

	// A stream that failed still holds its buffers and its ended thread
	stop();

	if (!mapBuffers())
	{
		unmapBuffers();
		m_state.store(State::Failed);
		return false;
	}

	v4l2_buf_type bufferType= V4L2_BUF_TYPE_VIDEO_CAPTURE;
	if (V4L2DeviceUtils::retryIoctl(m_deviceFd, VIDIOC_STREAMON, &bufferType) != 0)
	{
		MIKAN_LOG_ERROR("V4L2VideoFrameStream::start") << "Unable to start streaming: " << strerror(errno);
		unmapBuffers();
		m_state.store(State::Failed);
		return false;
	}

	m_bStreamOn= true;
	m_state.store(State::Running);
	startThread();

	return true;
}

void V4L2VideoFrameStream::stop()
{
	stopThread();

	if (m_bStreamOn)
	{
		v4l2_buf_type bufferType= V4L2_BUF_TYPE_VIDEO_CAPTURE;
		V4L2DeviceUtils::retryIoctl(m_deviceFd, VIDIOC_STREAMOFF, &bufferType);
		m_bStreamOn= false;
	}

	unmapBuffers();
	m_state.store(State::Stopped);
}

bool V4L2VideoFrameStream::mapBuffers()
{
	v4l2_requestbuffers request= {};
	request.count= k_requestedBufferCount;
	request.type= V4L2_BUF_TYPE_VIDEO_CAPTURE;
	request.memory= V4L2_MEMORY_MMAP;
	if (V4L2DeviceUtils::retryIoctl(m_deviceFd, VIDIOC_REQBUFS, &request) != 0 || request.count == 0)
	{
		MIKAN_LOG_ERROR("V4L2VideoFrameStream::mapBuffers") << "Unable to allocate buffers: " << strerror(errno);
		return false;
	}

	for (unsigned int bufferIndex= 0; bufferIndex < request.count; ++bufferIndex)
	{
		v4l2_buffer buffer= {};
		buffer.type= V4L2_BUF_TYPE_VIDEO_CAPTURE;
		buffer.memory= V4L2_MEMORY_MMAP;
		buffer.index= bufferIndex;
		if (V4L2DeviceUtils::retryIoctl(m_deviceFd, VIDIOC_QUERYBUF, &buffer) != 0)
		{
			MIKAN_LOG_ERROR("V4L2VideoFrameStream::mapBuffers") << "Unable to query a buffer: " << strerror(errno);
			return false;
		}

		void* start= mmap(nullptr, buffer.length, PROT_READ | PROT_WRITE, MAP_SHARED, m_deviceFd, buffer.m.offset);
		if (start == MAP_FAILED)
		{
			MIKAN_LOG_ERROR("V4L2VideoFrameStream::mapBuffers") << "Unable to map a buffer: " << strerror(errno);
			return false;
		}

		MappedBuffer mappedBuffer;
		mappedBuffer.start= start;
		mappedBuffer.length= buffer.length;
		m_buffers.push_back(mappedBuffer);

		if (V4L2DeviceUtils::retryIoctl(m_deviceFd, VIDIOC_QBUF, &buffer) != 0)
		{
			MIKAN_LOG_ERROR("V4L2VideoFrameStream::mapBuffers") << "Unable to queue a buffer: " << strerror(errno);
			return false;
		}
	}

	return true;
}

void V4L2VideoFrameStream::unmapBuffers()
{
	for (const MappedBuffer& mappedBuffer : m_buffers)
	{
		munmap(mappedBuffer.start, mappedBuffer.length);
	}

	if (!m_buffers.empty())
	{
		// The driver keeps its buffers, and the format locked, until they are handed back
		v4l2_requestbuffers request= {};
		request.count= 0;
		request.type= V4L2_BUF_TYPE_VIDEO_CAPTURE;
		request.memory= V4L2_MEMORY_MMAP;
		V4L2DeviceUtils::retryIoctl(m_deviceFd, VIDIOC_REQBUFS, &request);

		m_buffers.clear();
	}
}

bool V4L2VideoFrameStream::doWork()
{
	pollfd pollTarget= {};
	pollTarget.fd= m_deviceFd;
	pollTarget.events= POLLIN;

	// The wait is bounded so a halt request is noticed while the camera is idle
	const int pollResult= poll(&pollTarget, 1, k_pollTimeoutMilliseconds);
	if (pollResult == 0 || (pollResult < 0 && errno == EINTR))
		return true;

	v4l2_buffer buffer= {};
	buffer.type= V4L2_BUF_TYPE_VIDEO_CAPTURE;
	buffer.memory= V4L2_MEMORY_MMAP;
	if (V4L2DeviceUtils::retryIoctl(m_deviceFd, VIDIOC_DQBUF, &buffer) != 0)
	{
		// EAGAIN is a wake with nothing ready, and EIO a frame the driver lost
		// and has already recovered from
		if (errno == EAGAIN || errno == EIO)
			return true;

		// Anything else is the device going away, most often ENODEV on unplug
		MIKAN_LOG_WARNING("V4L2VideoFrameStream") << "Capture ended: " << strerror(errno);
		m_state.store(State::Failed);
		return false;
	}

	if ((buffer.flags & V4L2_BUF_FLAG_ERROR) == 0 && buffer.bytesused > 0 && buffer.index < m_buffers.size())
	{
		deliverFrame(static_cast<const uint8_t*>(m_buffers[buffer.index].start), buffer.bytesused);
	}

	if (V4L2DeviceUtils::retryIoctl(m_deviceFd, VIDIOC_QBUF, &buffer) != 0)
	{
		MIKAN_LOG_WARNING("V4L2VideoFrameStream") << "Unable to requeue a buffer: " << strerror(errno);
		m_state.store(State::Failed);
		return false;
	}

	return true;
}

void V4L2VideoFrameStream::deliverFrame(const uint8_t* data, size_t byteCount)
{
	const int width= m_format.width;
	const int height= m_format.height;

	UsbVideoFrameBuffer frameBuffer= {};
	frameBuffer.data_format= eUSBVideoFrameBufferFormat::USBVideo_UNKNOWN;

	switch (m_format.pixelFormat)
	{
	case V4L2_PIX_FMT_YUYV:
	{
		const size_t stride= m_bytesPerLine != 0 ? m_bytesPerLine : (size_t)width * 2;
		if (byteCount < stride * (size_t)height)
			return;

		frameBuffer.data= data;
		frameBuffer.byte_count= byteCount;
		frameBuffer.data_format= eUSBVideoFrameBufferFormat::USBVideo_YUY2;
		frameBuffer.section_count= 1;
		frameBuffer.sections[0]= {width, height, stride, 0, stride * (size_t)height};
	}
	break;
	case V4L2_PIX_FMT_NV12:
	{
		// One buffer holding the luma rows, then half as many rows of interleaved chroma
		const size_t stride= m_bytesPerLine != 0 ? m_bytesPerLine : (size_t)width;
		const size_t lumaByteCount= stride * (size_t)height;
		const size_t chromaByteCount= stride * (size_t)(height / 2);
		if (byteCount < lumaByteCount + chromaByteCount)
			return;

		frameBuffer.data= data;
		frameBuffer.byte_count= byteCount;
		frameBuffer.data_format= eUSBVideoFrameBufferFormat::USBVideo_NV12;
		frameBuffer.section_count= 2;
		frameBuffer.sections[0]= {width, height, stride, 0, lumaByteCount};
		frameBuffer.sections[1]= {width, height / 2, stride, lumaByteCount, chromaByteCount};
	}
	break;
	case V4L2_PIX_FMT_MJPEG:
	{
		// A damaged frame is skipped, which leaves the previous one on screen
		if (!m_jpegDecoder.decode(data, byteCount, width, height))
			return;

		const size_t stride= (size_t)width * 3;

		frameBuffer.data= m_jpegDecoder.getPixels();
		frameBuffer.byte_count= m_jpegDecoder.getByteCount();
		frameBuffer.data_format= eUSBVideoFrameBufferFormat::USBVideo_RGB24;
		frameBuffer.section_count= 1;
		frameBuffer.sections[0]= {width, height, stride, 0, stride * (size_t)height};
	}
	break;
	default:
		return;
	}

	m_ownerDevice->notifyVideoFrameReceived(frameBuffer);
}
