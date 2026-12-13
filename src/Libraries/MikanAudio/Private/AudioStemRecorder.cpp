#include "AudioStemRecorder.h"
#include "AudioStemAligner.h"
#include "AudioStemWriter.h"
#include "Logger.h"

#include "readerwriterqueue.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <system_error>
#include <thread>
#include <utility>

namespace
{
// The pool of queue entries between the capture thread and the writer thread. At the
// usual 10 ms device period it covers a writer stall of 2.5 s.
constexpr size_t k_audioQueueEntryCount= 256;
// An entry holds up to 20 ms of frames, and a longer capture buffer spans several entries
constexpr uint32_t k_audioQueueEntriesPerSecond= 50;
// How long the writer thread waits for an entry before it looks for plate zero and stop again
constexpr int64_t k_audioWriterWaitUs= 10000;

struct AudioQueueEntry
{
	// Sized once at open, so the capture thread only copies into it
	std::vector<uint8_t> bytes;
	uint64_t frameCount= 0;
	int64_t firstSampleTimeUs= 0;
	bool bDiscontinuity= false;
};

using FreeEntryQueue= moodycamel::ReaderWriterQueue<AudioQueueEntry*>;
using FilledEntryQueue= moodycamel::BlockingReaderWriterQueue<AudioQueueEntry*>;
} // namespace

struct AudioStemRecorder::Impl : public IAudioCaptureListener
{
	Impl()
		: freeEntries(std::make_unique<FreeEntryQueue>(k_audioQueueEntryCount))
		, filledEntries(std::make_unique<FilledEntryQueue>(k_audioQueueEntryCount))
	{
	}

	~Impl() override { stopThreads(); }

	bool open(std::unique_ptr<IAudioCaptureStream> captureStream, const std::filesystem::path& path,
			  std::string& outError)
	{
		if (!captureStream)
		{
			outError= "No capture stream to record";
			return false;
		}

		format= captureStream->getFormat();
		deviceName= captureStream->getDeviceName();
		stemPath= path;
		if (!format.isValid())
		{
			outError= "The capture stream of " + deviceName + " has no valid format";
			return false;
		}

		if (!writer.open(stemPath, format))
		{
			outError= "Could not create the stem file for " + deviceName;
			removeStemFile();
			return false;
		}

		aligner= std::make_unique<AudioStemAligner>(format, &writer);

		entryFrameCapacity= std::max<uint64_t>(format.sampleRate / k_audioQueueEntriesPerSecond, 1);
		entries.resize(k_audioQueueEntryCount);
		for (AudioQueueEntry& entry : entries)
		{
			entry.bytes.resize(entryFrameCapacity * format.getBytesPerFrame());
			freeEntries->try_enqueue(&entry);
		}

		writerThread= std::thread(&Impl::writerThreadMain, this);

		stream= std::move(captureStream);
		if (!stream->start(this))
		{
			outError= "Could not start capturing " + deviceName;
			stopThreads();
			writer.close();
			removeStemFile();
			stream.reset();
			return false;
		}

		bOpen= true;
		return true;
	}

	AudioStemRecorderResult finish(int64_t endTimeUs)
	{
		AudioStemRecorderResult result;
		if (!bOpen)
			return result;

		stopThreads();
		applyPlateZero();

		result.deviceName= deviceName;
		result.format= format;
		result.buffersDropped= buffersDropped;
		result.bDeviceLost= getDeviceLost();

		aligner->finish(endTimeUs);
		if (bPlateZeroApplied)
		{
			result.bSuccess= writer.close();
			result.frameCount= writer.getFramesWritten();
			result.steadyAnchors= aligner->getAnchors();
			result.silenceFramesInserted= aligner->getSilenceFramesInserted();
		}
		else
		{
			// With no plate zero there is no frame 0 to align the stem to
			writer.close();
			removeStemFile();
		}

		if (!result.bSuccess && bPlateZeroApplied)
		{
			MIKAN_MT_LOG_ERROR("AudioStemRecorder::finish") << "Could not write the whole stem of " << deviceName;
		}

		stream.reset();
		bOpen= false;
		return result;
	}

	void cancel()
	{
		if (!bOpen)
			return;

		stopThreads();
		writer.close();
		removeStemFile();
		stream.reset();
		bOpen= false;
	}

	void setPlateZero(int64_t timeUs)
	{
		if (bPlateZeroClaimed.exchange(true))
			return;

		plateZeroUs.store(timeUs);
		bPlateZeroReady.store(true, std::memory_order_release);
	}

	bool getDeviceLost() const { return bDeviceLost || (stream && stream->isDeviceLost()); }

	// Runs on the capture thread, which must never wait: a buffer finding no free entry is dropped
	void onAudioBuffer(const AudioCaptureBuffer& buffer) override
	{
		if (buffer.frameCount == 0)
			return;

		if (firstSampleTimeUs.load() == AudioStemRecorder::k_noSampleTimeUs)
		{
			firstSampleTimeUs= buffer.firstSampleTimeUs;
		}
		const uint32_t bytesPerFrame= format.getBytesPerFrame();
		const uint8_t* sourceBytes= buffer.bSilent ? nullptr : static_cast<const uint8_t*>(buffer.frames);

		// The first entry after a drop marks the break, so the aligner fills it even when it is short
		const bool bDiscontinuity= buffer.bDiscontinuity || bDropPending;
		uint64_t frameOffset= 0;
		while (frameOffset < buffer.frameCount)
		{
			AudioQueueEntry* entry= nullptr;
			if (!freeEntries->try_dequeue(entry))
			{
				++buffersDropped;
				bDropPending= true;
				return;
			}

			const uint64_t entryFrames= std::min(entryFrameCapacity, buffer.frameCount - frameOffset);
			const size_t entryBytes= static_cast<size_t>(entryFrames * bytesPerFrame);
			if (sourceBytes != nullptr)
			{
				std::memcpy(entry->bytes.data(), sourceBytes + frameOffset * bytesPerFrame, entryBytes);
			}
			else
			{
				std::memset(entry->bytes.data(), 0, entryBytes);
			}
			entry->frameCount= entryFrames;
			entry->firstSampleTimeUs=
				buffer.firstSampleTimeUs + static_cast<int64_t>(frameOffset * 1000000ull / format.sampleRate);
			entry->bDiscontinuity= bDiscontinuity && frameOffset == 0;

			// Every entry fits in the filled queue, since both hold the whole pool
			filledEntries->try_enqueue(entry);
			frameOffset+= entryFrames;
		}

		bDropPending= false;
	}

	void onAudioDeviceLost(int64_t timeUs) override
	{
		bDeviceLost= true;
		MIKAN_MT_LOG_WARNING("AudioStemRecorder::onAudioDeviceLost")
			<< "Lost " << deviceName << " at " << timeUs << " us, the stem is padded with silence to its end";
	}

	void writerThreadMain()
	{
		for (;;)
		{
			// Read before the wait, so the queue is drained once more after the capture thread has ended
			const bool bStopping= bStopWriter;
			applyPlateZero();

			AudioQueueEntry* entry= nullptr;
			if (filledEntries->wait_dequeue_timed(entry, k_audioWriterWaitUs))
			{
				aligner->pushBuffer(entry->bytes.data(), entry->frameCount, entry->firstSampleTimeUs,
									entry->bDiscontinuity);
				freeEntries->try_enqueue(entry);
			}
			else if (bStopping)
			{
				return;
			}
		}
	}

	// On the writer thread while it runs, and on the caller's thread after it has ended
	void applyPlateZero()
	{
		if (bPlateZeroApplied || !bPlateZeroReady.load(std::memory_order_acquire))
			return;

		aligner->setPlateZero(plateZeroUs.load());
		bPlateZeroApplied= true;
	}

	void stopThreads()
	{
		if (stream)
		{
			stream->stop();
		}

		bStopWriter= true;
		if (writerThread.joinable())
		{
			writerThread.join();
		}
	}

	void removeStemFile()
	{
		std::error_code ec;
		std::filesystem::remove(stemPath, ec);
	}

	std::unique_ptr<IAudioCaptureStream> stream;
	std::filesystem::path stemPath;
	AudioStreamFormat format;
	std::string deviceName;
	bool bOpen= false;

	AudioStemWriter writer;
	std::unique_ptr<AudioStemAligner> aligner;

	std::vector<AudioQueueEntry> entries;
	uint64_t entryFrameCapacity= 0;
	// Free entries go from the writer thread to the capture thread, filled ones back. Each queue
	// is cache line aligned, so it is held apart rather than padding the recorder.
	std::unique_ptr<FreeEntryQueue> freeEntries;
	std::unique_ptr<FilledEntryQueue> filledEntries;

	std::thread writerThread;
	std::atomic<bool> bStopWriter= false;

	std::atomic<bool> bPlateZeroClaimed= false;
	std::atomic<bool> bPlateZeroReady= false;
	std::atomic<int64_t> plateZeroUs= 0;
	// Writer thread only, until it has ended
	bool bPlateZeroApplied= false;

	std::atomic<uint64_t> buffersDropped= 0;
	std::atomic<bool> bDeviceLost= false;
	std::atomic<int64_t> firstSampleTimeUs= AudioStemRecorder::k_noSampleTimeUs;
	// Capture thread only
	bool bDropPending= false;
};

AudioStemRecorder::AudioStemRecorder()
	: m_impl(std::make_unique<Impl>())
{
}

AudioStemRecorder::~AudioStemRecorder()
{
	// A recorder destroyed before finish leaves no file
	m_impl->cancel();
}

bool AudioStemRecorder::open(const AudioCaptureRequest& request, const std::filesystem::path& stemPath,
							 std::string& outError)
{
	if (isOpen())
	{
		outError= "The recorder is already open";
		return false;
	}

	std::unique_ptr<IAudioCaptureStream> stream= AudioCapture::openStream(request, outError);
	if (!stream)
		return false;

	return open(std::move(stream), stemPath, outError);
}

bool AudioStemRecorder::open(std::unique_ptr<IAudioCaptureStream> stream, const std::filesystem::path& stemPath,
							 std::string& outError)
{
	if (isOpen())
	{
		outError= "The recorder is already open";
		return false;
	}

	// Each recording starts from fresh state
	m_impl= std::make_unique<Impl>();
	return m_impl->open(std::move(stream), stemPath, outError);
}

bool AudioStemRecorder::isOpen() const { return m_impl->bOpen; }

const AudioStreamFormat& AudioStemRecorder::getFormat() const { return m_impl->format; }

const std::string& AudioStemRecorder::getDeviceName() const { return m_impl->deviceName; }

bool AudioStemRecorder::isDeviceLost() const { return m_impl->getDeviceLost(); }

int64_t AudioStemRecorder::getFirstSampleTimeUs() const { return m_impl->firstSampleTimeUs; }

void AudioStemRecorder::setPlateZero(int64_t timeUs) { m_impl->setPlateZero(timeUs); }

AudioStemRecorderResult AudioStemRecorder::finish(int64_t endTimeUs) { return m_impl->finish(endTimeUs); }

void AudioStemRecorder::cancel() { m_impl->cancel(); }
