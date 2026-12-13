#pragma once

#include "CapturePacker.h"

#include "glm/ext/matrix_float4x4.hpp"

#include <opencv2/core.hpp>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

enum class eTakeEncoderError : int
{
	none,
	noFrames,
	writerOpenFailed,
	writeFailed,
};

// One frame on its way to the encoder thread
struct TakeFramePacket
{
	// CV_8UC3 BGR
	cv::Mat bgr;
	// The steady clock time the frame was taken at
	int64_t captureTimestampUs= 0;
	bool bHasPose= false;
	glm::mat4 cameraToStage= glm::mat4(1.f);
	// The index the frame's producer knows it by, written to the frame map
	int64_t sourceFrameIndex= -1;
};

// What one encoder run writes
struct TakeEncoderJob
{
	// One JPEG from the first frame rather than a movie
	bool bStill= false;
	// The media path without its extension. The pose track lands at
	// <stem>.pose.json and the frame map at <stem>.frames.json.
	std::filesystem::path stemPath;
	std::string sessionId;
	double fps= 30.0;
	// Pinhole intrinsics of the frames, for every pose record
	bool bWritePoseTrack= false;
	double fx= 0.0;
	double fy= 0.0;
	double cx= 0.0;
	double cy= 0.0;
	// The source frame index of every pose record, in record order
	bool bWriteFrameMap= false;
	// Frames waiting for the encoder. Deeper hides a slow encoder longer but holds
	// that many full frames in memory.
	size_t maxQueuedFrames= 8;
};

struct TakeEncoderResult
{
	bool bOk= false;
	eTakeEncoderError error= eTakeEncoderError::none;
	std::filesystem::path mediaPath;
	std::string backendName;
	int64_t framesWritten= 0;
	bool bWrotePoseTrack= false;
};

// Encodes the frames of one take on a thread of its own: a constant-rate movie
// through MovieWriter, or one JPEG, with the pose track and the frame map beside
// it. A pose record's time_us is the constant-rate presentation time of its
// frame. A frame the queue cannot take is dropped together with its pose, so the
// movie and the track stay in lockstep. A failed run leaves no media behind.
//
// Called from one owning thread. The owner pushes frames, requests the finish,
// polls isDone() and then takes the result.
class TakeEncoder
{
public:
	TakeEncoder();
	~TakeEncoder();
	TakeEncoder(const TakeEncoder&)= delete;
	TakeEncoder& operator=(const TakeEncoder&)= delete;

	// False while a run is in progress
	bool start(const TakeEncoderJob& job);
	// False when the queue is full and the frame was dropped, or nothing runs
	bool pushFrame(TakeFramePacket&& packet);
	// The encoder drains its queue and closes the files
	void requestFinish();
	// Between start() and takeResult()
	bool isRunning() const { return m_thread.joinable(); }
	// The thread has closed its files and the result is ready
	bool isDone() const { return m_bDone; }
	// Joins the thread, requesting the finish first when it was not, and hands
	// back the run's result
	TakeEncoderResult takeResult();

	int64_t getFramesWritten() const { return m_framesWritten; }
	int64_t getFramesDropped() const { return m_framesDropped; }

private:
	void threadMain(std::shared_ptr<TakeEncoderJob> job);

	std::thread m_thread;
	std::mutex m_queueMutex;
	std::condition_variable m_queueCondVar;
	std::deque<TakeFramePacket> m_queue;
	size_t m_maxQueuedFrames= 0;
	bool m_bFinishRequested= false;
	std::atomic<bool> m_bDone{false};
	std::atomic<int64_t> m_framesWritten{0};
	int64_t m_framesDropped= 0;
	TakeEncoderResult m_result;
};

struct TakePackResult
{
	bool bOk= false;
	std::filesystem::path capturePath;
	std::string error;
};

// Packs a working directory into a capture archive on a thread of its own, which
// for a long movie is too much to do on the main thread. Same calling pattern as
// TakeEncoder.
class TakePacker
{
public:
	TakePacker();
	~TakePacker();
	TakePacker(const TakePacker&)= delete;
	TakePacker& operator=(const TakePacker&)= delete;

	bool start(const CapturePackRequest& request);
	bool isRunning() const { return m_thread.joinable(); }
	bool isDone() const { return m_bDone; }
	TakePackResult takeResult();

private:
	std::thread m_thread;
	std::atomic<bool> m_bDone{false};
	TakePackResult m_result;
};
