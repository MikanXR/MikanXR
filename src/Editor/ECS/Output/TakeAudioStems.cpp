#include "TakeAudioStems.h"
#include "Logger.h"
#include "MikanProfiler.h"

#include <algorithm>
#include <system_error>
#include <utility>

std::vector<TakeAudioSource> normalizeTakeAudioSources(const std::vector<TakeAudioSource>& sources)
{
	std::vector<std::string> labels;
	labels.reserve(sources.size());
	for (const TakeAudioSource& source : sources)
	{
		labels.push_back(AudioIndex::sanitizeLabel(source.label));
	}
	labels= AudioIndex::makeUniqueLabels(labels);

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

void TakeAudioStems::open(const std::vector<TakeAudioSource>& sources, const std::filesystem::path& workingStemPath)
{
	cancel();

	// A stem is named after its capture's stem, so any extension on the movie's stem path
	// names the working stem <movie>.audio.<label>.wav
	std::filesystem::path stemBase= workingStemPath;
	stemBase+= ".capture";

	for (const TakeAudioSource& source : normalizeTakeAudioSources(sources))
	{
		Stem stem;
		stem.source= source;
		stem.workingPath= AudioIndex::stemPathForCapture(stemBase, source.label);
		stem.recorder= std::make_unique<AudioStemRecorder>();

		AudioCaptureRequest request;
		request.kind= source.kind;
		request.deviceId= source.deviceId;

		std::string error;
		bool bOpened= false;
		if (m_streamOpener)
		{
			std::unique_ptr<IAudioCaptureStream> stream= m_streamOpener(request, error);
			bOpened= stream && stem.recorder->open(std::move(stream), stem.workingPath, error);
		}
		else
		{
			bOpened= stem.recorder->open(request, stem.workingPath, error);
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

void TakeAudioStems::setPlateZero(int64_t steadyUs)
{
	if (m_bHasPlateZero)
		return;

	m_bHasPlateZero= true;
	m_plateZeroUs= steadyUs;
	for (Stem& stem : m_stems)
	{
		stem.recorder->setPlateZero(steadyUs);
	}
}

void TakeAudioStems::requestFinish(int64_t endSteadyUs)
{
	if (m_bFinishRequested || m_stems.empty())
		return;

	m_bFinishRequested= true;
	m_finishEndUs= endSteadyUs;
	m_bFinishDone= false;
}

void TakeAudioStems::update(int64_t nowSteadyUs)
{
	if (m_bFinishRequested && !m_finishThread.joinable() && !m_bFinishDone
		&& nowSteadyUs >= m_finishEndUs + k_finishMarginUs)
	{
		startFinishThread();
	}
}

bool TakeAudioStems::isIdle() const { return m_stems.empty() && !m_bFinishRequested && !m_finishThread.joinable(); }

bool TakeAudioStems::isFinishDone() const { return m_bFinishRequested && m_bFinishDone; }

TakeAudioStemsResult TakeAudioStems::takeFinishResult()
{
	if (m_bFinishRequested && !m_finishThread.joinable() && !m_bFinishDone)
	{
		startFinishThread();
	}
	joinFinishThread();

	TakeAudioStemsResult result= std::move(m_finishResult);
	m_finishResult= TakeAudioStemsResult();
	m_stems.clear();
	m_failedLabels.clear();
	m_bHasPlateZero= false;
	m_plateZeroUs= 0;
	m_bFinishRequested= false;
	m_bFinishDone= false;
	return result;
}

void TakeAudioStems::cancel()
{
	joinFinishThread();

	for (Stem& stem : m_stems)
	{
		stem.recorder->cancel();
	}
	removeStemFiles();

	m_stems.clear();
	m_failedLabels.clear();
	m_finishResult= TakeAudioStemsResult();
	m_bHasPlateZero= false;
	m_plateZeroUs= 0;
	m_bFinishRequested= false;
	m_bFinishDone= false;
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
	if (m_finishThread.joinable() || m_bFinishDone)
		return labels;

	for (const Stem& stem : m_stems)
	{
		if (stem.recorder->isDeviceLost())
		{
			labels.push_back(stem.source.label);
		}
	}
	return labels;
}

void TakeAudioStems::startFinishThread()
{
	m_bFinishDone= false;
	m_finishResult= TakeAudioStemsResult();
	m_finishThread= std::thread(
		[this]()
		{
			MIKAN_PROFILE_THREAD("Recorder audio finish");

			TakeAudioStemsResult result;
			for (Stem& stem : m_stems)
			{
				TakeAudioStemsResult::FinishedStem finished;
				finished.source= stem.source;
				finished.workingPath= stem.workingPath;
				finished.result= stem.recorder->finish(m_finishEndUs);
				result.stems.push_back(std::move(finished));
			}

			m_finishResult= std::move(result);
			m_bFinishDone= true;
		});
}

void TakeAudioStems::joinFinishThread()
{
	if (m_finishThread.joinable())
	{
		m_finishThread.join();
	}
}

void TakeAudioStems::removeStemFiles()
{
	std::error_code ec;
	for (const Stem& stem : m_stems)
	{
		std::filesystem::remove(stem.workingPath, ec);
	}
}

int TakeAudioStems::placeBesideCapture(const TakeAudioStemsResult& result,
									   const std::vector<AudioPlateRecord>& plateRecords,
									   const std::filesystem::path& capturePath, const std::string& sessionId)
{
	AudioIndex index;
	index.setSessionId(sessionId);

	for (const TakeAudioStemsResult::FinishedStem& finished : result.stems)
	{
		const AudioStemRecorderResult& stemResult= finished.result;
		std::error_code ec;
		if (!stemResult.bSuccess)
		{
			MIKAN_LOG_ERROR("TakeAudioStems::placeBesideCapture")
				<< "The audio stem " << finished.source.label << " is left out: it was not written whole";
			std::filesystem::remove(finished.workingPath, ec);
			continue;
		}

		const std::filesystem::path stemPath= AudioIndex::stemPathForCapture(capturePath, finished.source.label);
		std::filesystem::remove(stemPath, ec);
		ec.clear();
		std::filesystem::rename(finished.workingPath, stemPath, ec);
		if (ec)
		{
			MIKAN_LOG_ERROR("TakeAudioStems::placeBesideCapture")
				<< "The audio stem " << finished.source.label << " is left out: could not move it to "
				<< stemPath.string() << ": " << ec.message();
			std::filesystem::remove(finished.workingPath, ec);
			continue;
		}

		AudioStemRecord record;
		record.label= finished.source.label;
		record.kind= finished.source.kind;
		record.deviceName= stemResult.deviceName;
		record.file= stemPath.filename().string();
		record.sampleRate= stemResult.format.sampleRate;
		record.channelCount= stemResult.format.channelCount;
		record.sampleKind= stemResult.format.sampleKind;
		record.frameCount= stemResult.frameCount;
		record.anchors= convertAnchorsToPlateTime(stemResult.steadyAnchors, plateRecords);
		index.addStem(record);

		MIKAN_LOG_INFO("TakeAudioStems::placeBesideCapture")
			<< "Wrote the audio stem " << record.file << ": " << record.frameCount << " frames at " << record.sampleRate
			<< " Hz from " << record.deviceName << ", " << stemResult.silenceFramesInserted
			<< " silent frames inserted, " << stemResult.buffersDropped << " buffers dropped"
			<< (stemResult.bDeviceLost ? ", device lost" : "");
	}

	if (index.getStems().empty())
		return 0;

	if (!index.writeToFile(AudioIndex::sidecarPathForCapture(capturePath)))
	{
		// The stems name nothing without their index, so they go too
		std::error_code ec;
		for (const AudioStemRecord& record : index.getStems())
		{
			std::filesystem::remove(capturePath.parent_path() / record.file, ec);
		}
		return 0;
	}

	return static_cast<int>(index.getStems().size());
}
