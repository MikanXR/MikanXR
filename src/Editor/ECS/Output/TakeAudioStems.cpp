// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "TakeAudioStems.h"
#include "Logger.h"
#include "MikanProfiler.h"
#include "ShotExport.h"

#include <algorithm>
#include <chrono>
#include <mutex>
#include <system_error>
#include <utility>

std::vector<TakeAudioSource> normalizeTakeAudioSources(const std::vector<TakeAudioSource>& sources)
{
	std::vector<std::string> labels;
	labels.reserve(sources.size());
	for (const TakeAudioSource& source : sources)
	{
		labels.push_back(AudioStemLabels::sanitizeLabel(source.label));
	}
	labels= AudioStemLabels::makeUniqueLabels(labels);

	std::vector<TakeAudioSource> normalized= sources;
	for (size_t index= 0; index < normalized.size(); ++index)
	{
		normalized[index].label= labels[index];
	}
	return normalized;
}

namespace
{
int64_t getStemsSteadyClockUs()
{
	return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch())
		.count();
}

std::string describeTakeAudioSource(const TakeAudioSource& source)
{
	return source.label + " (" + audioStemKindToString(source.kind) + ", "
		   + (source.deviceId.empty() ? std::string("default device") : source.deviceId) + ")";
}
} // namespace

struct TakeAudioStems::OpenState
{
	std::mutex mutex;
	// Under the mutex. The thread sets bFinished with the result unless the open was
	// abandoned first, and the owner takes the recorder from here.
	bool bFinished= false;
	bool bAbandoned= false;
	std::unique_ptr<AudioStemRecorder> recorder;
	std::string error;
	// The open succeeded after it was abandoned, so the thread closed the recorder itself
	bool bOpenedAfterAbandon= false;

	// Set by the thread once it touches the state no more, so a join returns at once
	std::atomic<bool> bThreadEnded{false};
};

// -- TakeAudioStems -----
TakeAudioStems::TakeAudioStems() {}

TakeAudioStems::~TakeAudioStems() { shutdown(); }

void TakeAudioStems::open(const std::vector<TakeAudioSource>& sources)
{
	cancel();

	m_openStartedUs= getStemsSteadyClockUs();
	const std::vector<TakeAudioSource> normalized= normalizeTakeAudioSources(sources);
	for (size_t sourceIndex= 0; sourceIndex < normalized.size(); ++sourceIndex)
	{
		Opening opening;
		opening.source= normalized[sourceIndex];
		opening.sourceIndex= sourceIndex;
		opening.state= std::make_shared<OpenState>();

		AudioCaptureRequest request;
		request.kind= opening.source.kind;
		request.deviceId= opening.source.deviceId;

		// The thread holds its own copies of the state and the opener, so an abandoned open never
		// reaches back into this object
		OpenThread openThread;
		openThread.label= opening.source.label;
		openThread.state= opening.state;
		openThread.thread= std::thread(
			[state= opening.state, opener= m_streamOpener, request]()
			{
				MIKAN_PROFILE_THREAD("Recorder audio open");

				auto recorder= std::make_unique<AudioStemRecorder>();
				std::string error;
				bool bOpened= false;
				if (opener)
				{
					std::unique_ptr<IAudioCaptureStream> stream= opener(request, error);
					bOpened= stream && recorder->open(std::move(stream), error);
				}
				else
				{
					bOpened= recorder->open(request, error);
				}
				if (!bOpened && error.empty())
				{
					error= "The device could not be opened";
				}

				{
					std::lock_guard<std::mutex> lock(state->mutex);
					if (state->bAbandoned)
					{
						state->bOpenedAfterAbandon= bOpened;
					}
					else
					{
						if (bOpened)
						{
							state->recorder= std::move(recorder);
						}
						state->error= error;
						state->bFinished= true;
					}
				}

				// What the owner did not take is closed here: a failed open, or one abandoned
				if (recorder)
				{
					recorder->close();
					recorder.reset();
				}
				state->bThreadEnded= true;
			});

		m_openings.push_back(std::move(opening));
		m_openThreads.push_back(std::move(openThread));
	}
}

void TakeAudioStems::update()
{
	collectFinishedOpens();

	if (!m_openings.empty() && getStemsSteadyClockUs() - m_openStartedUs >= m_openTimeoutUs)
	{
		for (const Opening& opening : m_openings)
		{
			MIKAN_LOG_WARNING("TakeAudioStems::update")
				<< "The audio source " << describeTakeAudioSource(opening.source) << " is still opening after "
				<< m_openTimeoutUs / 1000 << " ms, so it records no stem";
		}
		abandonOpenings(true);
	}

	reapOpenThreads(false);
}

void TakeAudioStems::collectFinishedOpens()
{
	for (auto openingIt= m_openings.begin(); openingIt != m_openings.end();)
	{
		std::unique_ptr<AudioStemRecorder> recorder;
		std::string error;
		{
			std::lock_guard<std::mutex> lock(openingIt->state->mutex);
			if (!openingIt->state->bFinished)
			{
				++openingIt;
				continue;
			}
			recorder= std::move(openingIt->state->recorder);
			error= openingIt->state->error;
		}

		const TakeAudioSource& source= openingIt->source;
		if (recorder)
		{
			MIKAN_LOG_INFO("TakeAudioStems::update")
				<< "Recording the audio source " << source.label << " from " << recorder->getDeviceName() << " at "
				<< recorder->getFormat().sampleRate << " Hz, " << recorder->getFormat().channelCount << " channel(s), "
				<< audioSampleKindToString(recorder->getFormat().sampleKind) << ", opened in "
				<< (getStemsSteadyClockUs() - m_openStartedUs) / 1000 << " ms";

			Stem stem;
			stem.source= source;
			stem.sourceIndex= openingIt->sourceIndex;
			stem.recorder= std::move(recorder);
			auto stemIt=
				std::upper_bound(m_stems.begin(), m_stems.end(), stem.sourceIndex,
								 [](size_t sourceIndex, const Stem& other) { return sourceIndex < other.sourceIndex; });
			m_stems.insert(stemIt, std::move(stem));
		}
		else
		{
			MIKAN_LOG_WARNING("TakeAudioStems::update")
				<< "The audio source " << describeTakeAudioSource(source) << " records no stem: " << error;
			addFailedSource(openingIt->sourceIndex, source.label);
		}

		openingIt= m_openings.erase(openingIt);
	}
}

void TakeAudioStems::abandonOpenings(bool bAsFailed)
{
	for (Opening& opening : m_openings)
	{
		// An open that finished since the last collection hands its recorder back, which closes here
		std::unique_ptr<AudioStemRecorder> finishedRecorder;
		{
			std::lock_guard<std::mutex> lock(opening.state->mutex);
			opening.state->bAbandoned= true;
			finishedRecorder= std::move(opening.state->recorder);
		}
		if (finishedRecorder)
		{
			finishedRecorder->close();
		}

		if (bAsFailed)
		{
			addFailedSource(opening.sourceIndex, opening.source.label);
		}
	}
	m_openings.clear();
}

void TakeAudioStems::addFailedSource(size_t sourceIndex, const std::string& label)
{
	FailedSource failed;
	failed.sourceIndex= sourceIndex;
	failed.label= label;
	auto failedIt= std::upper_bound(m_failedSources.begin(), m_failedSources.end(), sourceIndex,
									[](size_t index, const FailedSource& other) { return index < other.sourceIndex; });
	m_failedSources.insert(failedIt, std::move(failed));
}

void TakeAudioStems::reapOpenThreads(bool bWait)
{
	for (auto threadIt= m_openThreads.begin(); threadIt != m_openThreads.end();)
	{
		if (!bWait && !threadIt->state->bThreadEnded)
		{
			++threadIt;
			continue;
		}

		if (threadIt->thread.joinable())
		{
			threadIt->thread.join();
		}

		bool bOpenedAfterAbandon= false;
		{
			std::lock_guard<std::mutex> lock(threadIt->state->mutex);
			bOpenedAfterAbandon= threadIt->state->bOpenedAfterAbandon;
		}
		if (bOpenedAfterAbandon)
		{
			MIKAN_LOG_INFO("TakeAudioStems::update")
				<< "The audio source " << threadIt->label << " opened after it was no longer wanted, and was closed";
		}

		threadIt= m_openThreads.erase(threadIt);
	}
}

int TakeAudioStems::beginSegment(const std::filesystem::path& stemFolder, int64_t plateZeroUs)
{
	if (!m_openings.empty())
	{
		MIKAN_LOG_ERROR("TakeAudioStems::beginSegment") << "A segment cannot begin while an audio source is opening";
		return k_invalidSegmentKey;
	}
	if (m_stems.empty())
		return k_invalidSegmentKey;

	auto segment= std::make_unique<Segment>();
	segment->plateZeroUs= plateZeroUs;
	for (size_t stemIndex= 0; stemIndex < m_stems.size(); ++stemIndex)
	{
		Stem& stem= m_stems[stemIndex];

		SegmentStem segmentStem;
		segmentStem.stemIndex= stemIndex;
		segmentStem.workingPath= stemFolder / (stem.source.label + ".wav");

		std::string error;
		segmentStem.recorderSegmentId= stem.recorder->beginSegment(segmentStem.workingPath, plateZeroUs, error);
		if (segmentStem.recorderSegmentId == AudioStemRecorder::k_invalidSegmentId)
		{
			MIKAN_LOG_ERROR("TakeAudioStems::beginSegment")
				<< "The audio stem " << stem.source.label << " is left out of this shot: " << error;
			continue;
		}

		segment->stems.push_back(segmentStem);
	}

	const int segmentKey= m_nextSegmentKey++;
	m_segments[segmentKey]= std::move(segment);
	return segmentKey;
}

void TakeAudioStems::requestSegmentEnd(int segmentKey, int64_t endSteadyUs)
{
	auto segmentIt= m_segments.find(segmentKey);
	if (segmentIt == m_segments.end() || segmentIt->second->bEndRequested)
		return;

	startEndThread(*segmentIt->second, endSteadyUs);
}

bool TakeAudioStems::isSegmentDone(int segmentKey) const
{
	auto segmentIt= m_segments.find(segmentKey);
	return segmentIt == m_segments.end() || segmentIt->second->bEnded;
}

TakeAudioStemsResult TakeAudioStems::takeSegmentResult(int segmentKey)
{
	auto segmentIt= m_segments.find(segmentKey);
	if (segmentIt == m_segments.end())
		return TakeAudioStemsResult();

	Segment& segment= *segmentIt->second;
	if (!segment.bEndRequested)
	{
		startEndThread(segment, segment.plateZeroUs);
	}
	if (segment.endThread.joinable())
	{
		segment.endThread.join();
	}

	TakeAudioStemsResult result= std::move(segment.result);
	m_segments.erase(segmentIt);
	return result;
}

void TakeAudioStems::close()
{
	joinEndThreads();
	abandonOpenings(false);

	// Closing a recorder drops the segments it still holds and their files
	for (Stem& stem : m_stems)
	{
		stem.recorder->close();
	}
	for (const auto& segmentPair : m_segments)
	{
		std::error_code ec;
		for (const TakeAudioStemsResult::FinishedStem& finished : segmentPair.second->result.stems)
		{
			std::filesystem::remove(finished.workingPath, ec);
		}
	}

	m_stems.clear();
	m_failedSources.clear();
	m_segments.clear();
	reapOpenThreads(false);
}

void TakeAudioStems::cancel() { close(); }

void TakeAudioStems::shutdown()
{
	close();
	reapOpenThreads(true);
}

bool TakeAudioStems::isIdle() const { return m_stems.empty() && m_segments.empty() && m_openings.empty(); }

bool TakeAudioStems::isOpening() const { return !m_openings.empty(); }

std::vector<std::string> TakeAudioStems::getOpeningLabels() const
{
	std::vector<std::string> labels;
	for (const Opening& opening : m_openings)
	{
		labels.push_back(opening.source.label);
	}
	return labels;
}

bool TakeAudioStems::isSourceOpening(const std::string& label) const
{
	return std::any_of(m_openings.begin(), m_openings.end(),
					   [&label](const Opening& opening) { return opening.source.label == label; });
}

std::vector<std::string> TakeAudioStems::getFailedLabels() const
{
	std::vector<std::string> labels;
	for (const FailedSource& failed : m_failedSources)
	{
		labels.push_back(failed.label);
	}
	return labels;
}

std::vector<std::string> TakeAudioStems::getOpenLabels() const
{
	std::vector<std::string> labels;
	for (const Stem& stem : m_stems)
	{
		labels.push_back(stem.source.label);
	}
	return labels;
}

std::vector<std::string> TakeAudioStems::getLabelsAwaitingAudio() const
{
	std::vector<std::string> labels;
	for (const Stem& stem : m_stems)
	{
		if (stem.recorder->getFirstSampleTimeUs() == AudioStemRecorder::k_noSampleTimeUs)
		{
			labels.push_back(stem.source.label);
		}
	}
	return labels;
}

bool TakeAudioStems::getLatestFirstSampleTime(int64_t& outSteadyUs) const
{
	outSteadyUs= AudioStemRecorder::k_noSampleTimeUs;
	if (!m_openings.empty())
		return false;

	for (const Stem& stem : m_stems)
	{
		const int64_t firstSampleTimeUs= stem.recorder->getFirstSampleTimeUs();
		if (firstSampleTimeUs == AudioStemRecorder::k_noSampleTimeUs)
			return false;
		outSteadyUs= std::max(outSteadyUs, firstSampleTimeUs);
	}
	return true;
}

std::vector<std::string> TakeAudioStems::getLostLabels() const
{
	std::vector<std::string> labels;
	for (const Stem& stem : m_stems)
	{
		if (stem.recorder->isDeviceLost())
		{
			labels.push_back(stem.source.label);
		}
	}
	return labels;
}

bool TakeAudioStems::holdsSource(const std::string& label) const
{
	return findStem(label) != nullptr || isSourceOpening(label);
}

float TakeAudioStems::takePeak(const std::string& label)
{
	const Stem* stem= findStem(label);
	return stem != nullptr ? stem->recorder->takePeak() : 0.f;
}

bool TakeAudioStems::hasAudioArrived(const std::string& label) const
{
	const Stem* stem= findStem(label);
	return stem != nullptr && stem->recorder->getFirstSampleTimeUs() != AudioStemRecorder::k_noSampleTimeUs;
}

bool TakeAudioStems::isDeviceLost(const std::string& label) const
{
	const Stem* stem= findStem(label);
	return stem != nullptr && stem->recorder->isDeviceLost();
}

const TakeAudioStems::Stem* TakeAudioStems::findStem(const std::string& label) const
{
	auto stemIt=
		std::find_if(m_stems.begin(), m_stems.end(), [&label](const Stem& stem) { return stem.source.label == label; });
	return stemIt != m_stems.end() ? &*stemIt : nullptr;
}

// The recorders outlive the thread: close() joins every ending before it closes them
void TakeAudioStems::startEndThread(Segment& segment, int64_t endSteadyUs)
{
	segment.bEndRequested= true;
	segment.bEnded= false;

	std::vector<std::pair<TakeAudioSource, AudioStemRecorder*>> stemRecorders;
	for (const SegmentStem& segmentStem : segment.stems)
	{
		Stem& stem= m_stems[segmentStem.stemIndex];
		stemRecorders.emplace_back(stem.source, stem.recorder.get());
	}

	segment.endThread= std::thread(
		[&segment, stemRecorders, endSteadyUs]()
		{
			MIKAN_PROFILE_THREAD("Recorder audio segment end");

			TakeAudioStemsResult result;
			for (size_t index= 0; index < segment.stems.size(); ++index)
			{
				const SegmentStem& segmentStem= segment.stems[index];

				TakeAudioStemsResult::FinishedStem finished;
				finished.source= stemRecorders[index].first;
				finished.workingPath= segmentStem.workingPath;
				finished.result= stemRecorders[index].second->endSegment(segmentStem.recorderSegmentId, endSteadyUs);
				result.stems.push_back(std::move(finished));
			}

			segment.result= std::move(result);
			segment.bEnded= true;
		});
}

void TakeAudioStems::joinEndThreads()
{
	for (const auto& segmentPair : m_segments)
	{
		if (segmentPair.second->endThread.joinable())
		{
			segmentPair.second->endThread.join();
		}
	}
}

std::vector<ShotAudioStem> TakeAudioStems::placeInShot(const TakeAudioStemsResult& result,
													   const std::vector<AudioPlateRecord>& plateRecords,
													   const std::filesystem::path& shotFolder)
{
	std::vector<ShotAudioStem> shotStems;
	const std::filesystem::path audioFolder= shotFolder / ShotExport::k_audioFolderName;

	for (const TakeAudioStemsResult::FinishedStem& finished : result.stems)
	{
		const AudioStemRecorderResult& stemResult= finished.result;
		std::error_code ec;
		if (!stemResult.bSuccess)
		{
			MIKAN_MT_LOG_ERROR("TakeAudioStems::placeInShot")
				<< "The audio stem " << finished.source.label << " is left out: it was not written whole";
			std::filesystem::remove(finished.workingPath, ec);
			continue;
		}

		std::filesystem::create_directories(audioFolder, ec);
		const std::filesystem::path stemPath= audioFolder / (finished.source.label + ".wav");
		ec.clear();
		std::filesystem::rename(finished.workingPath, stemPath, ec);
		if (ec)
		{
			MIKAN_MT_LOG_ERROR("TakeAudioStems::placeInShot")
				<< "The audio stem " << finished.source.label << " is left out: could not move it to "
				<< stemPath.string() << ": " << ec.message();
			std::filesystem::remove(finished.workingPath, ec);
			continue;
		}

		ShotAudioStem shotStem;
		shotStem.label= finished.source.label;
		shotStem.kind= finished.source.kind;
		shotStem.sampleRate= stemResult.format.sampleRate;
		shotStem.channelCount= stemResult.format.channelCount;
		shotStem.sampleKind= stemResult.format.sampleKind;
		shotStem.frameCount= stemResult.frameCount;
		shotStem.anchors= convertAnchorsToPlateTime(stemResult.steadyAnchors, plateRecords);
		shotStems.push_back(shotStem);

		MIKAN_MT_LOG_INFO("TakeAudioStems::placeInShot")
			<< "Wrote the audio stem " << stemPath.string() << ": " << shotStem.frameCount << " frames at "
			<< shotStem.sampleRate << " Hz from " << stemResult.deviceName << ", " << stemResult.silenceFramesInserted
			<< " silent frames inserted, " << stemResult.buffersDropped << " buffers dropped"
			<< (stemResult.bDeviceLost ? ", device lost" : "");
	}

	return shotStems;
}
