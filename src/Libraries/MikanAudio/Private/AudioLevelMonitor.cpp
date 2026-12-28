// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "AudioLevelMonitor.h"
#include "AudioPeak.h"
#include "Logger.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <utility>

namespace
{
constexpr int64_t k_noBufferTimeUs= INT64_MIN;

int64_t getMonitorSteadyClockUs()
{
	return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch())
		.count();
}

void raiseAtomicPeak(std::atomic<float>& peak, float value)
{
	float heldPeak= peak.load();
	while (value > heldPeak && !peak.compare_exchange_weak(heldPeak, value))
	{
	}
}

// Where the thread stands with its stream, apart from whether buffers arrive
enum class eMonitorPhase : int
{
	Opening,
	Open,
	Failed
};
} // namespace

struct AudioLevelMonitor::Impl
{
	// The listener of one stream. It outlives its stream, and ignores any call once its
	// stream has been told to stop.
	struct StreamListener : public IAudioCaptureListener
	{
		StreamListener(Impl& inMonitor, const AudioStreamFormat& inFormat)
			: monitor(inMonitor)
			, format(inFormat)
		{
		}

		void onAudioBuffer(const AudioCaptureBuffer& buffer) override
		{
			if (!bActive || buffer.frameCount == 0)
				return;

			monitor.onBuffer(measureAudioPeak(buffer.frames, buffer.frameCount, format));
		}

		void onAudioDeviceLost(int64_t /*timeUs*/) override
		{
			if (bActive)
			{
				monitor.onDeviceLost();
			}
		}

		Impl& monitor;
		AudioStreamFormat format;
		std::atomic<bool> bActive= true;
	};

	Impl(const AudioCaptureRequest& inRequest, StreamOpener inOpener, DefaultDeviceReader inReader,
		 int64_t inRetryIntervalUs)
		: request(inRequest)
		, opener(std::move(inOpener))
		, defaultDeviceReader(std::move(inReader))
		, retryIntervalUs(inRetryIntervalUs)
	{
		request.bRenderSilence= false;
		if (!opener)
		{
			opener= &AudioCapture::openStream;
		}
		if (!defaultDeviceReader)
		{
			defaultDeviceReader= &AudioCapture::getDefaultDeviceId;
		}
	}

	void start() { thread= std::thread(&Impl::threadMain, this); }

	void requestStop()
	{
		{
			std::lock_guard<std::mutex> lock(waitMutex);
			bStopRequested= true;
		}
		waitCondition.notify_all();
	}

	void join()
	{
		if (thread.joinable())
		{
			thread.join();
		}
	}

	// Capture thread
	void onBuffer(float bufferPeak)
	{
		lastBufferUs= getMonitorSteadyClockUs();
		raiseAtomicPeak(peak, bufferPeak);
	}

	// Capture thread
	void onDeviceLost()
	{
		{
			std::lock_guard<std::mutex> lock(waitMutex);
			bLostPending= true;
		}
		waitCondition.notify_all();
	}

	float takePeak()
	{
		const float takenPeak= peak.exchange(0.f);
		const int64_t bufferUs= lastBufferUs;
		if (bufferUs == k_noBufferTimeUs || getMonitorSteadyClockUs() - bufferUs >= k_silentStreamUs)
			return 0.f;

		return takenPeak;
	}

	eAudioLevelMonitorState getState() const
	{
		switch (phase.load())
		{
		case eMonitorPhase::Failed:
			return eAudioLevelMonitorState::Failed;
		case eMonitorPhase::Opening:
			return eAudioLevelMonitorState::Opening;
		default:
			break;
		}

		const int64_t nowUs= getMonitorSteadyClockUs();
		const int64_t bufferUs= lastBufferUs;
		if (bufferUs != k_noBufferTimeUs)
		{
			return nowUs - bufferUs < k_silentStreamUs ? eAudioLevelMonitorState::Receiving
													   : eAudioLevelMonitorState::SilentStream;
		}

		return nowUs - openedAtUs < k_silentStreamUs ? eAudioLevelMonitorState::Opening
													 : eAudioLevelMonitorState::SilentStream;
	}

	std::string getError() const
	{
		if (phase != eMonitorPhase::Failed)
			return std::string();

		std::lock_guard<std::mutex> lock(errorMutex);
		return error;
	}

	// Waits the retry interval, or less when a stop is requested or the device is lost
	void waitForRetry()
	{
		std::unique_lock<std::mutex> lock(waitMutex);
		waitCondition.wait_for(lock, std::chrono::microseconds(retryIntervalUs),
							   [this]() { return bStopRequested || bLostPending; });
	}

	std::string describeRequest() const
	{
		if (!request.deviceId.empty())
			return "the audio device " + request.deviceId;

		return request.kind == eAudioStemKind::Input ? "the default input device" : "the default output device";
	}

	void setFailed(const std::string& reason)
	{
		{
			std::lock_guard<std::mutex> lock(errorMutex);
			error= reason;
		}
		phase= eMonitorPhase::Failed;

		// A retry failing the way the last one did adds nothing to the log
		if (reason != lastLoggedError)
		{
			MIKAN_MT_LOG_WARNING("AudioLevelMonitor") << "Cannot meter " << describeRequest() << ": " << reason;
			lastLoggedError= reason;
		}
	}

	// Monitor thread. True with the stream started, false with the reason in outError.
	bool openStream(std::string& outError)
	{
		std::string defaultId;
		if (request.deviceId.empty())
		{
			defaultId= defaultDeviceReader(request.kind);
		}

		std::unique_ptr<IAudioCaptureStream> openedStream= opener(request, outError);
		if (bStopRequested)
		{
			// The stream was never started, so it goes without a stop
			openedStream.reset();
			outError.clear();
			return false;
		}
		if (!openedStream)
		{
			if (outError.empty())
			{
				outError= "Could not open " + describeRequest();
			}
			return false;
		}

		std::unique_ptr<StreamListener> openedListener=
			std::make_unique<StreamListener>(*this, openedStream->getFormat());
		{
			std::lock_guard<std::mutex> lock(waitMutex);
			bLostPending= false;
		}
		lastBufferUs= k_noBufferTimeUs;
		peak= 0.f;
		openedAtUs= getMonitorSteadyClockUs();
		if (!openedStream->start(openedListener.get()))
		{
			outError= "Could not start capturing " + openedStream->getDeviceName();
			openedListener->bActive= false;
			openedStream->stop();
			openedStream.reset();
			// A loss reported by the failed start would cut the retry wait short
			std::lock_guard<std::mutex> lock(waitMutex);
			bLostPending= false;
			return false;
		}

		stream= std::move(openedStream);
		listener= std::move(openedListener);
		openedDefaultId= defaultId;
		deviceName= stream->getDeviceName();
		phase= eMonitorPhase::Open;
		lastLoggedError.clear();
		MIKAN_MT_LOG_INFO("AudioLevelMonitor") << "Metering " << deviceName;
		return true;
	}

	// Monitor thread. The listener goes quiet before the stop, and outlives the stream.
	void closeStream()
	{
		if (listener)
		{
			listener->bActive= false;
		}
		if (stream)
		{
			stream->stop();
			stream.reset();
		}
		listener.reset();

		{
			std::lock_guard<std::mutex> lock(waitMutex);
			bLostPending= false;
		}
		lastBufferUs= k_noBufferTimeUs;
		peak= 0.f;
	}

	// Monitor thread. True when the default device is no longer the one the stream opened.
	bool hasDefaultDeviceChanged()
	{
		if (!request.deviceId.empty())
			return false;

		const std::string defaultId= defaultDeviceReader(request.kind);
		// An empty read says nothing about the default
		if (defaultId.empty() || defaultId == openedDefaultId)
			return false;

		// The default was unknown when the stream opened, and the stream is taken to be on it
		if (openedDefaultId.empty())
		{
			openedDefaultId= defaultId;
			return false;
		}

		return true;
	}

	void threadMain()
	{
		while (!bStopRequested)
		{
			if (!stream)
			{
				std::string openError;
				if (!openStream(openError))
				{
					if (bStopRequested)
						break;

					setFailed(openError);
					waitForRetry();
					continue;
				}
			}

			waitForRetry();
			if (bStopRequested)
				break;

			bool bLost= false;
			{
				std::lock_guard<std::mutex> lock(waitMutex);
				bLost= bLostPending;
			}
			if (bLost || stream->isDeviceLost())
			{
				closeStream();
				setFailed("Lost " + deviceName);
				waitForRetry();
				continue;
			}

			if (hasDefaultDeviceChanged())
			{
				MIKAN_MT_LOG_INFO("AudioLevelMonitor")
					<< "The default device changed from " << deviceName << ", so the meter reopens";
				closeStream();
				phase= eMonitorPhase::Opening;
			}
		}

		closeStream();
		bStopped= true;
	}

	AudioCaptureRequest request;
	StreamOpener opener;
	DefaultDeviceReader defaultDeviceReader;
	int64_t retryIntervalUs= k_defaultRetryIntervalUs;

	std::thread thread;
	std::atomic<bool> bStopped= false;

	// A stop request and a lost device both cut the retry wait short
	std::mutex waitMutex;
	std::condition_variable waitCondition;
	std::atomic<bool> bStopRequested= false;
	bool bLostPending= false;

	// Read by the owner's thread
	std::atomic<eMonitorPhase> phase= eMonitorPhase::Opening;
	std::atomic<int64_t> openedAtUs= 0;
	std::atomic<int64_t> lastBufferUs= k_noBufferTimeUs;
	std::atomic<float> peak= 0.f;
	mutable std::mutex errorMutex;
	std::string error;

	// Monitor thread only
	std::unique_ptr<IAudioCaptureStream> stream;
	std::unique_ptr<StreamListener> listener;
	std::string openedDefaultId;
	std::string deviceName;
	std::string lastLoggedError;
};

AudioLevelMonitor::AudioLevelMonitor(const AudioCaptureRequest& request, StreamOpener opener,
									 DefaultDeviceReader defaultDeviceReader, int64_t retryIntervalUs)
	: m_impl(std::make_unique<Impl>(request, std::move(opener), std::move(defaultDeviceReader), retryIntervalUs))
{
	m_impl->start();
}

AudioLevelMonitor::~AudioLevelMonitor()
{
	m_impl->requestStop();
	m_impl->join();
}

void AudioLevelMonitor::requestStop() { m_impl->requestStop(); }

bool AudioLevelMonitor::isStopped() const { return m_impl->bStopped; }

float AudioLevelMonitor::takePeak() { return m_impl->takePeak(); }

eAudioLevelMonitorState AudioLevelMonitor::getState() const { return m_impl->getState(); }

std::string AudioLevelMonitor::getError() const { return m_impl->getError(); }
