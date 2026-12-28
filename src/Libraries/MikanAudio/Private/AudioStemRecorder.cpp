// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "AudioStemRecorder.h"
#include "AudioPeak.h"
#include "AudioStemAligner.h"
#include "AudioStemWriter.h"
#include "Logger.h"

#include "readerwriterqueue.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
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
// How long the writer thread waits for an entry before it looks for new segments, endings and stop again
constexpr int64_t k_audioWriterWaitUs= 10000;

struct AudioQueueEntry
{
	// Sized once at open, so the capture thread only copies into it
	std::vector<uint8_t> bytes;
	uint64_t frameCount= 0;
	int64_t firstSampleTimeUs= 0;
	bool bDiscontinuity= false;
};

// A buffer the writer thread has taken, kept for segments that begin in its past
struct AudioHistoryBuffer
{
	std::vector<uint8_t> bytes;
	uint64_t frameCount= 0;
	int64_t firstSampleTimeUs= 0;
	bool bDiscontinuity= false;
};

using FreeEntryQueue= moodycamel::ReaderWriterQueue<AudioQueueEntry*>;
using FilledEntryQueue= moodycamel::BlockingReaderWriterQueue<AudioQueueEntry*>;

int64_t getAudioSteadyClockUs()
{
	return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch())
		.count();
}
} // namespace

struct AudioStemRecorder::Impl : public IAudioCaptureListener
{
	struct Segment
	{
		int id= k_invalidSegmentId;
		std::filesystem::path stemPath;
		int64_t plateZeroUs= 0;
		uint64_t buffersDroppedAtBegin= 0;
		AudioStemWriter writer;
		// Made by the writer thread when it adopts the segment, and used by it alone
		std::unique_ptr<AudioStemAligner> aligner;

		// Under the recorder's segment mutex
		bool bEndRequested= false;
		int64_t endTimeUs= 0;
		bool bDone= false;
		AudioStemRecorderResult result;
	};
	using SegmentPtr= std::shared_ptr<Segment>;

	Impl()
		: freeEntries(std::make_unique<FreeEntryQueue>(k_audioQueueEntryCount))
		, filledEntries(std::make_unique<FilledEntryQueue>(k_audioQueueEntryCount))
	{
	}

	~Impl() override { close(); }

	bool open(std::unique_ptr<IAudioCaptureStream> captureStream, std::string& outError)
	{
		if (!captureStream)
		{
			outError= "No capture stream to record";
			return false;
		}

		format= captureStream->getFormat();
		deviceName= captureStream->getDeviceName();
		if (!format.isValid())
		{
			outError= "The capture stream of " + deviceName + " has no valid format";
			return false;
		}

		// The history covers the aligner's pre-roll, which is what a segment may begin in the past by
		historyCapacityFrames=
			static_cast<uint64_t>(AudioStemAligner::k_defaultPreRollUs) * format.sampleRate / 1000000ull;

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
			stream.reset();
			return false;
		}

		bOpen= true;
		return true;
	}

	int beginSegment(const std::filesystem::path& stemPath, int64_t plateZeroUs, std::string& outError)
	{
		if (!bOpen)
		{
			outError= "The recorder is not open";
			return k_invalidSegmentId;
		}

		SegmentPtr segment= std::make_shared<Segment>();
		segment->stemPath= stemPath;
		segment->plateZeroUs= plateZeroUs;
		segment->buffersDroppedAtBegin= buffersDropped;
		if (!segment->writer.open(stemPath, format))
		{
			outError= "Could not create the stem file for " + deviceName;
			removeFile(stemPath);
			return k_invalidSegmentId;
		}

		std::lock_guard<std::mutex> lock(segmentMutex);
		segment->id= nextSegmentId++;
		segments[segment->id]= segment;
		pendingSegments.push_back(segment);
		return segment->id;
	}

	AudioStemRecorderResult endSegment(int segmentId, int64_t endTimeUs)
	{
		std::unique_lock<std::mutex> lock(segmentMutex);
		auto segmentIt= segments.find(segmentId);
		if (segmentIt == segments.end())
			return AudioStemRecorderResult();

		SegmentPtr segment= segmentIt->second;
		if (!segment->bEndRequested)
		{
			segment->bEndRequested= true;
			segment->endTimeUs= endTimeUs;
		}

		// The writer thread ends the segment, or close() drops it
		segmentCondition.wait(lock, [&segment]() { return segment->bDone; });

		AudioStemRecorderResult result= std::move(segment->result);
		segments.erase(segmentId);
		return result;
	}

	void close()
	{
		stopThreads();

		// A segment the writer thread did not end is dropped
		std::vector<SegmentPtr> droppedSegments;
		{
			std::lock_guard<std::mutex> lock(segmentMutex);
			for (const auto& segmentPair : segments)
			{
				if (!segmentPair.second->bDone)
				{
					droppedSegments.push_back(segmentPair.second);
				}
			}
			pendingSegments.clear();
		}
		for (const SegmentPtr& segment : droppedSegments)
		{
			segment->writer.close();
			removeFile(segment->stemPath);
		}
		{
			std::lock_guard<std::mutex> lock(segmentMutex);
			for (const SegmentPtr& segment : droppedSegments)
			{
				segment->bDone= true;
			}
		}
		segmentCondition.notify_all();

		liveSegments.clear();
		stream.reset();
		bOpen= false;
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
			<< "Lost " << deviceName << " at " << timeUs << " us, its stems are padded with silence to their ends";
	}

	void writerThreadMain()
	{
		for (;;)
		{
			// Read before the wait, so the queue is drained once more after the capture thread has ended
			const bool bStopping= bStopWriter;
			adoptPendingSegments();

			AudioQueueEntry* entry= nullptr;
			const bool bTookEntry= filledEntries->wait_dequeue_timed(entry, k_audioWriterWaitUs);
			if (bTookEntry)
			{
				takeEntry(*entry);
				freeEntries->try_enqueue(entry);
			}

			endDueSegments(!bTookEntry, bStopping);

			if (!bTookEntry && bStopping)
				return;
		}
	}

	// Writer thread. A new segment starts from the history, which holds its plate zero
	// when that lies no further back than the pre-roll.
	void adoptPendingSegments()
	{
		std::vector<SegmentPtr> adopted;
		{
			std::lock_guard<std::mutex> lock(segmentMutex);
			adopted.swap(pendingSegments);
		}

		for (const SegmentPtr& segment : adopted)
		{
			segment->aligner= std::make_unique<AudioStemAligner>(format, &segment->writer);
			segment->aligner->setPlateZero(segment->plateZeroUs);
			for (const AudioHistoryBuffer& historyBuffer : history)
			{
				segment->aligner->pushBuffer(historyBuffer.bytes.data(), historyBuffer.frameCount,
											 historyBuffer.firstSampleTimeUs, historyBuffer.bDiscontinuity);
			}
			liveSegments.push_back(segment);
		}
	}

	// Writer thread
	void takeEntry(const AudioQueueEntry& entry)
	{
		for (const SegmentPtr& segment : liveSegments)
		{
			segment->aligner->pushBuffer(entry.bytes.data(), entry.frameCount, entry.firstSampleTimeUs,
										 entry.bDiscontinuity);
		}

		AudioHistoryBuffer historyBuffer;
		historyBuffer.bytes.assign(entry.bytes.begin(),
								   entry.bytes.begin() + entry.frameCount * format.getBytesPerFrame());
		historyBuffer.frameCount= entry.frameCount;
		historyBuffer.firstSampleTimeUs= entry.firstSampleTimeUs;
		historyBuffer.bDiscontinuity= entry.bDiscontinuity;
		history.push_back(std::move(historyBuffer));
		historyFrames+= entry.frameCount;
		while (!history.empty() && historyFrames - history.front().frameCount >= historyCapacityFrames)
		{
			historyFrames-= history.front().frameCount;
			history.pop_front();
		}

		// Kept as the largest since the last take, against a take on the owner's thread
		const float entryPeak= measureAudioPeak(entry.bytes.data(), entry.frameCount, format);
		float heldPeak= peak.load();
		while (entryPeak > heldPeak && !peak.compare_exchange_weak(heldPeak, entryPeak))
		{
		}

		lastSampleEndUs=
			entry.firstSampleTimeUs
			+ static_cast<int64_t>(entry.frameCount * 1000000ull / std::max<uint32_t>(format.sampleRate, 1));
		bHasSamples= true;
	}

	// Writer thread. A segment whose end was asked for ends once the samples up to its end
	// have been taken, or, with the queue drained, once no more can come: the recorder is
	// stopping, the device is gone, or the wait past the end has run out.
	void endDueSegments(bool bQueueDrained, bool bStopping)
	{
		const int64_t nowUs= getAudioSteadyClockUs();
		const bool bLost= bDeviceLost;

		std::vector<SegmentPtr> dueSegments;
		{
			std::lock_guard<std::mutex> lock(segmentMutex);
			for (const SegmentPtr& segment : liveSegments)
			{
				if (!segment->bEndRequested)
					continue;

				const int64_t endTimeUs= segment->endTimeUs;
				const bool bSamplesReachEnd= bHasSamples && lastSampleEndUs >= endTimeUs;
				const bool bNoMoreToCome= bStopping || bLost || nowUs >= endTimeUs + k_segmentEndWaitUs;
				if (bSamplesReachEnd || (bQueueDrained && bNoMoreToCome))
				{
					dueSegments.push_back(segment);
				}
			}
		}

		for (const SegmentPtr& segment : dueSegments)
		{
			AudioStemRecorderResult result= endSegmentNow(*segment);
			liveSegments.erase(std::remove(liveSegments.begin(), liveSegments.end(), segment), liveSegments.end());

			{
				std::lock_guard<std::mutex> lock(segmentMutex);
				segment->result= std::move(result);
				segment->bDone= true;
			}
			segmentCondition.notify_all();
		}
	}

	// Writer thread
	AudioStemRecorderResult endSegmentNow(Segment& segment)
	{
		AudioStemRecorderResult result;
		result.deviceName= deviceName;
		result.format= format;
		result.buffersDropped= buffersDropped - segment.buffersDroppedAtBegin;
		result.bDeviceLost= bDeviceLost;

		segment.aligner->finish(segment.endTimeUs);
		result.bSuccess= segment.writer.close();
		if (result.bSuccess)
		{
			result.frameCount= segment.writer.getFramesWritten();
			result.steadyAnchors= segment.aligner->getAnchors();
			result.silenceFramesInserted= segment.aligner->getSilenceFramesInserted();
		}
		else
		{
			MIKAN_MT_LOG_ERROR("AudioStemRecorder::endSegment") << "Could not write the whole stem of " << deviceName;
			removeFile(segment.stemPath);
		}

		return result;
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

	static void removeFile(const std::filesystem::path& path)
	{
		std::error_code ec;
		std::filesystem::remove(path, ec);
	}

	std::unique_ptr<IAudioCaptureStream> stream;
	AudioStreamFormat format;
	std::string deviceName;
	bool bOpen= false;

	std::vector<AudioQueueEntry> entries;
	uint64_t entryFrameCapacity= 0;
	// Free entries go from the writer thread to the capture thread, filled ones back. Each queue
	// is cache line aligned, so it is held apart rather than padding the recorder.
	std::unique_ptr<FreeEntryQueue> freeEntries;
	std::unique_ptr<FilledEntryQueue> filledEntries;

	std::thread writerThread;
	std::atomic<bool> bStopWriter= false;

	// Every segment not yet handed back, the ones the writer thread has yet to adopt, and the id of the next
	std::mutex segmentMutex;
	std::condition_variable segmentCondition;
	std::map<int, SegmentPtr> segments;
	std::vector<SegmentPtr> pendingSegments;
	int nextSegmentId= 0;

	// Writer thread only, until it has ended
	std::vector<SegmentPtr> liveSegments;
	std::deque<AudioHistoryBuffer> history;
	uint64_t historyFrames= 0;
	uint64_t historyCapacityFrames= 0;
	int64_t lastSampleEndUs= 0;
	bool bHasSamples= false;

	std::atomic<uint64_t> buffersDropped= 0;
	std::atomic<bool> bDeviceLost= false;
	std::atomic<int64_t> firstSampleTimeUs= AudioStemRecorder::k_noSampleTimeUs;
	// Raised by the writer thread, and cleared by each take
	std::atomic<float> peak= 0.f;
	// Capture thread only
	bool bDropPending= false;
};

AudioStemRecorder::AudioStemRecorder()
	: m_impl(std::make_unique<Impl>())
{
}

// A segment not ended before the recorder is destroyed leaves no file
AudioStemRecorder::~AudioStemRecorder() { m_impl->close(); }

bool AudioStemRecorder::open(const AudioCaptureRequest& request, std::string& outError)
{
	if (isOpen())
	{
		outError= "The recorder is already open";
		return false;
	}

	std::unique_ptr<IAudioCaptureStream> stream= AudioCapture::openStream(request, outError);
	if (!stream)
		return false;

	return open(std::move(stream), outError);
}

bool AudioStemRecorder::open(std::unique_ptr<IAudioCaptureStream> stream, std::string& outError)
{
	if (isOpen())
	{
		outError= "The recorder is already open";
		return false;
	}

	// Each recording starts from fresh state
	m_impl= std::make_unique<Impl>();
	return m_impl->open(std::move(stream), outError);
}

bool AudioStemRecorder::isOpen() const { return m_impl->bOpen; }

const AudioStreamFormat& AudioStemRecorder::getFormat() const { return m_impl->format; }

const std::string& AudioStemRecorder::getDeviceName() const { return m_impl->deviceName; }

bool AudioStemRecorder::isDeviceLost() const { return m_impl->getDeviceLost(); }

int64_t AudioStemRecorder::getFirstSampleTimeUs() const { return m_impl->firstSampleTimeUs; }

int AudioStemRecorder::beginSegment(const std::filesystem::path& stemPath, int64_t plateZeroUs, std::string& outError)
{
	return m_impl->beginSegment(stemPath, plateZeroUs, outError);
}

AudioStemRecorderResult AudioStemRecorder::endSegment(int segmentId, int64_t endTimeUs)
{
	return m_impl->endSegment(segmentId, endTimeUs);
}

void AudioStemRecorder::close() { m_impl->close(); }

float AudioStemRecorder::takePeak() { return m_impl->peak.exchange(0.f); }
