// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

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
	// The frame's place on the take's constant-rate timeline, which a pause or a dropped frame before it skips.
	// Assigned by TakeEncoder once the timeline places the frame.
	int64_t timelinePosition= 0;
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
	// The frames are placed on a timeline that finds the pauses between them, and the
	// frame before a pause or a dropped frame is written again for each place skipped.
	bool bStampMeasuredRate= false;
	// Movies with exactly the main movie's frames, rate and stamp. A still writes none.
	std::vector<TakeExtraMovieJob> extraMovies;
};

constexpr int64_t k_minMeasuredFrames= 10;
constexpr int64_t k_minMeasuredSpanUs= 1000000;
// The window of first arrivals that settles a take's plate zero: this many arrivals, or
// up to the first arrival this long after the take's second, so a long stall right after
// the first frame does not end it
constexpr int64_t k_plateZeroWindowArrivals= 30;
constexpr int64_t k_plateZeroWindowSpanUs= 3000000;

// The line a take's frames arrived on, against their position on the take's timeline: plate
// zero, the steady time movie frame 0 belongs at, and the slope, the rate the frames arrived
// at. A pause the timeline places skips positions, so the frames after it lie on the line
// of the frames before it.
//
// Plate zero is settled from the take's first arrivals, the window, which settle() ends
// early for a shorter take. A coarse line through the window has the median of its gaps
// per index step as its period and the median of where each arrival puts index 0 as its
// intercept, so a few arrivals far from the rest, as a first frame followed by a stall,
// move neither. The window's arrivals within half a period of that line are fitted with a
// least-squares line, and those within half a period of it are kept and fitted again,
// since the coarse period can be off by enough to leave out steady arrivals at the
// window's ends. Plate zero is the intercept of that last line: a median period is off by
// enough to move a median intercept several milliseconds, where the least-squares
// intercept stays within about a millisecond of the true line under a few milliseconds
// of jitter. With one or two arrivals plate zero is the first.
//
// The slope is the least-squares slope over the kept window arrivals and every arrival
// after the window, a dropped frame included by its position, so the movie plays at real
// speed through drops and pauses. A single arrival jitters by several milliseconds, which
// a rate from the first and last arrival alone would carry. The sums are kept
// incrementally, relative to the first arrival and in double precision, so a long take
// stores no arrivals past its window.
//
// The timeline places a pause in whole periods, so an arrival it placed lies off the line
// by its jitter and by at most half a period of rounding, and the window rarely leaves one
// out. It still leaves out an arrival far off the line, which then moves neither plate
// zero nor the rate.
//
// The getters read the fit as settle() would leave it now.
class TakeArrivalFit
{
public:
	void reset();
	void addArrival(int64_t position, int64_t captureTimestampUs);
	// Ends the window with the arrivals it holds. Nothing to do with no arrival or once settled.
	void settle();
	// Plate zero is known: the window was full, or settle() ended it
	bool isSettled() const { return m_bSettled; }

	// Every arrival added, those left out of the rate included
	int64_t getArrivalCount() const { return m_arrivalCount; }
	// The window's arrivals left out of the rate, as more than half a period off its line
	int64_t getExcludedArrivalCount() const;
	// Frames per second. 0 when the arrivals in the rate are under k_minMeasuredFrames or
	// span under k_minMeasuredSpanUs, which keeps the take's nominal rate.
	double getMeasuredRate() const;
	// The fitted microseconds between arrivals, 0 with fewer than two arrivals in the rate
	double getFramePeriodUs() const;
	// The steady time of position 0. False with no arrival.
	bool getPlateZeroUs(int64_t& outPlateZeroUs) const;
	// The steady time of a position on the line with the fitted slope through plate zero at
	// position 0. Plate zero when no slope was fitted.
	int64_t getLineTimeUs(int64_t position) const;
	// How far the first arrival lies from the line, positive when it arrived late
	double getFirstArrivalResidualUs() const;

private:
	struct WindowArrival
	{
		// Both relative to the first arrival
		int64_t index= 0;
		int64_t timeUs= 0;
	};

	// This fit when settled, otherwise scratch settled from it
	const TakeArrivalFit& getSettledView(TakeArrivalFit& scratch) const;
	// The least-squares line of the window arrivals bUse marks. False with fewer than two.
	bool fitWindowLine(const std::vector<bool>& bUse, double& outInterceptUs, double& outPeriodUs) const;
	void addToRate(int64_t index, int64_t timeUs);

	int64_t m_arrivalCount= 0;
	int64_t m_firstIndex= 0;
	int64_t m_firstTimeUs= 0;
	// The arrivals held until the settle
	std::vector<WindowArrival> m_window;
	bool m_bSettled= false;
	// Plate zero relative to the first arrival
	double m_plateZeroOffsetUs= 0.0;
	int64_t m_excludedCount= 0;
	// The rate's running means and co-moments over the arrivals in it
	int64_t m_rateCount= 0;
	int64_t m_firstRateTimeUs= 0;
	int64_t m_lastRateTimeUs= 0;
	double m_meanIndex= 0.0;
	double m_meanTimeUs= 0.0;
	double m_indexVariance= 0.0;
	double m_covariance= 0.0;
};

// A gap over this many frame periods is a pause
constexpr double k_pauseGapPeriods= 1.75;
// The arrivals from the one after a pause that decide how long it was
constexpr int64_t k_pauseLookaheadArrivals= 9;
// The gaps whose median is the period until the fit measures a rate
constexpr int64_t k_timelinePeriodGaps= 30;
// The least a median of fewer gaps can be, as a part of the nominal period
constexpr double k_minEarlyPeriodRatio= 0.75;

// Places each frame a take's source delivered on the movie's constant-rate timeline, and
// fits the line of the placed frames. A gap over k_pauseGapPeriods periods is a pause, and
// the frame after it skips the positions the pause lasted, so the movie can hold the frame
// before it that long.
//
// Frames often arrive in a burst after a pause, so its length is decided from up to
// k_pauseLookaheadArrivals arrivals from the one after it, ending early at the next pause
// or at the finish: the median of where they put the position after the pause, against the
// median of where the k_pauseLookaheadArrivals arrivals placed before it put theirs, in
// periods. The rounding remainder carries to the next pause, within half a period.
//
// The period is the take's nominal one until k_timelinePeriodGaps gaps have arrived, then
// the median of those gaps, then the fitted one once the fit measures a rate. A source can
// run at half its nominal rate, where every gap looks like a pause, so while the period is
// the nominal one a pause is decided only once its whole lookahead has arrived, or at the
// finish, against the median of every gap so far, no less than k_minEarlyPeriodRatio of the
// nominal period, and that period decides first whether the gap was a pause at all.
//
// The arrivals are placed in order. An arrival with no pause before it is placed at once,
// as the position after the last, unless an earlier arrival still waits. Without pause
// finding every arrival is placed at once at the next position.
class TakeFrameTimeline
{
public:
	void reset(double nominalFps, bool bFindPauses);
	// Appends the positions this arrival placed, of it or of earlier arrivals, in arrival order
	void addArrival(int64_t captureTimestampUs, std::vector<int64_t>& outPositions);
	// Places every arrival still waiting and settles the fit. Nothing arrives after it.
	void finish(std::vector<int64_t>& outPositions);

	int64_t getArrivalCount() const { return m_arrivalCount; }
	// The arrivals not yet placed
	int64_t getUnplacedCount() const { return static_cast<int64_t>(m_unplacedUs.size()); }
	// The positions the placed pauses skipped
	int64_t getSkippedPositionCount() const { return m_skippedPositionCount; }
	// The line of the placed arrivals against their positions
	const TakeArrivalFit& getArrivalFit() const { return m_fit; }

private:
	// The period gaps are judged against, and whether the take's own arrivals established it
	double getPeriodUs(bool& outEstablished) const;
	void placeArrivals(bool bFinishing, std::vector<int64_t>& outPositions);
	// The count of waiting arrivals that decide the pause before the first: up to the next pause, the lookahead or
	// the last arrival. False when more arrivals must come first.
	bool findDecidingCount(double periodUs, bool bComplete, size_t& outCount) const;
	void placeFirstUnplaced(int64_t position, std::vector<int64_t>& outPositions);

	struct PlacedArrival
	{
		// Relative to the first arrival
		int64_t timeUs= 0;
		int64_t position= 0;
	};

	double m_nominalPeriodUs= 0.0;
	bool m_bFindPauses= false;
	int64_t m_arrivalCount= 0;
	int64_t m_firstArrivalUs= 0;
	// Relative to the first arrival
	int64_t m_lastArrivalUs= 0;
	// The first k_timelinePeriodGaps gaps between arrivals
	std::vector<int64_t> m_periodGapsUs;
	// The arrivals waiting for their place, relative to the first arrival
	std::deque<int64_t> m_unplacedUs;
	// The last k_pauseLookaheadArrivals arrivals placed
	std::deque<PlacedArrival> m_recentPlaced;
	int64_t m_lastPosition= -1;
	// The rounding remainder of the last pause, in periods
	double m_carryPeriods= 0.0;
	int64_t m_skippedPositionCount= 0;
	TakeArrivalFit m_fit;
};

// One frame the encoder wrote into the movie
struct TakeWrittenFrame
{
	// The packet's steady clock time. A held frame keeps the time of the frame it holds.
	int64_t captureTimestampUs= 0;
	// Its constant-rate presentation time, the time_us of its pose record
	int64_t timeUs= 0;
	// Its steady time on the take's fitted arrival line at its own position, free of the
	// frame's own arrival jitter. Frame 0's is plate zero. In a take too short to measure
	// every later frame keeps its capture timestamp, raised where needed to a microsecond
	// past the frame before, so the times stay strictly increasing, and the held frames of
	// a pause are spread evenly from the frame they hold to the arrival of the frame after
	// them.
	int64_t fittedTimestampUs= 0;
	// The frame writes the packet of the frame before it again, for a position a pause or a dropped frame skipped
	bool bHeld= false;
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
	// Every movie frame, the held ones included
	int64_t framesWritten= 0;
	// The movie frames that write the frame before them again
	int64_t framesHeld= 0;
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
// A job that stamps its measured rate places every frame pushed, a dropped one included, on a TakeFrameTimeline.
// pushFrame decides at once whether the queue takes a frame, and a frame taken waits outside the queue until the
// timeline places it, so it does not count against the limit. The frames a pause held back enter the queue together,
// and the limit stretches by that batch until the queue drains under its usual limit, so they make no later frame
// drop. Before writing a frame the encoder thread writes the frame before it again for each position skipped, into
// every movie and record alike.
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
	// False when the queue is full and the frame was dropped, or nothing runs. A frame taken is written.
	bool pushFrame(TakeFramePacket&& packet);
	// Places every frame still waiting for its place, then the encoder drains its queue and closes the files.
	// Settles the arrival fit.
	void requestFinish();
	// Between start() and takeResult()
	bool isRunning() const { return m_thread.joinable(); }
	// The thread has closed its files and the result is ready
	bool isDone() const { return m_bDone; }
	// Joins the thread, requesting the finish first when it was not, and hands
	// back the run's result
	TakeEncoderResult takeResult();

	// The movie frames written so far, the held ones included
	int64_t getFramesWritten() const { return m_framesWritten; }
	// The frames the queue refused
	int64_t getFramesDropped() const { return m_framesDropped; }
	// The line of the frames placed so far, and the position of the last one the queue took,
	// -1 before one is placed. Owner thread.
	TakeArrivalFit getArrivalFit();
	int64_t getLastTakenPosition();
	// The frames pushed, dropped ones included, that wait for the timeline to place them. Owner thread.
	int64_t getArrivalsAwaitingPlace();
	// Plate zero once the arrival fit has settled, which its window or requestFinish()
	// does. False until then. Owner thread.
	bool getSettledPlateZeroUs(int64_t& outPlateZeroUs);
	// True while pushFrame holds the deeper queue of the opening
	bool isOpening();

private:
	// A frame pushed that waits for the timeline to place it
	struct AwaitingFrame
	{
		// The queue took it, and it carries its packet
		bool bTaken= false;
		TakeFramePacket packet;
	};

	void threadMain(std::shared_ptr<TakeEncoderJob> job);
	// The queue's usual limit, and that limit with the stretch of the last batch the timeline placed. Queue mutex held.
	size_t getUsualQueueLimit() const;
	size_t getQueueLimit() const;
	// Hands the placed frames at the front of m_awaitingPlace their positions and queues those taken. True when one
	// was queued. Queue mutex held.
	bool queuePlacedFrames(const std::vector<int64_t>& positions);

	std::thread m_thread;
	std::mutex m_queueMutex;
	std::condition_variable m_queueCondVar;
	std::deque<TakeFramePacket> m_queue;
	size_t m_maxQueuedFrames= 0;
	size_t m_maxQueuedFramesWhileOpening= 0;
	// Until the first frame is written and the queue has drained under m_maxQueuedFrames, or
	// m_maxQueuedFramesWhileOpening frames are written
	bool m_bOpening= false;
	// The largest batch of frames a pause held back that entered the queue together, until the queue has drained under
	// its usual limit
	size_t m_queueStretch= 0;
	bool m_bFinishRequested= false;
	std::atomic<bool> m_bDone{false};
	std::atomic<int64_t> m_framesWritten{0};
	int64_t m_framesDropped= 0;
	// Guarded by m_queueMutex, since the encoder thread copies its fit at the finish
	TakeFrameTimeline m_timeline;
	// In arrival order, the first waiting for the timeline's next position
	std::deque<AwaitingFrame> m_awaitingPlace;
	std::vector<int64_t> m_placedPositions;
	int64_t m_lastTakenPosition= -1;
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
