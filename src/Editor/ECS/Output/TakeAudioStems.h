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
// shot's plate starts. A source that fails to open is logged and left out, and the
// recording goes on without it. Each shot is one segment of every stem.
//
// Called from one owning thread. Ending a segment waits for the device's samples up to
// its end and closes files, so it runs on a thread of its own, which the owner polls
// like the encoder.
class TakeAudioStems
{
public:
	// Opens a capture stream for a request: AudioCapture::openStream unless a test injects one
	using StreamOpener=
		std::function<std::unique_ptr<IAudioCaptureStream>(const AudioCaptureRequest& request, std::string& outError)>;
	static constexpr int k_invalidSegmentKey= -1;

	TakeAudioStems();
	~TakeAudioStems();
	TakeAudioStems(const TakeAudioStems&)= delete;
	TakeAudioStems& operator=(const TakeAudioStems&)= delete;

	void setStreamOpener(StreamOpener opener) { m_streamOpener= std::move(opener); }

	// Starts a recorder per source. Cancels any stems still held first.
	void open(const std::vector<TakeAudioSource>& sources);
	// Begins a segment of every open stem whose frame 0 is the sample at plateZeroUs on the
	// steady clock, each written to <stemFolder>/<label>.wav. k_invalidSegmentKey with no
	// stem open. A stem whose file cannot be created is logged and left out of the segment.
	int beginSegment(const std::filesystem::path& stemFolder, int64_t plateZeroUs);
	// Ends every stem of the segment at endSteadyUs, on a thread of its own
	void requestSegmentEnd(int segmentKey, int64_t endSteadyUs);
	// The segment's ending has completed, or no such segment is held
	bool isSegmentDone(int segmentKey) const;
	// Waits for the segment's ending, requesting it at its plate zero first when it was not
	// requested, and hands back its stems
	TakeAudioStemsResult takeSegmentResult(int segmentKey);
	// Stops every recorder once the segments have been taken. A segment still held is dropped with its files.
	void close();
	// close(), which removes the files of every segment still held
	void cancel();
	// No stem is open and no segment is held
	bool isIdle() const;

	// The sources whose recorders opened, by label
	std::vector<std::string> getOpenLabels() const;
	// The open sources whose device has delivered no buffer yet, by label
	std::vector<std::string> getLabelsAwaitingAudio() const;
	// The latest steady clock time any open stem's first sample was taken at, which
	// every stem has audio from. False while a stem has delivered nothing, and
	// AudioStemRecorder::k_noSampleTimeUs with no stem open.
	bool getLatestFirstSampleTime(int64_t& outSteadyUs) const;
	// The sources that failed to open, by label
	const std::vector<std::string>& getFailedLabels() const { return m_failedLabels; }
	// The open sources whose device went away, by label
	std::vector<std::string> getLostLabels() const;

	// What a meter reads of the open source with a label. A label that is not open holds
	// no source, takes a peak of 0, has no audio and no lost device.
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
	struct Stem
	{
		TakeAudioSource source;
		std::unique_ptr<AudioStemRecorder> recorder;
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

	StreamOpener m_streamOpener;
	std::vector<Stem> m_stems;
	std::vector<std::string> m_failedLabels;
	std::map<int, std::unique_ptr<Segment>> m_segments;
	int m_nextSegmentKey= 0;
};
