#include "TakeWriter.h"
#include "FrameMap.h"
#include "Logger.h"
#include "MikanProfiler.h"
#include "MovieWriter.h"
#include "PoseTrack.h"

#include <opencv2/imgcodecs.hpp>

#include <cmath>
#include <system_error>
#include <utility>

namespace
{
constexpr int k_jpegQuality= 92;
} // namespace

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
	m_bFinishRequested= false;
	m_bDone= false;
	m_framesWritten= 0;
	m_framesDropped= 0;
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

		// A full queue drops the newest frame
		if (m_queue.size() >= m_maxQueuedFrames)
		{
			++m_framesDropped;
			return false;
		}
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
	}
	m_queueCondVar.notify_one();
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
		}

		if (poseTrackWriter && packet.bHasPose)
		{
			// The presentation time a constant-rate container gives this frame
			const int64_t timeUs= static_cast<int64_t>(std::llround(frameIndex * 1000000.0 / job->fps));
			poseTrackWriter->append(timeUs, packet.captureTimestampUs, packet.cameraToStage, job->fx, job->fy, job->cx,
									job->cy);
			if (frameMapWriter)
			{
				frameMapWriter->append(packet.sourceFrameIndex);
			}
		}

		++frameIndex;
		m_framesWritten= frameIndex;
	}

	result.framesWritten= frameIndex;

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
			else if (!movieWriter.close())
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
