#pragma once

#include "CapturePacker.h"
#include "ClientFrameStamp.h"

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
#include <vector>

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
	// The client frame each client's picture in the frame came from, written to the frame map
	ClientFrameStampList clientFrames;
	// One CV_8UC3 BGR picture per extra movie of the job, in job order, each of that movie's size. The packet carries
	// them so a dropped frame drops from every movie at once.
	std::vector<cv::Mat> extraBgr;
	// The channel bytes of each light when the frame was composited, three per light in the job owner's light order.
	// The packet carries them so a dropped frame drops its sample.
	std::vector<uint8_t> lightBytes;
	// The world transform of each item when the frame was composited, in the job owner's item order, and the camera's
	// focus and aperture then. The packet carries them so a dropped frame drops its sample.
	std::vector<glm::mat4> itemTransforms;
	float focusDistance= 1.f;
	float apertureDiameterMM= 0.f;
	// The frame's place among every frame pushed to the encoder, dropped ones
	// included. Assigned by TakeEncoder::pushFrame.
	int64_t arrivalIndex= 0;
};

// A movie written frame for frame beside the main one, from each packet's picture for it
struct TakeExtraMovieJob
{
	// The media path without its extension
	std::filesystem::path stemPath;
	int width= 0;
	int height= 0;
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
	// Frames waiting while the movies open. Opening blocks the encoder for many frame
	// times, so the queue takes this many until the first frame is written and the
	// backlog has drained under maxQueuedFrames, or until this many frames are written.
	size_t maxQueuedFramesWhileOpening= 90;
	// Stamp the movie with the rate its frames really arrived at, measured from their
	// capture timestamps, in place of fps. The pose records' time_us follow the
	// stamped rate. A take too short to measure, or a movie the stamp refuses, keeps fps.
	bool bStampMeasuredRate= false;
	// Movies with exactly the main movie's frames, rate and stamp. A still writes none.
	std::vector<TakeExtraMovieJob> extraMovies;
};

constexpr int64_t k_minMeasuredFrames= 10;
constexpr int64_t k_minMeasuredSpanUs= 1000000;

// The rate a take's frames arrived at, as the least-squares line of each frame's
// capture timestamp against its arrival index. Every frame pushed counts, a dropped
// one included, so the movie plays at real speed between drops. A single frame's
// arrival jitters by several milliseconds, which a rate from the first and last
// frame alone would carry. The sums are kept incrementally, relative to the first
// arrival and in double precision, so a long take stores no arrivals.
class TakeArrivalFit
{
public:
	void reset();
	void addArrival(int64_t arrivalIndex, int64_t captureTimestampUs);

	int64_t getArrivalCount() const { return m_arrivalCount; }
	// Frames per second. 0 for a take under k_minMeasuredFrames frames or
	// k_minMeasuredSpanUs long, which keeps its nominal rate.
	double getMeasuredRate() const;
	// The fitted microseconds between arrivals, 0 with fewer than two arrivals
	double getFramePeriodUs() const;
	// The steady time of an arrival index on the line with the fitted slope through
	// the first arrival, which is plate zero. The first arrival when nothing was fitted.
	int64_t getLineTimeUs(int64_t arrivalIndex) const;
	// How far the first arrival lies from the least-squares line, which is the offset
	// of the whole line through it
	double getFirstArrivalResidualUs() const;

private:
	int64_t m_arrivalCount= 0;
	int64_t m_firstIndex= 0;
	int64_t m_firstTimeUs= 0;
	int64_t m_lastTimeUs= 0;
	double m_meanIndex= 0.0;
	double m_meanTimeUs= 0.0;
	double m_indexVariance= 0.0;
	double m_covariance= 0.0;
};

// One frame the encoder wrote into the movie
struct TakeWrittenFrame
{
	// The packet's steady clock time
	int64_t captureTimestampUs= 0;
	// Its constant-rate presentation time, the time_us of its pose record
	int64_t timeUs= 0;
	// Its steady time on the take's fitted arrival line, free of the frame's own
	// arrival jitter. The capture timestamp for a take too short to fit.
	int64_t fittedTimestampUs= 0;
	// The packet's light bytes
	std::vector<uint8_t> lightBytes;
	// The packet's item transforms, focus and aperture
	std::vector<glm::mat4> itemTransforms;
	float focusDistance= 1.f;
	float apertureDiameterMM= 0.f;
};

// One extra movie the encoder wrote
struct TakeExtraMovieResult
{
	std::filesystem::path mediaPath;
	// The movie holds every frame of the main movie at its rate. A movie that is not whole is removed.
	bool bWhole= false;
	int64_t framesWritten= 0;
};

struct TakeEncoderResult
{
	bool bOk= false;
	eTakeEncoderError error= eTakeEncoderError::none;
	std::filesystem::path mediaPath;
	std::string backendName;
	int64_t framesWritten= 0;
	bool bWrotePoseTrack= false;
	// Every frame of the movie in order, those without a pose included
	std::vector<TakeWrittenFrame> writtenFrames;
	// The rate the movie plays at, the exact rate the presentation times follow: the
	// stamped rate when the movie was stamped, otherwise the job's fps
	double frameRate= 0.0;
	bool bStampedMeasuredRate= false;
	// The measured rate before it was made representable, 0 when none was measured
	double measuredFrameRate= 0.0;
	// The arrivals the rate was measured from
	TakeArrivalFit arrivalFit;
	// One per extra movie of the job, in job order
	std::vector<TakeExtraMovieResult> extraMovies;
};

// Encodes the frames of one take on a thread of its own: a constant-rate movie
// through MovieWriter, or one JPEG, with the pose track and the frame map beside
// it. A pose record's time_us is the constant-rate presentation time of its
// frame, at the job's fps or at the stamped measured rate. The track is written
// at the finish, once the rate is known. A frame the queue cannot take is dropped together with its pose, its
// extra movies' pictures, its light bytes, its item transforms and its lens, so the movies, the track and the written
// frames stay in lockstep. The queue is deeper while the movies open, so the start of a take drops no frame while the
// open takes fewer than maxQueuedFramesWhileOpening frame times. The deeper queue ends once the backlog drains or that
// many frames are written. A failed run leaves no media behind.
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
	// The arrivals of every frame pushed so far, and the arrival index of the last one
	// the queue took. Owner thread.
	TakeArrivalFit getArrivalFit();
	int64_t getLastTakenArrivalIndex();
	// True while pushFrame holds the deeper queue of the opening
	bool isOpening();

private:
	void threadMain(std::shared_ptr<TakeEncoderJob> job);

	std::thread m_thread;
	std::mutex m_queueMutex;
	std::condition_variable m_queueCondVar;
	std::deque<TakeFramePacket> m_queue;
	size_t m_maxQueuedFrames= 0;
	size_t m_maxQueuedFramesWhileOpening= 0;
	// Until the first frame is written and the queue has drained under m_maxQueuedFrames, or
	// m_maxQueuedFramesWhileOpening frames are written
	bool m_bOpening= false;
	bool m_bFinishRequested= false;
	std::atomic<bool> m_bDone{false};
	std::atomic<int64_t> m_framesWritten{0};
	int64_t m_framesDropped= 0;
	TakeArrivalFit m_arrivalFit;
	int64_t m_lastTakenArrivalIndex= -1;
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
