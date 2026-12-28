// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "TakeWriter.h"
#include "FrameMap.h"
#include "Logger.h"
#include "MikanProfiler.h"
#include "MovieWriter.h"
#include "Mp4FrameRate.h"
#include "PoseTrack.h"

#include <opencv2/imgcodecs.hpp>

#include <algorithm>
#include <cmath>
#include <system_error>
#include <utility>

namespace
{
constexpr int k_jpegQuality= 92;

// A written frame's pose, appended to the track once the movie's rate is known
struct PendingPoseRecord
{
	int64_t frameIndex= 0;
	int64_t captureTimestampUs= 0;
	glm::mat4 cameraToStage= glm::mat4(1.f);
	int64_t sourceFrameIndex= -1;
	ClientFrameStampList clientFrames;
};

// An extra movie on the encoder thread
struct ExtraMovieState
{
	MovieWriter writer;
	// Written in place of a picture the packet does not carry
	cv::Mat blackFrame;
	int64_t framesWritten= 0;
	bool bFailed= false;
};
} // namespace

// -- TakeArrivalFit -----
void TakeArrivalFit::reset() { *this= TakeArrivalFit(); }

void TakeArrivalFit::addArrival(int64_t position, int64_t captureTimestampUs)
{
	if (m_arrivalCount == 0)
	{
		m_firstIndex= position;
		m_firstTimeUs= captureTimestampUs;
	}
	++m_arrivalCount;

	const int64_t index= position - m_firstIndex;
	const int64_t timeUs= captureTimestampUs - m_firstTimeUs;
	if (m_bSettled)
	{
		addToRate(index, timeUs);
		return;
	}

	m_window.push_back({index, timeUs});
	if ((int64_t)m_window.size() >= k_plateZeroWindowArrivals
		|| (m_window.size() >= 2 && timeUs - m_window[1].timeUs >= k_plateZeroWindowSpanUs))
	{
		settle();
	}
}

void TakeArrivalFit::settle()
{
	if (m_bSettled || m_window.empty())
		return;

	// With one or two arrivals there is no line to tell either from, so the first is plate zero and both are kept
	std::vector<bool> bKept(m_window.size(), true);
	m_plateZeroOffsetUs= 0.0;
	if (m_window.size() >= 3)
	{
		// The coarse line. A stall only lengthens a gap, so an even count takes the shorter middle gap.
		std::vector<double> gapsUs;
		gapsUs.reserve(m_window.size() - 1);
		for (size_t arrival= 1; arrival < m_window.size(); ++arrival)
		{
			const WindowArrival& before= m_window[arrival - 1];
			const WindowArrival& after= m_window[arrival];
			gapsUs.push_back((double)(after.timeUs - before.timeUs) / (double)(after.index - before.index));
		}
		std::sort(gapsUs.begin(), gapsUs.end());
		const double coarsePeriodUs= gapsUs[(gapsUs.size() - 1) / 2];

		if (coarsePeriodUs > 0.0)
		{
			std::vector<double> interceptsUs;
			interceptsUs.reserve(m_window.size());
			for (const WindowArrival& arrival : m_window)
			{
				interceptsUs.push_back((double)arrival.timeUs - coarsePeriodUs * (double)arrival.index);
			}
			std::sort(interceptsUs.begin(), interceptsUs.end());
			const size_t middle= interceptsUs.size() / 2;
			const double coarseInterceptUs= (interceptsUs.size() % 2 == 1)
												? interceptsUs[middle]
												: 0.5 * (interceptsUs[middle - 1] + interceptsUs[middle]);

			// The least-squares line of the arrivals near the coarse one. The coarse period can be off by enough to
			// leave out steady arrivals at the window's ends, so the arrivals near that line are chosen again and
			// fitted once more.
			double interceptUs= coarseInterceptUs;
			double periodUs= coarsePeriodUs;
			for (int pass= 0; pass < 2; ++pass)
			{
				std::vector<bool> bNear(m_window.size(), false);
				for (size_t arrival= 0; arrival < m_window.size(); ++arrival)
				{
					const double residualUs=
						(double)m_window[arrival].timeUs - (interceptUs + periodUs * (double)m_window[arrival].index);
					bNear[arrival]= std::abs(residualUs) <= 0.5 * periodUs;
				}

				double fittedInterceptUs= 0.0;
				double fittedPeriodUs= 0.0;
				if (!fitWindowLine(bNear, fittedInterceptUs, fittedPeriodUs) || fittedPeriodUs <= 0.0)
					break;
				bKept= bNear;
				interceptUs= fittedInterceptUs;
				periodUs= fittedPeriodUs;
			}
			m_plateZeroOffsetUs= interceptUs;
		}
	}

	m_excludedCount= 0;
	for (size_t arrival= 0; arrival < m_window.size(); ++arrival)
	{
		if (bKept[arrival])
		{
			addToRate(m_window[arrival].index, m_window[arrival].timeUs);
		}
		else
		{
			++m_excludedCount;
		}
	}
	m_window.clear();
	m_window.shrink_to_fit();
	m_bSettled= true;
}

bool TakeArrivalFit::fitWindowLine(const std::vector<bool>& bUse, double& outInterceptUs, double& outPeriodUs) const
{
	int64_t count= 0;
	double meanIndex= 0.0;
	double meanTimeUs= 0.0;
	for (size_t arrival= 0; arrival < m_window.size(); ++arrival)
	{
		if (!bUse[arrival])
			continue;
		++count;
		meanIndex+= (double)m_window[arrival].index;
		meanTimeUs+= (double)m_window[arrival].timeUs;
	}
	if (count < 2)
		return false;
	meanIndex/= (double)count;
	meanTimeUs/= (double)count;

	double indexVariance= 0.0;
	double covariance= 0.0;
	for (size_t arrival= 0; arrival < m_window.size(); ++arrival)
	{
		if (!bUse[arrival])
			continue;
		const double indexDelta= (double)m_window[arrival].index - meanIndex;
		indexVariance+= indexDelta * indexDelta;
		covariance+= indexDelta * ((double)m_window[arrival].timeUs - meanTimeUs);
	}
	if (indexVariance <= 0.0)
		return false;

	outPeriodUs= covariance / indexVariance;
	outInterceptUs= meanTimeUs - outPeriodUs * meanIndex;
	return true;
}

void TakeArrivalFit::addToRate(int64_t index, int64_t timeUs)
{
	// Running means and co-moments, which stay exact where raw sums of squares of a
	// long take would cancel
	if (m_rateCount == 0)
	{
		m_firstRateTimeUs= timeUs;
	}
	m_lastRateTimeUs= timeUs;
	++m_rateCount;
	const double indexDelta= (double)index - m_meanIndex;
	m_meanIndex+= indexDelta / (double)m_rateCount;
	m_meanTimeUs+= ((double)timeUs - m_meanTimeUs) / (double)m_rateCount;
	m_indexVariance+= indexDelta * ((double)index - m_meanIndex);
	m_covariance+= indexDelta * ((double)timeUs - m_meanTimeUs);
}

const TakeArrivalFit& TakeArrivalFit::getSettledView(TakeArrivalFit& scratch) const
{
	if (m_bSettled)
		return *this;

	scratch= *this;
	scratch.settle();
	return scratch;
}

int64_t TakeArrivalFit::getExcludedArrivalCount() const
{
	TakeArrivalFit scratch;
	return getSettledView(scratch).m_excludedCount;
}

double TakeArrivalFit::getFramePeriodUs() const
{
	TakeArrivalFit scratch;
	const TakeArrivalFit& fit= getSettledView(scratch);
	if (fit.m_rateCount < 2 || fit.m_indexVariance <= 0.0)
		return 0.0;
	return fit.m_covariance / fit.m_indexVariance;
}

double TakeArrivalFit::getMeasuredRate() const
{
	TakeArrivalFit scratch;
	const TakeArrivalFit& fit= getSettledView(scratch);
	const double framePeriodUs= fit.getFramePeriodUs();
	if (fit.m_rateCount < k_minMeasuredFrames || fit.m_lastRateTimeUs - fit.m_firstRateTimeUs < k_minMeasuredSpanUs
		|| framePeriodUs <= 0.0)
		return 0.0;
	return 1.0e6 / framePeriodUs;
}

bool TakeArrivalFit::getPlateZeroUs(int64_t& outPlateZeroUs) const
{
	if (m_arrivalCount == 0)
		return false;

	TakeArrivalFit scratch;
	outPlateZeroUs= m_firstTimeUs + std::llround(getSettledView(scratch).m_plateZeroOffsetUs);
	return true;
}

int64_t TakeArrivalFit::getLineTimeUs(int64_t position) const
{
	TakeArrivalFit scratch;
	const double plateZeroOffsetUs= getSettledView(scratch).m_plateZeroOffsetUs;
	return m_firstTimeUs + std::llround(plateZeroOffsetUs + getFramePeriodUs() * (double)(position - m_firstIndex));
}

double TakeArrivalFit::getFirstArrivalResidualUs() const
{
	TakeArrivalFit scratch;
	return -getSettledView(scratch).m_plateZeroOffsetUs;
}

// -- TakeFrameTimeline -----
namespace
{
// The lower middle of the values, which a pause only lengthens where they are gaps. Empty gives 0.
double lowerMedian(std::vector<double> values)
{
	if (values.empty())
		return 0.0;
	std::sort(values.begin(), values.end());
	return values[(values.size() - 1) / 2];
}
} // namespace

void TakeFrameTimeline::reset(double nominalFps, bool bFindPauses)
{
	*this= TakeFrameTimeline();
	m_nominalPeriodUs= 1.0e6 / (nominalFps > 0.0 ? nominalFps : 30.0);
	m_bFindPauses= bFindPauses;
}

void TakeFrameTimeline::addArrival(int64_t captureTimestampUs, std::vector<int64_t>& outPositions)
{
	if (m_arrivalCount == 0)
	{
		m_firstArrivalUs= captureTimestampUs;
	}
	const int64_t arrivalUs= captureTimestampUs - m_firstArrivalUs;
	if (m_arrivalCount > 0 && (int64_t)m_periodGapsUs.size() < k_timelinePeriodGaps)
	{
		m_periodGapsUs.push_back(arrivalUs - m_lastArrivalUs);
	}
	m_lastArrivalUs= arrivalUs;
	++m_arrivalCount;

	m_unplacedUs.push_back(arrivalUs);
	placeArrivals(false, outPositions);
}

void TakeFrameTimeline::finish(std::vector<int64_t>& outPositions)
{
	placeArrivals(true, outPositions);
	m_fit.settle();
}

double TakeFrameTimeline::getPeriodUs(bool& outEstablished) const
{
	outEstablished= true;
	// The getters of a settled fit read it in place
	if (m_fit.isSettled() && m_fit.getMeasuredRate() > 0.0)
		return m_fit.getFramePeriodUs();

	if ((int64_t)m_periodGapsUs.size() >= k_timelinePeriodGaps)
		return lowerMedian(std::vector<double>(m_periodGapsUs.begin(), m_periodGapsUs.end()));

	outEstablished= false;
	return m_nominalPeriodUs;
}

bool TakeFrameTimeline::findDecidingCount(double periodUs, bool bComplete, size_t& outCount) const
{
	outCount= 1;
	while ((int64_t)outCount < k_pauseLookaheadArrivals)
	{
		if (outCount >= m_unplacedUs.size())
			return bComplete;
		if ((double)(m_unplacedUs[outCount] - m_unplacedUs[outCount - 1]) > k_pauseGapPeriods * periodUs)
			return true;
		++outCount;
	}
	return true;
}

void TakeFrameTimeline::placeFirstUnplaced(int64_t position, std::vector<int64_t>& outPositions)
{
	const int64_t arrivalUs= m_unplacedUs.front();
	m_unplacedUs.pop_front();

	m_lastPosition= position;
	m_recentPlaced.push_back({arrivalUs, position});
	if ((int64_t)m_recentPlaced.size() > k_pauseLookaheadArrivals)
	{
		m_recentPlaced.pop_front();
	}
	m_fit.addArrival(position, m_firstArrivalUs + arrivalUs);
	outPositions.push_back(position);
}

void TakeFrameTimeline::placeArrivals(bool bFinishing, std::vector<int64_t>& outPositions)
{
	while (!m_unplacedUs.empty())
	{
		if (!m_bFindPauses || m_lastPosition < 0)
		{
			placeFirstUnplaced(m_lastPosition + 1, outPositions);
			continue;
		}

		const double gapUs= (double)(m_unplacedUs.front() - m_recentPlaced.back().timeUs);
		bool bEstablished= false;
		double periodUs= getPeriodUs(bEstablished);
		if (gapUs <= k_pauseGapPeriods * periodUs)
		{
			placeFirstUnplaced(m_lastPosition + 1, outPositions);
			continue;
		}

		size_t decidingCount= 0;
		if (bEstablished)
		{
			if (!findDecidingCount(periodUs, bFinishing, decidingCount))
				return;
		}
		else
		{
			// A source slower than its nominal rate makes every gap look like a pause, so the whole lookahead is
			// waited for, and the median of every gap so far decides whether this one was a pause at all. A take that
			// ends a few frames after a burst has a tiny median, so it is kept near the nominal period.
			if ((int64_t)m_unplacedUs.size() < k_pauseLookaheadArrivals && !bFinishing)
				return;
			periodUs= std::max(lowerMedian(std::vector<double>(m_periodGapsUs.begin(), m_periodGapsUs.end())),
							   k_minEarlyPeriodRatio * m_nominalPeriodUs);
			if (gapUs <= k_pauseGapPeriods * periodUs)
			{
				placeFirstUnplaced(m_lastPosition + 1, outPositions);
				continue;
			}
			findDecidingCount(periodUs, true, decidingCount);
		}

		// Where the deciding arrivals put the position after the pause, and where the arrivals placed before it put
		// position 0, both against the period
		std::vector<double> afterUs;
		afterUs.reserve(decidingCount);
		for (size_t arrival= 0; arrival < decidingCount; ++arrival)
		{
			afterUs.push_back((double)m_unplacedUs[arrival]
							  - periodUs * (double)(m_lastPosition + 1 + (int64_t)arrival));
		}
		std::vector<double> beforeUs;
		beforeUs.reserve(m_recentPlaced.size());
		for (const PlacedArrival& placed : m_recentPlaced)
		{
			beforeUs.push_back((double)placed.timeUs - periodUs * (double)placed.position);
		}

		const double pausePeriods= (lowerMedian(afterUs) - lowerMedian(beforeUs)) / periodUs + m_carryPeriods;
		const int64_t skipped= std::max<int64_t>(0, std::llround(pausePeriods));
		m_carryPeriods= std::clamp(pausePeriods - (double)skipped, -0.5, 0.5);
		m_skippedPositionCount+= skipped;
		placeFirstUnplaced(m_lastPosition + 1 + skipped, outPositions);
	}
}

// -- TakeEncoder -----
TakeEncoder::TakeEncoder() {}

TakeEncoder::~TakeEncoder()
{
	if (m_thread.joinable())
		takeResult();
}

bool TakeEncoder::start(const TakeEncoderJob& job)
{
	if (isRunning())
		return false;

	m_queue.clear();
	m_maxQueuedFrames= job.maxQueuedFrames;
	m_maxQueuedFramesWhileOpening= std::max(job.maxQueuedFramesWhileOpening, job.maxQueuedFrames);
	m_bOpening= true;
	m_queueStretch= 0;
	m_bFinishRequested= false;
	m_bDone= false;
	m_framesWritten= 0;
	m_framesDropped= 0;
	m_timeline.reset(job.fps, job.bStampMeasuredRate && !job.bStill);
	m_awaitingPlace.clear();
	m_lastTakenPosition= -1;
	m_result= TakeEncoderResult();
	m_thread= std::thread(&TakeEncoder::threadMain, this, std::make_shared<TakeEncoderJob>(job));
	return true;
}

size_t TakeEncoder::getUsualQueueLimit() const
{
	return m_bOpening ? m_maxQueuedFramesWhileOpening : m_maxQueuedFrames;
}

size_t TakeEncoder::getQueueLimit() const { return getUsualQueueLimit() + m_queueStretch; }

bool TakeEncoder::queuePlacedFrames(const std::vector<int64_t>& positions)
{
	size_t queuedCount= 0;
	bool bAnyWaited= false;
	for (const int64_t position : positions)
	{
		// The frame pushed last is the only one in the list that did not wait
		bAnyWaited|= m_awaitingPlace.size() > 1;
		AwaitingFrame& awaiting= m_awaitingPlace.front();
		if (awaiting.bTaken)
		{
			awaiting.packet.timelinePosition= position;
			m_lastTakenPosition= position;
			m_queue.push_back(std::move(awaiting.packet));
			++queuedCount;
		}
		m_awaitingPlace.pop_front();
	}

	// Each frame of a batch that waited was taken against the queue as it stood then, so the batch must not make the
	// frames after it drop. The stretch is the largest batch rather than their sum, so an encoder that never catches
	// up still has a bounded queue.
	if (bAnyWaited)
	{
		m_queueStretch= std::max(m_queueStretch, queuedCount);
	}
	return queuedCount > 0;
}

bool TakeEncoder::pushFrame(TakeFramePacket&& packet)
{
	if (!isRunning())
		return false;

	bool bTaken= false;
	bool bQueued= false;
	{
		std::lock_guard<std::mutex> lock(m_queueMutex);
		if (m_bFinishRequested)
			return false;

		// A full queue drops the newest frame. The frames waiting for their place are not in it. The take's first
		// arrival is placed at once at position 0 and finds the queue empty, so unless the job allows no queue at all,
		// movie frame 0 is the first arrival, where plate zero belongs, and every later position has a frame to hold.
		bTaken= m_queue.size() < getQueueLimit();
		if (!bTaken)
		{
			++m_framesDropped;
		}

		// Every frame pushed arrived, so a dropped one still takes its place on the timeline and counts toward the rate
		const int64_t captureTimestampUs= packet.captureTimestampUs;
		AwaitingFrame awaiting;
		awaiting.bTaken= bTaken;
		if (bTaken)
		{
			awaiting.packet= std::move(packet);
		}
		m_awaitingPlace.push_back(std::move(awaiting));

		m_placedPositions.clear();
		m_timeline.addArrival(captureTimestampUs, m_placedPositions);
		bQueued= queuePlacedFrames(m_placedPositions);
	}
	if (bQueued)
	{
		m_queueCondVar.notify_one();
	}
	return bTaken;
}

void TakeEncoder::requestFinish()
{
	if (!isRunning())
		return;

	{
		std::lock_guard<std::mutex> lock(m_queueMutex);
		m_bFinishRequested= true;
		// No arrival comes after the finish, so every frame still waiting is placed, and a take shorter than the
		// fit's window settles it here
		m_placedPositions.clear();
		m_timeline.finish(m_placedPositions);
		queuePlacedFrames(m_placedPositions);
	}
	m_queueCondVar.notify_one();
}

TakeArrivalFit TakeEncoder::getArrivalFit()
{
	std::lock_guard<std::mutex> lock(m_queueMutex);
	return m_timeline.getArrivalFit();
}

bool TakeEncoder::getSettledPlateZeroUs(int64_t& outPlateZeroUs)
{
	std::lock_guard<std::mutex> lock(m_queueMutex);
	const TakeArrivalFit& arrivalFit= m_timeline.getArrivalFit();
	return arrivalFit.isSettled() && arrivalFit.getPlateZeroUs(outPlateZeroUs);
}

int64_t TakeEncoder::getLastTakenPosition()
{
	std::lock_guard<std::mutex> lock(m_queueMutex);
	return m_lastTakenPosition;
}

int64_t TakeEncoder::getArrivalsAwaitingPlace()
{
	std::lock_guard<std::mutex> lock(m_queueMutex);
	return static_cast<int64_t>(m_awaitingPlace.size());
}

bool TakeEncoder::isOpening()
{
	std::lock_guard<std::mutex> lock(m_queueMutex);
	return m_bOpening;
}

TakeEncoderResult TakeEncoder::takeResult()
{
	requestFinish();
	if (m_thread.joinable())
		m_thread.join();

	m_bDone= false;
	TakeEncoderResult result= std::move(m_result);
	m_result= TakeEncoderResult();
	return result;
}

// Encoder thread. Owns the writers; the only shared state is the queue, the
// finish flag, the written-frame counter, and the result handed back once done.
void TakeEncoder::threadMain(std::shared_ptr<TakeEncoderJob> job)
{
	MIKAN_PROFILE_THREAD("Recorder encode");

	TakeEncoderResult result;
	MovieWriter movieWriter;
	std::unique_ptr<PoseTrackWriter> poseTrackWriter;
	std::unique_ptr<FrameMapWriter> frameMapWriter;
	if (job->bWriteFrameMap)
	{
		frameMapWriter= std::make_unique<FrameMapWriter>(job->sessionId);
	}
	int64_t frameIndex= 0;
	int64_t framesHeld= 0;
	bool bWriteFailed= false;
	// The timeline position of each movie frame
	std::vector<int64_t> framePositions;
	std::vector<PendingPoseRecord> pendingPoses;
	std::vector<std::unique_ptr<ExtraMovieState>> extraMovies;
	for (const TakeExtraMovieJob& extraJob : job->extraMovies)
	{
		auto extra= std::make_unique<ExtraMovieState>();
		extra->bFailed= extraJob.width <= 0 || extraJob.height <= 0;
		if (!extra->bFailed)
		{
			extra->blackFrame= cv::Mat::zeros(extraJob.height, extraJob.width, CV_8UC3);
		}
		extraMovies.push_back(std::move(extra));
	}
	bool bLoggedPictureMismatch= false;
	// The positions a pause or a dropped frame skipped are filled with the frame before them. A job that keeps its
	// nominal rate closes them up.
	const bool bFillSkippedPositions= job->bStampMeasuredRate && !job->bStill;
	// The last packet written and its position, which a skipped position writes again
	TakeFramePacket previousPacket;
	int64_t previousPosition= -1;

	// The records of one movie frame: its written frame, its position and its pose
	auto appendFrameRecords= [&](const TakeFramePacket& packet, int64_t position, bool bHeld)
	{
		TakeWrittenFrame writtenFrame;
		writtenFrame.captureTimestampUs= packet.captureTimestampUs;
		writtenFrame.bHeld= bHeld;
		writtenFrame.lightBytes= packet.lightBytes;
		writtenFrame.itemTransforms= packet.itemTransforms;
		writtenFrame.focusDistance= packet.focusDistance;
		writtenFrame.apertureDiameterMM= packet.apertureDiameterMM;
		result.writtenFrames.push_back(std::move(writtenFrame));
		framePositions.push_back(position);
		if (poseTrackWriter && packet.bHasPose)
		{
			pendingPoses.push_back({frameIndex, packet.captureTimestampUs, packet.cameraToStage,
									packet.sourceFrameIndex, packet.clientFrames});
		}

		++frameIndex;
		if (bHeld)
		{
			++framesHeld;
		}
		m_framesWritten= frameIndex;
	};

	// One movie frame from the packet, into the movie, every extra movie and the records, so a held frame reaches
	// every file a frame does. False when the movie could not be opened or written.
	auto writeMovieFrame= [&](const TakeFramePacket& packet, int64_t position, bool bHeld) -> bool
	{
		if (!movieWriter.isOpen())
		{
			if (!movieWriter.open(job->stemPath, packet.bgr.cols, packet.bgr.rows, job->fps))
			{
				result.error= eTakeEncoderError::writerOpenFailed;
				return false;
			}
			result.mediaPath= movieWriter.getPath();
			result.backendName= movieWriter.getBackendName();
		}

		if (!movieWriter.write(packet.bgr))
		{
			result.error= eTakeEncoderError::writeFailed;
			return false;
		}

		// Each extra movie takes its frame beside the main one. A packet that does not carry the job's pictures
		// is a caller's bug, and its frame is black, so every movie keeps the main movie's frame count.
		const bool bPictureCountMatches= packet.extraBgr.size() == extraMovies.size();
		for (size_t extraIndex= 0; extraIndex < extraMovies.size(); ++extraIndex)
		{
			ExtraMovieState& extra= *extraMovies[extraIndex];
			const TakeExtraMovieJob& extraJob= job->extraMovies[extraIndex];
			if (extra.bFailed)
				continue;

			const cv::Mat* picture= &extra.blackFrame;
			if (bPictureCountMatches && packet.extraBgr[extraIndex].cols == extraJob.width
				&& packet.extraBgr[extraIndex].rows == extraJob.height && packet.extraBgr[extraIndex].type() == CV_8UC3)
			{
				picture= &packet.extraBgr[extraIndex];
			}
			else if (!bLoggedPictureMismatch)
			{
				MIKAN_MT_LOG_ERROR("TakeEncoder")
					<< "A frame of " << job->stemPath.filename() << " carries " << packet.extraBgr.size()
					<< " pictures where the job has " << extraMovies.size()
					<< " extra movies, or one of the wrong size, so its extra frames are black";
				bLoggedPictureMismatch= true;
			}

			if (!extra.writer.isOpen()
				&& !extra.writer.open(extraJob.stemPath, extraJob.width, extraJob.height, job->fps))
			{
				MIKAN_MT_LOG_ERROR("TakeEncoder") << "Could not open the movie " << extraJob.stemPath.filename();
				extra.bFailed= true;
				continue;
			}
			if (!extra.writer.write(*picture))
			{
				MIKAN_MT_LOG_ERROR("TakeEncoder") << "Could not write to the movie " << extra.writer.getPath();
				extra.bFailed= true;
				continue;
			}
			++extra.framesWritten;
		}

		appendFrameRecords(packet, position, bHeld);
		return true;
	};

	while (true)
	{
		TakeFramePacket packet;
		bool bHavePacket= false;
		{
			std::unique_lock<std::mutex> lock(m_queueMutex);
			m_queueCondVar.wait(lock, [this]() { return !m_queue.empty() || m_bFinishRequested; });
			if (!m_queue.empty())
			{
				packet= std::move(m_queue.front());
				m_queue.pop_front();
				bHavePacket= true;
				// The movies opened on the first frame, and the backlog of that wait is gone. An encoder that never
				// drains its backlog leaves the deeper queue once it has written that many frames.
				if (m_bOpening && frameIndex > 0
					&& (m_queue.size() < m_maxQueuedFrames
						|| frameIndex >= static_cast<int64_t>(m_maxQueuedFramesWhileOpening)))
				{
					m_bOpening= false;
				}
				// The batch a pause held back has drained, so the queue keeps its usual limit again
				if (m_queueStretch > 0 && m_queue.size() < std::max<size_t>(getUsualQueueLimit(), 1))
				{
					m_queueStretch= 0;
				}
			}
			else if (m_bFinishRequested)
			{
				break;
			}
		}
		if (!bHavePacket)
			continue;

		if (job->bWritePoseTrack && !poseTrackWriter)
		{
			poseTrackWriter= std::make_unique<PoseTrackWriter>(job->sessionId, packet.bgr.cols, packet.bgr.rows);
		}

		if (job->bStill)
		{
			// One frame only; anything after it is ignored
			if (frameIndex > 0)
				continue;

			std::filesystem::path imagePath= job->stemPath;
			imagePath+= ".jpg";
			if (!cv::imwrite(imagePath.string(), packet.bgr, {cv::IMWRITE_JPEG_QUALITY, k_jpegQuality}))
			{
				bWriteFailed= true;
				result.error= eTakeEncoderError::writeFailed;
				break;
			}
			result.mediaPath= imagePath;
			result.backendName= "jpeg";
			appendFrameRecords(packet, packet.timelinePosition, false);
			continue;
		}

		// The frame before holds each position skipped since it, without a copy of its pictures
		if (bFillSkippedPositions && previousPosition >= 0)
		{
			for (int64_t heldPosition= previousPosition + 1; heldPosition < packet.timelinePosition; ++heldPosition)
			{
				if (!writeMovieFrame(previousPacket, heldPosition, true))
				{
					bWriteFailed= true;
					break;
				}
			}
		}
		if (bWriteFailed || !writeMovieFrame(packet, packet.timelinePosition, false))
		{
			bWriteFailed= true;
			break;
		}
		previousPosition= packet.timelinePosition;
		previousPacket= std::move(packet);
	}
	previousPacket= TakeFramePacket();

	result.framesWritten= frameIndex;
	result.framesHeld= framesHeld;
	result.frameRate= job->fps;
	// Pushes stop once the finish is requested, so the arrivals are complete
	int64_t framesDropped= 0;
	{
		std::lock_guard<std::mutex> lock(m_queueMutex);
		result.arrivalFit= m_timeline.getArrivalFit();
		framesDropped= m_framesDropped;
	}
	const TakeArrivalFit& arrivalFit= result.arrivalFit;
	const bool bArrivalsFitted= arrivalFit.getMeasuredRate() > 0.0;

	// The movie is closed first, so its rate can be stamped and the presentation times follow
	const bool bMovieLanded= !bWriteFailed && !job->bStill && frameIndex > 0 && movieWriter.close();
	Mp4FrameRate stampedRate;
	if (bMovieLanded && job->bStampMeasuredRate)
	{
		result.measuredFrameRate= arrivalFit.getMeasuredRate();
		const Mp4FrameRate candidate= Mp4FrameRate::nearest(result.measuredFrameRate, frameIndex);
		if (candidate.isValid())
		{
			std::string stampError;
			const eMp4StampResult stampResult=
				Mp4FrameRateStamp::stamp(result.mediaPath, candidate, frameIndex, stampError);
			if (stampResult == eMp4StampResult::stamped)
			{
				stampedRate= candidate;
				result.frameRate= candidate.getRate();
				result.bStampedMeasuredRate= true;
				MIKAN_MT_LOG_INFO("TakeEncoder")
					<< "Stamped " << result.mediaPath.filename() << " at " << candidate.timescale << "/"
					<< candidate.sampleDelta << " fps (" << result.frameRate << ", measured "
					<< result.measuredFrameRate << " by least squares over " << arrivalFit.getArrivalCount()
					<< " arrivals, " << framesDropped << " dropped, " << framesHeld << " frames held, nominal "
					<< job->fps << "), the first arrival " << arrivalFit.getFirstArrivalResidualUs() / 1000.0
					<< " ms from the fitted line";
			}
			else if (stampResult == eMp4StampResult::refused)
			{
				MIKAN_MT_LOG_WARNING("TakeEncoder")
					<< "Kept the nominal rate of " << result.mediaPath.filename() << ": " << stampError;
			}
			else
			{
				MIKAN_MT_LOG_ERROR("TakeEncoder") << stampError;
				bWriteFailed= true;
				result.error= eTakeEncoderError::writeFailed;
			}
		}
		else
		{
			MIKAN_MT_LOG_INFO("TakeEncoder")
				<< "Kept the nominal rate of " << result.mediaPath.filename() << ": the take is too short to measure";
		}
	}

	// The presentation time the movie gives each frame, and the pose records at those times. Frame 0 sits at plate
	// zero, where the stems begin. A take too short to measure keeps each later frame's arrival, which lies past
	// plate zero unless the frame arrived a whole period early off the window's line, so the guard that keeps the
	// times strictly increasing for the anchors almost never moves one. Its held frames have no arrival of their
	// own, so they are spread evenly between the frame they hold and the arrival of the frame after them.
	int64_t plateZeroUs= 0;
	if (!arrivalFit.getPlateZeroUs(plateZeroUs) && !result.writtenFrames.empty())
	{
		plateZeroUs= result.writtenFrames.front().captureTimestampUs;
	}
	int64_t previousFittedUs= 0;
	int64_t heldRunStartUs= 0;
	int64_t heldRunEndUs= 0;
	int64_t heldRunLength= 0;
	int64_t heldRunIndex= 0;
	const int64_t writtenFrameCount= static_cast<int64_t>(result.writtenFrames.size());
	for (int64_t index= 0; index < writtenFrameCount; ++index)
	{
		TakeWrittenFrame& writtenFrame= result.writtenFrames[index];
		const int64_t timeUs= stampedRate.isValid() ? stampedRate.getFrameTimeUs(index)
													: static_cast<int64_t>(std::llround(index * 1000000.0 / job->fps));
		int64_t fittedTimestampUs= plateZeroUs;
		if (bArrivalsFitted)
		{
			fittedTimestampUs= arrivalFit.getLineTimeUs(framePositions[index]);
		}
		else if (writtenFrame.bHeld)
		{
			if (!result.writtenFrames[index - 1].bHeld)
			{
				heldRunStartUs= std::max(previousFittedUs, writtenFrame.captureTimestampUs);
				heldRunLength= 0;
				while (index + heldRunLength < writtenFrameCount && result.writtenFrames[index + heldRunLength].bHeld)
				{
					++heldRunLength;
				}
				// A run cut short by a failed write has no frame after it
				heldRunEndUs= index + heldRunLength < writtenFrameCount
								  ? result.writtenFrames[index + heldRunLength].captureTimestampUs
								  : heldRunStartUs + heldRunLength + 1;
				heldRunIndex= 0;
			}
			++heldRunIndex;
			fittedTimestampUs=
				std::max<int64_t>(heldRunStartUs
									  + std::llround((double)(heldRunEndUs - heldRunStartUs) * (double)heldRunIndex
													 / (double)(heldRunLength + 1)),
								  previousFittedUs + 1);
		}
		else if (index > 0)
		{
			fittedTimestampUs= std::max(writtenFrame.captureTimestampUs, previousFittedUs + 1);
		}
		previousFittedUs= fittedTimestampUs;
		writtenFrame.timeUs= timeUs;
		writtenFrame.fittedTimestampUs= fittedTimestampUs;
	}
	if (poseTrackWriter)
	{
		for (const PendingPoseRecord& pose : pendingPoses)
		{
			poseTrackWriter->append(result.writtenFrames[pose.frameIndex].timeUs, pose.captureTimestampUs,
									pose.cameraToStage, job->fx, job->fy, job->cx, job->cy);
			if (frameMapWriter)
			{
				frameMapWriter->append(pose.sourceFrameIndex, pose.clientFrames);
			}
		}
	}

	std::filesystem::path trackPath= job->stemPath;
	trackPath+= ".pose.json";
	if (!bWriteFailed)
	{
		if (!job->bStill)
		{
			if (frameIndex == 0)
			{
				result.error= eTakeEncoderError::noFrames;
			}
			else if (!bMovieLanded)
			{
				result.error= eTakeEncoderError::writeFailed;
			}
		}
		else if (frameIndex == 0)
		{
			result.error= eTakeEncoderError::noFrames;
		}

		if (result.error == eTakeEncoderError::none && poseTrackWriter && poseTrackWriter->getFrameCount() > 0)
		{
			if (poseTrackWriter->writeToFile(trackPath))
			{
				result.bWrotePoseTrack= true;
			}
			else
			{
				result.error= eTakeEncoderError::writeFailed;
			}
		}

		// The map indexes the pose records, so it lands only beside a written track
		if (result.error == eTakeEncoderError::none && frameMapWriter && result.bWrotePoseTrack)
		{
			std::filesystem::path frameMapPath= job->stemPath;
			frameMapPath+= ".frames.json";
			if (!frameMapWriter->writeToFile(frameMapPath))
			{
				result.error= eTakeEncoderError::writeFailed;
			}
		}
	}

	result.bOk= (result.error == eTakeEncoderError::none);

	// An extra movie is whole when it holds every frame of the main movie and plays at its rate
	for (size_t extraIndex= 0; extraIndex < extraMovies.size(); ++extraIndex)
	{
		ExtraMovieState& extra= *extraMovies[extraIndex];
		TakeExtraMovieResult extraResult;
		extraResult.mediaPath= extra.writer.getPath();
		extraResult.framesWritten= extra.framesWritten;

		const bool bClosed= extra.writer.isOpen() && extra.writer.close();
		bool bWhole= result.bOk && !extra.bFailed && bClosed && extra.framesWritten == frameIndex;
		if (bWhole && stampedRate.isValid())
		{
			std::string stampError;
			if (Mp4FrameRateStamp::stamp(extraResult.mediaPath, stampedRate, frameIndex, stampError)
				!= eMp4StampResult::stamped)
			{
				MIKAN_MT_LOG_ERROR("TakeEncoder")
					<< "Could not stamp " << extraResult.mediaPath.filename() << " with the rate of "
					<< result.mediaPath.filename() << ": " << stampError;
				bWhole= false;
			}
		}

		if (!bWhole)
		{
			if (result.bOk)
			{
				MIKAN_MT_LOG_WARNING("TakeEncoder")
					<< "Left out the movie " << job->extraMovies[extraIndex].stemPath.filename() << ": "
					<< extra.framesWritten << " of " << frameIndex << " frames written";
			}
			std::error_code ec;
			if (!extraResult.mediaPath.empty())
				std::filesystem::remove(extraResult.mediaPath, ec);
		}

		extraResult.bWhole= bWhole;
		result.extraMovies.push_back(extraResult);
	}

	if (result.bOk)
	{
		MIKAN_MT_LOG_INFO("TakeEncoder") << "Wrote " << result.mediaPath.filename() << " (" << frameIndex
										 << " frame(s), " << framesHeld << " held, " << result.backendName << ")"
										 << (poseTrackWriter ? " with pose track" : "");
	}
	else
	{
		// A failed shot leaves nothing behind, so the retry starts clean
		std::error_code ec;
		if (!result.mediaPath.empty())
			std::filesystem::remove(result.mediaPath, ec);
		if (result.bWrotePoseTrack)
		{
			std::filesystem::remove(trackPath, ec);
			result.bWrotePoseTrack= false;
		}
		MIKAN_MT_LOG_ERROR("TakeEncoder")
			<< "Capture failed for " << job->stemPath.filename() << " after " << frameIndex << " frame(s)";
	}

	m_result= result;
	m_bDone= true;
}

// -- TakePacker -----
TakePacker::TakePacker() {}

TakePacker::~TakePacker()
{
	if (m_thread.joinable())
		m_thread.join();
}

bool TakePacker::start(const CapturePackRequest& request)
{
	if (isRunning())
		return false;

	m_bDone= false;
	m_result= TakePackResult();
	m_thread= std::thread(
		[this, request]()
		{
			MIKAN_PROFILE_THREAD("Recorder pack");

			TakePackResult result;
			result.bOk= CapturePacker::pack(request, result.error);
			result.capturePath= request.outputPath;
			if (!result.bOk)
			{
				MIKAN_MT_LOG_ERROR("TakePacker")
					<< "Packing " << request.outputPath.filename() << " failed: " << result.error;
			}

			m_result= result;
			m_bDone= true;
		});
	return true;
}

TakePackResult TakePacker::takeResult()
{
	if (m_thread.joinable())
		m_thread.join();

	m_bDone= false;
	TakePackResult result= std::move(m_result);
	m_result= TakePackResult();
	return result;
}
