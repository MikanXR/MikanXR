#pragma once

#include "AudioCapture.h"
#include "AudioIndex.h"
#include "AudioStemAnchor.h"
#include "AudioStemRecorder.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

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

// The stems a finish left in the working directory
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

// The stems of one take: an AudioStemRecorder per source, opened when the take is
// armed so samples are held before the plate starts. A source that fails to open is
// logged and left out, and the take goes on without it.
//
// Called from one owning thread. Finishing joins capture and writer threads and closes
// files, so it runs on a thread of its own, which the owner polls like the encoder.
class TakeAudioStems
{
public:
	// Opens a capture stream for a request: AudioCapture::openStream unless a test injects one
	using StreamOpener=
		std::function<std::unique_ptr<IAudioCaptureStream>(const AudioCaptureRequest& request, std::string& outError)>;

	// Steady clock time a stem keeps capturing past its end before it is finished, so the
	// samples up to the end have arrived from the device. Well inside the recorder's tail
	// hold, which is what lets the finish still cut the samples past the end.
	static constexpr int64_t k_finishMarginUs= 250000;

	TakeAudioStems();
	~TakeAudioStems();
	TakeAudioStems(const TakeAudioStems&)= delete;
	TakeAudioStems& operator=(const TakeAudioStems&)= delete;

	void setStreamOpener(StreamOpener opener) { m_streamOpener= std::move(opener); }

	// Starts a recorder per source writing <workingStemPath>.audio.<label>.wav. Cancels
	// any stems still held first.
	void open(const std::vector<TakeAudioSource>& sources, const std::filesystem::path& workingStemPath);
	// The steady clock time of the plate's first frame. Only the first call counts.
	void setPlateZero(int64_t steadyUs);
	bool hasPlateZero() const { return m_bHasPlateZero; }
	int64_t getPlateZero() const { return m_plateZeroUs; }

	// Records the stems' end. update() starts finishing them once the margin has passed.
	void requestFinish(int64_t endSteadyUs);
	// Starts finishing when it is due
	void update(int64_t nowSteadyUs);
	// No stem is held and no finish is pending or running
	bool isIdle() const;
	// The requested finish has completed. False while one is pending or running.
	bool isFinishDone() const;
	// Finishes now if that has not started, waits for it, and hands back the result
	TakeAudioStemsResult takeFinishResult();
	// Stops every recorder, or waits out a running finish, and removes the stems
	void cancel();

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
	// The open sources whose device went away, by label. Empty while finishing.
	std::vector<std::string> getLostLabels() const;

	// Moves each stem that finished whole from the working directory to its place beside
	// the capture, converts its anchors to plate time through the movie's frames, and
	// writes the audio index there. A stem that did not finish whole is left out with a
	// log line. No index is written when no stem is left. Returns the stems indexed.
	static int placeBesideCapture(const TakeAudioStemsResult& result, const std::vector<AudioPlateRecord>& plateRecords,
								  const std::filesystem::path& capturePath, const std::string& sessionId);

private:
	struct Stem
	{
		TakeAudioSource source;
		std::filesystem::path workingPath;
		std::unique_ptr<AudioStemRecorder> recorder;
	};

	void startFinishThread();
	void joinFinishThread();
	void removeStemFiles();

	StreamOpener m_streamOpener;
	std::vector<Stem> m_stems;
	std::vector<std::string> m_failedLabels;
	bool m_bHasPlateZero= false;
	int64_t m_plateZeroUs= 0;

	bool m_bFinishRequested= false;
	int64_t m_finishEndUs= 0;
	std::thread m_finishThread;
	std::atomic<bool> m_bFinishDone{false};
	TakeAudioStemsResult m_finishResult;
};
