#include "TakeAudioStems.h"
#include "Logger.h"
#include "MikanProfiler.h"
#include "ShotExport.h"

#include <algorithm>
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

// -- TakeAudioStems -----
TakeAudioStems::TakeAudioStems() {}

TakeAudioStems::~TakeAudioStems() { cancel(); }

void TakeAudioStems::open(const std::vector<TakeAudioSource>& sources)
{
	cancel();

	for (const TakeAudioSource& source : normalizeTakeAudioSources(sources))
	{
		Stem stem;
		stem.source= source;
		stem.recorder= std::make_unique<AudioStemRecorder>();

		AudioCaptureRequest request;
		request.kind= source.kind;
		request.deviceId= source.deviceId;

		std::string error;
		bool bOpened= false;
		if (m_streamOpener)
		{
			std::unique_ptr<IAudioCaptureStream> stream= m_streamOpener(request, error);
			bOpened= stream && stem.recorder->open(std::move(stream), error);
		}
		else
		{
			bOpened= stem.recorder->open(request, error);
		}

		if (!bOpened)
		{
			MIKAN_LOG_WARNING("TakeAudioStems::open")
				<< "The audio source " << source.label << " (" << audioStemKindToString(source.kind) << ", "
				<< (source.deviceId.empty() ? std::string("default device") : source.deviceId)
				<< ") records no stem: " << error;
			m_failedLabels.push_back(source.label);
			continue;
		}

		MIKAN_LOG_INFO("TakeAudioStems::open")
			<< "Recording the audio source " << source.label << " from " << stem.recorder->getDeviceName() << " at "
			<< stem.recorder->getFormat().sampleRate << " Hz, " << stem.recorder->getFormat().channelCount
			<< " channel(s), " << audioSampleKindToString(stem.recorder->getFormat().sampleKind);
		m_stems.push_back(std::move(stem));
	}
}

int TakeAudioStems::beginSegment(const std::filesystem::path& stemFolder, int64_t plateZeroUs)
{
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
	m_failedLabels.clear();
	m_segments.clear();
}

void TakeAudioStems::cancel() { close(); }

bool TakeAudioStems::isIdle() const { return m_stems.empty() && m_segments.empty(); }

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

bool TakeAudioStems::holdsSource(const std::string& label) const { return findStem(label) != nullptr; }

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
