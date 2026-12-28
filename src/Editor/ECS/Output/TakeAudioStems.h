// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "AudioCapture.h"
#include "AudioStemAnchor.h"
#include "AudioStemKind.h"
#include "AudioStemRecorder.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

struct ShotAudioStem;

// A sound source a take recorder output records a stem of
struct TakeAudioSource
{
	// Empty names the default device of the kind
	std::string deviceId;
	eAudioStemKind kind= eAudioStemKind::Input;
	// File name safe and unique among the output's sources
	std::string label;

	bool operator==(const TakeAudioSource& other) const
	{
		return deviceId == other.deviceId && kind == other.kind && label == other.label;
	}
	bool operator!=(const TakeAudioSource& other) const { return !(*this == other); }
};

// Labels sanitized and made unique, in order
std::vector<TakeAudioSource> normalizeTakeAudioSources(const std::vector<TakeAudioSource>& sources);

// The stems one segment left in its folder
struct TakeAudioStemsResult
{
	struct FinishedStem
	{
		TakeAudioSource source;
		std::filesystem::path workingPath;
		AudioStemRecorderResult result;
	};

	std::vector<FinishedStem> stems;
};

// The stems of one recording: an AudioStemRecorder per source, opened when the recorder
// is armed and kept open for the whole recording, so samples are held before each
// shot's plate starts. A source that fails to open, or is still opening after the open
// timeout, is logged and left out, and the recording goes on without it. Each shot is
// one segment of every stem.
//
// Called from one owning thread. A driver can hold up an open for seconds, so each source
// opens on a thread of its own, which the owner collects from in update(). An open that is
// no longer wanted is abandoned rather than waited for: its thread closes whatever it
// opened once the open returns, and update() reaps the thread once it has ended. Only
// shutdown() and the destructor wait for every thread. Ending a segment waits for the
// device's samples up to its end and closes files, so it runs on a thread of its own too,
// which the owner polls like the encoder.
class TakeAudioStems
{
public:
	// Opens a capture stream for a request: AudioCapture::openStream unless a test injects one
	using StreamOpener=
		std::function<std::unique_ptr<IAudioCaptureStream>(const AudioCaptureRequest& request, std::string& outError)>;
	static constexpr int k_invalidSegmentKey= -1;
	// How long after open() a source may still be opening before it is left out
	static constexpr int64_t k_defaultOpenTimeoutUs= 5000000;

	TakeAudioStems();
	// shutdown()
	~TakeAudioStems();
	TakeAudioStems(const TakeAudioStems&)= delete;
	TakeAudioStems& operator=(const TakeAudioStems&)= delete;

	// Opens begun after the call use the opener, each with a copy of its own
	void setStreamOpener(StreamOpener opener) { m_streamOpener= std::move(opener); }
	// Lets a test shorten the open timeout. Applies to the opens under way too.
	void setOpenTimeoutUs(int64_t timeoutUs) { m_openTimeoutUs= timeoutUs; }

	// Starts opening a recorder per source, each on a thread of its own, and returns at once.
	// Cancels any stems still held first.
	void open(const std::vector<TakeAudioSource>& sources);
	// Collects the opens that have finished, leaves out the sources still opening past the
	// open timeout, and reaps the threads of abandoned opens that have ended. Called every
	// frame, whether or not anything records.
	void update();
	// Begins a segment of every open stem whose frame 0 is the sample at plateZeroUs on the
	// steady clock, each written to <stemFolder>/<label>.wav. k_invalidSegmentKey with no
	// stem open, or while a source is still opening, since a segment takes the stems as they
	// are when it begins. A stem whose file cannot be created is logged and left out of the
	// segment.
	int beginSegment(const std::filesystem::path& stemFolder, int64_t plateZeroUs);
	// Ends every stem of the segment at endSteadyUs, on a thread of its own
	void requestSegmentEnd(int segmentKey, int64_t endSteadyUs);
	// The segment's ending has completed, or no such segment is held
	bool isSegmentDone(int segmentKey) const;
	// Waits for the segment's ending, requesting it at its plate zero first when it was not
	// requested, and hands back its stems
	TakeAudioStemsResult takeSegmentResult(int segmentKey);
	// Stops every recorder once the segments have been taken. A segment still held is dropped
	// with its files. An open still under way is abandoned, not waited for.
	void close();
	// close(), which removes the files of every segment still held
	void cancel();
	// close(), then waits for every opening thread, the abandoned ones included
	void shutdown();
	// No stem is open or opening and no segment is held
	bool isIdle() const;

	// A source of the last open() is still opening
	bool isOpening() const;
	// The sources still opening, by label, in the order of the sources
	std::vector<std::string> getOpeningLabels() const;
	bool isSourceOpening(const std::string& label) const;
	// The opening threads not yet reaped, the abandoned ones included
	size_t getOpenThreadCount() const { return m_openThreads.size(); }

	// The sources whose recorders opened, by label, in the order of the sources
	std::vector<std::string> getOpenLabels() const;
	// The open sources whose device has delivered no buffer yet, by label
	std::vector<std::string> getLabelsAwaitingAudio() const;
	// The latest steady clock time any open stem's first sample was taken at, which
	// every stem has audio from. False while a source is opening or a stem has delivered
	// nothing, and AudioStemRecorder::k_noSampleTimeUs with no stem open.
	bool getLatestFirstSampleTime(int64_t& outSteadyUs) const;
	// The sources that failed to open or were left out still opening, by label, in the order of the sources
	std::vector<std::string> getFailedLabels() const;
	// The open sources whose device went away, by label
	std::vector<std::string> getLostLabels() const;

	// What a meter reads of the source with a label. A source still opening is held, so its
	// meter opens no device of its own, and it takes a peak of 0 with no audio and no lost
	// device. A label that is neither open nor opening holds no source, and reads the same.
	bool holdsSource(const std::string& label) const;
	// The largest linear peak the source's stream delivered since the last call
	float takePeak(const std::string& label);
	// The source's device has delivered a buffer
	bool hasAudioArrived(const std::string& label) const;
	bool isDeviceLost(const std::string& label) const;

	// Moves each stem of a segment that finished whole into <shotFolder>/audio/<label>.wav and
	// describes it with its anchors converted to plate time through the shot's movie frames.
	// A stem that did not finish whole is left out with a log line, and its file removed.
	// Logs through the thread safe macros, since a shot's members are written on a worker.
	static std::vector<ShotAudioStem> placeInShot(const TakeAudioStemsResult& result,
												  const std::vector<AudioPlateRecord>& plateRecords,
												  const std::filesystem::path& shotFolder);

private:
	// What an opening thread shares with the owner. The thread keeps it alive on its own once
	// the owner abandons the open.
	struct OpenState;

	// A source whose recorder is opening
	struct Opening
	{
		TakeAudioSource source;
		size_t sourceIndex= 0;
		std::shared_ptr<OpenState> state;
	};

	// An opening thread, kept until it has ended
	struct OpenThread
	{
		std::string label;
		std::shared_ptr<OpenState> state;
		std::thread thread;
	};

	struct Stem
	{
		TakeAudioSource source;
		size_t sourceIndex= 0;
		std::unique_ptr<AudioStemRecorder> recorder;
	};

	struct FailedSource
	{
		size_t sourceIndex= 0;
		std::string label;
	};

	// One stem's part of a segment
	struct SegmentStem
	{
		size_t stemIndex= 0;
		int recorderSegmentId= AudioStemRecorder::k_invalidSegmentId;
		std::filesystem::path workingPath;
	};

	struct Segment
	{
		int64_t plateZeroUs= 0;
		std::vector<SegmentStem> stems;
		bool bEndRequested= false;
		std::thread endThread;
		std::atomic<bool> bEnded{false};
		TakeAudioStemsResult result;
	};

	const Stem* findStem(const std::string& label) const;
	void startEndThread(Segment& segment, int64_t endSteadyUs);
	void joinEndThreads();
	// Moves each finished open to the stems or the failed sources
	void collectFinishedOpens();
	// Leaves out every source still opening, as failed when bAsFailed
	void abandonOpenings(bool bAsFailed);
	void addFailedSource(size_t sourceIndex, const std::string& label);
	// Joins the opening threads that have ended, or every one when bWait
	void reapOpenThreads(bool bWait);

	StreamOpener m_streamOpener;
	int64_t m_openTimeoutUs= k_defaultOpenTimeoutUs;
	// Steady clock time of the last open()
	int64_t m_openStartedUs= 0;
	std::vector<Opening> m_openings;
	std::vector<OpenThread> m_openThreads;
	// In the order of the sources, whatever order the opens finish in
	std::vector<Stem> m_stems;
	std::vector<FailedSource> m_failedSources;
	std::map<int, std::unique_ptr<Segment>> m_segments;
	int m_nextSegmentKey= 0;
};
