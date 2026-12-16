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

void TakeArrivalFit::addArrival(int64_t arrivalIndex, int64_t captureTimestampUs)
{
	if (m_arrivalCount == 0)
	{
		m_firstIndex= arrivalIndex;
		m_firstTimeUs= captureTimestampUs;
	}
	++m_arrivalCount;

	const int64_t index= arrivalIndex - m_firstIndex;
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

int64_t TakeArrivalFit::getLineTimeUs(int64_t arrivalIndex) const
{
	TakeArrivalFit scratch;
	const double plateZeroOffsetUs= getSettledView(scratch).m_plateZeroOffsetUs;
	return m_firstTimeUs + std::llround(plateZeroOffsetUs + getFramePeriodUs() * (double)(arrivalIndex - m_firstIndex));
}

double TakeArrivalFit::getFirstArrivalResidualUs() const
{
	TakeArrivalFit scratch;
	return -getSettledView(scratch).m_plateZeroOffsetUs;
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
	m_bFinishRequested= false;
	m_bDone= false;
	m_framesWritten= 0;
	m_framesDropped= 0;
	m_arrivalFit.reset();
	m_lastTakenArrivalIndex= -1;
	m_result= TakeEncoderResult();
	m_thread= std::thread(&TakeEncoder::threadMain, this, std::make_shared<TakeEncoderJob>(job));
	return true;
}

bool TakeEncoder::pushFrame(TakeFramePacket&& packet)
{
	if (!isRunning())
		return false;

	{
		std::lock_guard<std::mutex> lock(m_queueMutex);
		if (m_bFinishRequested)
			return false;

		// Every frame pushed arrived, so a dropped one still counts toward the rate
		packet.arrivalIndex= m_arrivalFit.getArrivalCount();
		m_arrivalFit.addArrival(packet.arrivalIndex, packet.captureTimestampUs);

		// A full queue drops the newest frame
		if (m_queue.size() >= (m_bOpening ? m_maxQueuedFramesWhileOpening : m_maxQueuedFrames))
		{
			++m_framesDropped;
			return false;
		}
		m_lastTakenArrivalIndex= packet.arrivalIndex;
		m_queue.push_back(std::move(packet));
	}
	m_queueCondVar.notify_one();
	return true;
}

void TakeEncoder::requestFinish()
{
	if (!isRunning())
		return;

	{
		std::lock_guard<std::mutex> lock(m_queueMutex);
		m_bFinishRequested= true;
		// No arrival comes after the finish, so a take shorter than the window ends it here
		m_arrivalFit.settle();
	}
	m_queueCondVar.notify_one();
}

TakeArrivalFit TakeEncoder::getArrivalFit()
{
	std::lock_guard<std::mutex> lock(m_queueMutex);
	return m_arrivalFit;
}

bool TakeEncoder::getSettledPlateZeroUs(int64_t& outPlateZeroUs)
{
	std::lock_guard<std::mutex> lock(m_queueMutex);
	return m_arrivalFit.isSettled() && m_arrivalFit.getPlateZeroUs(outPlateZeroUs);
}

int64_t TakeEncoder::getLastTakenArrivalIndex()
{
	std::lock_guard<std::mutex> lock(m_queueMutex);
	return m_lastTakenArrivalIndex;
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
	bool bWriteFailed= false;
	std::vector<int64_t> captureTimestamps;
	std::vector<int64_t> arrivalIndices;
	std::vector<std::vector<uint8_t>> lightBytes;
	std::vector<std::vector<glm::mat4>> itemTransforms;
	std::vector<float> focusDistances;
	std::vector<float> apertureDiametersMM;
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
		}
		else
		{
			if (!movieWriter.isOpen())
			{
				if (!movieWriter.open(job->stemPath, packet.bgr.cols, packet.bgr.rows, job->fps))
				{
					bWriteFailed= true;
					result.error= eTakeEncoderError::writerOpenFailed;
					break;
				}
				result.mediaPath= movieWriter.getPath();
				result.backendName= movieWriter.getBackendName();
			}

			if (!movieWriter.write(packet.bgr))
			{
				bWriteFailed= true;
				result.error= eTakeEncoderError::writeFailed;
				break;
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
					&& packet.extraBgr[extraIndex].rows == extraJob.height
					&& packet.extraBgr[extraIndex].type() == CV_8UC3)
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
		}

		captureTimestamps.push_back(packet.captureTimestampUs);
		arrivalIndices.push_back(packet.arrivalIndex);
		lightBytes.push_back(std::move(packet.lightBytes));
		itemTransforms.push_back(std::move(packet.itemTransforms));
		focusDistances.push_back(packet.focusDistance);
		apertureDiametersMM.push_back(packet.apertureDiameterMM);
		if (poseTrackWriter && packet.bHasPose)
		{
			pendingPoses.push_back({frameIndex, packet.captureTimestampUs, packet.cameraToStage,
									packet.sourceFrameIndex, std::move(packet.clientFrames)});
		}

		++frameIndex;
		m_framesWritten= frameIndex;
	}

	result.framesWritten= frameIndex;
	result.frameRate= job->fps;
	// Pushes stop once the finish is requested, so the arrivals are complete
	{
		std::lock_guard<std::mutex> lock(m_queueMutex);
		result.arrivalFit= m_arrivalFit;
	}
	const TakeArrivalFit& arrivalFit= result.arrivalFit;
	const bool bArrivalsFitted= arrivalFit.getMeasuredRate() > 0.0;

	// The movie is closed first, so its rate can be stamped and the presentation times follow
	const bool bMovieLanded= !bWriteFailed && !job->bStill && frameIndex > 0 && movieWriter.close();
	Mp4FrameRate stampedRate;
	if (bMovieLanded && job->bStampMeasuredRate)
	{
		const int64_t framesDropped= arrivalFit.getArrivalCount() - frameIndex;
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
					<< " arrivals, " << framesDropped << " dropped, nominal " << job->fps << "), the first arrival "
					<< arrivalFit.getFirstArrivalResidualUs() / 1000.0 << " ms from the fitted line";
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
	// times strictly increasing for the anchors almost never moves one.
	int64_t plateZeroUs= 0;
	if (!arrivalFit.getPlateZeroUs(plateZeroUs) && !captureTimestamps.empty())
	{
		plateZeroUs= captureTimestamps.front();
	}
	int64_t previousFittedUs= 0;
	for (int64_t index= 0; index < (int64_t)captureTimestamps.size(); ++index)
	{
		const int64_t timeUs= stampedRate.isValid() ? stampedRate.getFrameTimeUs(index)
													: static_cast<int64_t>(std::llround(index * 1000000.0 / job->fps));
		int64_t fittedTimestampUs= plateZeroUs;
		if (bArrivalsFitted)
		{
			fittedTimestampUs= arrivalFit.getLineTimeUs(arrivalIndices[index]);
		}
		else if (index > 0)
		{
			fittedTimestampUs= std::max(captureTimestamps[index], previousFittedUs + 1);
		}
		previousFittedUs= fittedTimestampUs;
		TakeWrittenFrame writtenFrame;
		writtenFrame.captureTimestampUs= captureTimestamps[index];
		writtenFrame.timeUs= timeUs;
		writtenFrame.fittedTimestampUs= fittedTimestampUs;
		writtenFrame.lightBytes= std::move(lightBytes[index]);
		writtenFrame.itemTransforms= std::move(itemTransforms[index]);
		writtenFrame.focusDistance= focusDistances[index];
		writtenFrame.apertureDiameterMM= apertureDiametersMM[index];
		result.writtenFrames.push_back(std::move(writtenFrame));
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
										 << " frame(s), " << result.backendName << ")"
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
