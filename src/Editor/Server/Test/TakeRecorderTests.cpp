#include "TakeRecorderTests.h"
#include "unit_test.h"

#include "AudioCapture.h"
#include "AudioIndex.h"
#include "AudioStemAnchor.h"
#include "MikanVariantTypes.h"
#include "PathUtils.h"
#include "TakeAudioStems.h"
#include "TakeRecorderOutputComponent.h"

#include <configuru.hpp>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace
{
constexpr uint32_t k_testRate= 48000;
constexpr uint64_t k_testBufferFrames= 960;
constexpr int64_t k_testBufferUs= 20000;
constexpr int64_t k_testCaptureStartUs= 10000000;
// Five buffers into the capture, so the samples before it are cut
constexpr int64_t k_testPlateZeroUs= k_testCaptureStartUs + 5 * k_testBufferUs;
// One second of plate
constexpr int64_t k_testPlateEndUs= k_testPlateZeroUs + 1000000;

// A throwaway project folder, removed on destruction
struct TakeRecorderFixtureDir
{
	std::filesystem::path root;

	TakeRecorderFixtureDir()
	{
		root= std::filesystem::temp_directory_path() / "mikan_take_recorder_tests";
		std::filesystem::remove_all(root);
		std::filesystem::create_directories(root);
	}

	~TakeRecorderFixtureDir()
	{
		std::error_code ec;
		std::filesystem::remove_all(root, ec);
	}
};

// Points the project directory somewhere for one test and puts it back after
struct ScopedTakeRecorderProjectDirectory
{
	std::filesystem::path savedProjectDir;

	ScopedTakeRecorderProjectDirectory(const std::filesystem::path& projectDir)
		: savedProjectDir(PathUtils::getProjectDirectory())
	{
		PathUtils::setProjectDirectory(projectDir);
	}

	~ScopedTakeRecorderProjectDirectory() { PathUtils::setProjectDirectory(savedProjectDir); }
};

// Hands every buffer of 1.3 s of 16-bit mono silence to the listener as it starts, which
// the recorder's queue holds whole
class TakeRecorderTestStream : public IAudioCaptureStream
{
public:
	TakeRecorderTestStream()
	{
		m_format.sampleRate= k_testRate;
		m_format.channelCount= 1;
		m_format.sampleKind= eAudioSampleKind::Int16;
	}

	const AudioStreamFormat& getFormat() const override { return m_format; }
	const std::string& getDeviceName() const override { return m_deviceName; }

	bool start(IAudioCaptureListener* listener) override
	{
		const std::vector<int16_t> samples(k_testBufferFrames, 0);
		for (int bufferIndex= 0; bufferIndex < 65; ++bufferIndex)
		{
			AudioCaptureBuffer buffer;
			buffer.frames= samples.data();
			buffer.frameCount= k_testBufferFrames;
			buffer.firstSampleTimeUs= k_testCaptureStartUs + bufferIndex * k_testBufferUs;
			listener->onAudioBuffer(buffer);
		}
		return true;
	}

	void stop() override {}
	bool isDeviceLost() const override { return false; }

private:
	AudioStreamFormat m_format;
	std::string m_deviceName= "Take Recorder Test Microphone";
};

// Opens the test stream for an input and fails a loopback, as a missing device would
std::unique_ptr<IAudioCaptureStream> openTakeRecorderTestStream(const AudioCaptureRequest& request,
																std::string& outError)
{
	if (request.kind != eAudioStemKind::Input)
	{
		outError= "no such device";
		return nullptr;
	}
	return std::make_unique<TakeRecorderTestStream>();
}

// The listener of a stream that delivers only when a test says so
struct TakeRecorderGatedStreamState
{
	std::atomic<IAudioCaptureListener*> listener= nullptr;
};

// A device that has started but delivers nothing until the test hands it a buffer, as a
// device does for the first tens of milliseconds after it starts
class TakeRecorderGatedStream : public IAudioCaptureStream
{
public:
	TakeRecorderGatedStream(std::shared_ptr<TakeRecorderGatedStreamState> state)
		: m_state(std::move(state))
	{
		m_format.sampleRate= k_testRate;
		m_format.channelCount= 1;
		m_format.sampleKind= eAudioSampleKind::Int16;
	}

	const AudioStreamFormat& getFormat() const override { return m_format; }
	const std::string& getDeviceName() const override { return m_deviceName; }

	bool start(IAudioCaptureListener* listener) override
	{
		m_state->listener= listener;
		return true;
	}

	void stop() override { m_state->listener= nullptr; }
	bool isDeviceLost() const override { return false; }

private:
	std::shared_ptr<TakeRecorderGatedStreamState> m_state;
	AudioStreamFormat m_format;
	std::string m_deviceName= "Take Recorder Gated Microphone";
};

int64_t getTestSteadyClockUs()
{
	return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch())
		.count();
}

// Hands the started gated stream's listener one buffer of silence whose first sample
// was taken at firstSampleTimeUs
void deliverGatedBuffer(const TakeRecorderGatedStreamState& state, int64_t firstSampleTimeUs)
{
	IAudioCaptureListener* listener= state.listener;
	if (listener == nullptr)
		return;

	const std::vector<int16_t> samples(k_testBufferFrames, 0);
	AudioCaptureBuffer buffer;
	buffer.frames= samples.data();
	buffer.frameCount= k_testBufferFrames;
	buffer.firstSampleTimeUs= firstSampleTimeUs;
	listener->onAudioBuffer(buffer);
}

TakeAudioStems::StreamOpener makeGatedStreamOpener(std::shared_ptr<TakeRecorderGatedStreamState> state)
{
	return [state](const AudioCaptureRequest& request, std::string& outError) -> std::unique_ptr<IAudioCaptureStream>
	{
		if (request.kind != eAudioStemKind::Input)
		{
			outError= "no such device";
			return nullptr;
		}
		return std::make_unique<TakeRecorderGatedStream>(state);
	};
}

TakeAudioSource makeTakeAudioSource(const std::string& deviceId, eAudioStemKind kind, const std::string& label)
{
	TakeAudioSource source;
	source.deviceId= deviceId;
	source.kind= kind;
	source.label= label;
	return source;
}

TakeRecorderOutputComponentPtr makeUnownedTakeRecorderWithSources(const std::vector<TakeAudioSource>& sources)
{
	auto component= std::make_shared<TakeRecorderOutputComponent>(MikanObjectWeakPtr());
	component->setDefinition(std::make_shared<TakeRecorderOutputDefinition>());
	component->setAudioStreamOpener(&openTakeRecorderTestStream);
	component->setAudioSources(sources);
	return component;
}

size_t countFilesUnder(const std::filesystem::path& directory)
{
	std::error_code ec;
	if (!std::filesystem::is_directory(directory, ec))
		return 0;

	size_t count= 0;
	for (auto it= std::filesystem::recursive_directory_iterator(directory, ec);
		 it != std::filesystem::recursive_directory_iterator(); ++it)
	{
		if (it->is_regular_file(ec))
			++count;
	}
	return count;
}
} // namespace

bool take_recorder_test_audio_sources_round_trip()
{
	UNIT_TEST_BEGIN("the audio source list sanitizes its labels and round trips as JSON text and in the project")

	TakeRecorderOutputDefinition definition;
	definition.setAudioSources({makeTakeAudioSource("", eAudioStemKind::Input, "Mic One"),
								makeTakeAudioSource("{0.0.0.00000000}.{abc}", eAudioStemKind::Loopback, "mic one"),
								makeTakeAudioSource("", eAudioStemKind::Input, "")});

	const std::vector<TakeAudioSource>& sources= definition.getAudioSources();
	success&= UNIT_TEST_CHECK(sources.size() == 3);
	if (sources.size() != 3)
	{
		UNIT_TEST_COMPLETE()
	}
	success&= UNIT_TEST_CHECK(sources[0].label == "Mic_One");
	// Labels that differ only in case name the same file
	success&= UNIT_TEST_CHECK(sources[1].label == "mic_one_2");
	success&= UNIT_TEST_CHECK(sources[1].kind == eAudioStemKind::Loopback);
	success&= UNIT_TEST_CHECK(sources[1].deviceId == "{0.0.0.00000000}.{abc}");
	success&= UNIT_TEST_CHECK(sources[2].label == "audio");

	// JSON text, as the automation channel exchanges it
	const std::string jsonText= definition.audioSourcesToJsonString();
	TakeRecorderOutputDefinition fromText;
	success&= UNIT_TEST_CHECK(fromText.audioSourcesFromJsonString(jsonText));
	success&= UNIT_TEST_CHECK(fromText.getAudioSources() == sources);

	// Text that is not an array leaves the list alone, and a row of no known kind is skipped
	success&= UNIT_TEST_CHECK(!fromText.audioSourcesFromJsonString("not json"));
	success&= UNIT_TEST_CHECK(!fromText.audioSourcesFromJsonString("{}"));
	success&= UNIT_TEST_CHECK(fromText.getAudioSources() == sources);
	success&= UNIT_TEST_CHECK(fromText.audioSourcesFromJsonString(
		R"([{"device_id":"","kind":"speaker","label":"x"},{"kind":"loopback","label":"desk audio"}])"));
	success&= UNIT_TEST_CHECK(fromText.getAudioSources().size() == 1);
	if (fromText.getAudioSources().size() == 1)
	{
		success&= UNIT_TEST_CHECK(fromText.getAudioSources()[0].kind == eAudioStemKind::Loopback);
		success&= UNIT_TEST_CHECK(fromText.getAudioSources()[0].deviceId.empty());
		success&= UNIT_TEST_CHECK(fromText.getAudioSources()[0].label == "desk_audio");
	}

	// The project file
	const configuru::Config pt= definition.writeToJSON();
	success&= UNIT_TEST_CHECK(pt[TakeRecorderOutputDefinition::k_audioSourcesPropertyId].is_array());
	TakeRecorderOutputDefinition fromProject;
	fromProject.readFromJSON(pt);
	success&= UNIT_TEST_CHECK(fromProject.getAudioSources() == sources);

	// A project written before the list existed reads as no sources
	configuru::Config oldPt= definition.writeToJSON();
	oldPt.erase(TakeRecorderOutputDefinition::k_audioSourcesPropertyId);
	fromProject.readFromJSON(oldPt);
	success&= UNIT_TEST_CHECK(fromProject.getAudioSources().empty());

	// The property, as the generic property command reads and writes it
	TakeRecorderOutputComponentPtr recorder= makeUnownedTakeRecorderWithSources({});
	MikanVariant value;
	value.setValue(jsonText);
	success&=
		UNIT_TEST_CHECK(recorder->setPropertyValue(TakeRecorderOutputDefinition::k_audioSourcesPropertyId, value));
	MikanVariant readBack;
	success&=
		UNIT_TEST_CHECK(recorder->getPropertyValue(TakeRecorderOutputDefinition::k_audioSourcesPropertyId, readBack));
	success&= UNIT_TEST_CHECK(std::string(readBack.getUtf8Value()) == jsonText);

	UNIT_TEST_COMPLETE()
}

bool take_recorder_test_audio_sources_fixed_while_armed()
{
	UNIT_TEST_BEGIN("the audio sources cannot change while a take is armed")

	// No project, so arming opens no stem
	ScopedTakeRecorderProjectDirectory projectDir((std::filesystem::path()));
	TakeRecorderOutputComponentPtr recorder=
		makeUnownedTakeRecorderWithSources({makeTakeAudioSource("", eAudioStemKind::Input, "mic")});

	success&= UNIT_TEST_CHECK(recorder->canEditAudioSources());
	success&= UNIT_TEST_CHECK(recorder->startRecording());
	success&= UNIT_TEST_CHECK(!recorder->canEditAudioSources());
	success&= UNIT_TEST_CHECK(!recorder->setAudioSources({}));

	MikanVariant value;
	value.setValue(std::string("[]"));
	success&=
		UNIT_TEST_CHECK(!recorder->setPropertyValue(TakeRecorderOutputDefinition::k_audioSourcesPropertyId, value));
	success&= UNIT_TEST_CHECK(recorder->getTakeRecorderOutputDefinition()->getAudioSources().size() == 1);

	success&= UNIT_TEST_CHECK(recorder->stopRecording());
	success&= UNIT_TEST_CHECK(recorder->canEditAudioSources());
	success&=
		UNIT_TEST_CHECK(recorder->setPropertyValue(TakeRecorderOutputDefinition::k_audioSourcesPropertyId, value));
	success&= UNIT_TEST_CHECK(recorder->getTakeRecorderOutputDefinition()->getAudioSources().empty());

	UNIT_TEST_COMPLETE()
}

bool take_recorder_test_arming_opens_stems_and_disarming_removes_them()
{
	UNIT_TEST_BEGIN("arming opens a stem per source, names a failed one, and disarming leaves no file")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	TakeRecorderOutputComponentPtr recorder=
		makeUnownedTakeRecorderWithSources({makeTakeAudioSource("", eAudioStemKind::Input, "mic"),
											makeTakeAudioSource("", eAudioStemKind::Loopback, "desk")});

	success&= UNIT_TEST_CHECK(recorder->startRecording());
	success&= UNIT_TEST_CHECK(recorder->getStatusText() == "armed, 1 audio stem, desk failed");
	// The open stem is being written in the hidden working directory
	success&= UNIT_TEST_CHECK(countFilesUnder(fixture.root / "captures") == 1);

	success&= UNIT_TEST_CHECK(recorder->stopRecording());
	success&= UNIT_TEST_CHECK(recorder->getState() == eTakeRecorderState::idle);
	success&= UNIT_TEST_CHECK(recorder->getStatusText() == "idle");
	success&= UNIT_TEST_CHECK(countFilesUnder(fixture.root / "captures") == 0);
	success&= UNIT_TEST_CHECK(std::filesystem::is_empty(fixture.root / "captures"));

	// The output closing disarms the same way
	success&= UNIT_TEST_CHECK(recorder->startRecording());
	recorder->closeOutput();
	success&= UNIT_TEST_CHECK(recorder->getState() == eTakeRecorderState::idle);
	success&= UNIT_TEST_CHECK(std::filesystem::is_empty(fixture.root / "captures"));

	UNIT_TEST_COMPLETE()
}

bool take_recorder_test_recording_waits_for_the_first_audio()
{
	UNIT_TEST_BEGIN("an armed recorder begins only with a frame that arrived after every stem's first sample")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	auto streamState= std::make_shared<TakeRecorderGatedStreamState>();
	TakeRecorderOutputComponentPtr recorder=
		makeUnownedTakeRecorderWithSources({makeTakeAudioSource("", eAudioStemKind::Input, "mic"),
											makeTakeAudioSource("", eAudioStemKind::Loopback, "desk")});
	recorder->setAudioStreamOpener(makeGatedStreamOpener(streamState));
	success&= UNIT_TEST_CHECK(recorder->startRecording());

	const int64_t firstSampleTimeUs= getTestSteadyClockUs();
	OutputFrame earlyFrame;
	earlyFrame.arrivalTimeUs= firstSampleTimeUs - 50000;
	OutputFrame frame;
	frame.arrivalTimeUs= firstSampleTimeUs;

	// No audio yet: the frame is not recorded and the recorder stays armed. The failed
	// loopback source holds nothing back.
	recorder->writeFrame(frame);
	success&= UNIT_TEST_CHECK(recorder->getState() == eTakeRecorderState::armed);
	success&= UNIT_TEST_CHECK(recorder->getLastError() == eTakeRecorderError::none);
	success&= UNIT_TEST_CHECK(recorder->getStatusText() == "armed, 1 audio stem, desk failed");

	// With audio, a frame that arrived before its first sample is still not recorded
	deliverGatedBuffer(*streamState, firstSampleTimeUs);
	recorder->writeFrame(earlyFrame);
	success&= UNIT_TEST_CHECK(recorder->getState() == eTakeRecorderState::armed);
	success&= UNIT_TEST_CHECK(recorder->getLastError() == eTakeRecorderError::none);

	// A frame that arrived with the first sample begins the recording, which this unowned
	// recorder refuses for want of a camera, so the attempt shows as that error
	recorder->writeFrame(frame);
	success&= UNIT_TEST_CHECK(recorder->getState() == eTakeRecorderState::idle);
	success&= UNIT_TEST_CHECK(recorder->getLastError() == eTakeRecorderError::noCamera);
	success&= UNIT_TEST_CHECK(std::filesystem::is_empty(fixture.root / "captures"));

	UNIT_TEST_COMPLETE()
}

bool take_recorder_test_recording_begins_when_the_audio_wait_times_out()
{
	UNIT_TEST_BEGIN("an armed recorder whose stem delivers nothing begins once the wait times out")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	auto streamState= std::make_shared<TakeRecorderGatedStreamState>();
	TakeRecorderOutputComponentPtr recorder=
		makeUnownedTakeRecorderWithSources({makeTakeAudioSource("", eAudioStemKind::Input, "mic")});
	recorder->setAudioStreamOpener(makeGatedStreamOpener(streamState));
	const auto armedTime= std::chrono::steady_clock::now();
	success&= UNIT_TEST_CHECK(recorder->startRecording());

	recorder->writeFrame(OutputFrame());
	const auto firstFrameTime= std::chrono::steady_clock::now();
	if (firstFrameTime - armedTime < std::chrono::microseconds(TakeRecorderOutputComponent::k_audioStartTimeoutUs))
	{
		success&= UNIT_TEST_CHECK(recorder->getState() == eTakeRecorderState::armed);
		success&= UNIT_TEST_CHECK(recorder->getStatusText() == "armed, 1 audio stem");
	}

	std::this_thread::sleep_for(std::chrono::microseconds(TakeRecorderOutputComponent::k_audioStartTimeoutUs + 50000));
	recorder->writeFrame(OutputFrame());
	success&= UNIT_TEST_CHECK(recorder->getState() == eTakeRecorderState::idle);
	success&= UNIT_TEST_CHECK(recorder->getLastError() == eTakeRecorderError::noCamera);
	success&= UNIT_TEST_CHECK(std::filesystem::is_empty(fixture.root / "captures"));

	UNIT_TEST_COMPLETE()
}

bool take_recorder_test_stems_finish_and_move_beside_the_capture()
{
	UNIT_TEST_BEGIN("finished stems move beside the capture with an index in plate time, and a cancel leaves nothing")

	TakeRecorderFixtureDir fixture;
	const std::filesystem::path workingDir= fixture.root / ".capture_take";
	std::filesystem::create_directories(workingDir);
	const std::filesystem::path capturePath= fixture.root / "take.trackcamera";

	TakeAudioStems stems;
	stems.setStreamOpener(&openTakeRecorderTestStream);
	stems.open({makeTakeAudioSource("", eAudioStemKind::Input, "mic"),
				makeTakeAudioSource("", eAudioStemKind::Loopback, "desk")},
			   workingDir / "movie");
	success&= UNIT_TEST_CHECK(stems.getOpenLabels() == std::vector<std::string>({"mic"}));
	success&= UNIT_TEST_CHECK(stems.getFailedLabels() == std::vector<std::string>({"desk"}));
	success&= UNIT_TEST_CHECK(std::filesystem::exists(workingDir / "movie.audio.mic.wav"));

	stems.setPlateZero(k_testPlateZeroUs);
	stems.requestFinish(k_testPlateEndUs);
	// Finishing waits out the margin past the end
	stems.update(k_testPlateEndUs + TakeAudioStems::k_finishMarginUs - 1);
	success&= UNIT_TEST_CHECK(!stems.isFinishDone());

	const TakeAudioStemsResult result= stems.takeFinishResult();
	success&= UNIT_TEST_CHECK(stems.isIdle());
	success&= UNIT_TEST_CHECK(result.stems.size() == 1);
	if (result.stems.size() != 1)
	{
		UNIT_TEST_COMPLETE()
	}
	success&= UNIT_TEST_CHECK(result.stems[0].result.bSuccess);
	success&= UNIT_TEST_CHECK(result.stems[0].result.frameCount == k_testRate);

	// The movie's frames run at half the steady clock's rate, so plate time is half the steady time
	const std::vector<AudioPlateRecord> plateRecords= {{k_testPlateZeroUs, 0}, {k_testPlateEndUs, 500000}};
	success&= UNIT_TEST_CHECK(TakeAudioStems::placeBesideCapture(result, plateRecords, capturePath, "session-a") == 1);

	const std::filesystem::path stemPath= AudioIndex::stemPathForCapture(capturePath, "mic");
	success&= UNIT_TEST_CHECK(std::filesystem::exists(stemPath));
	success&= UNIT_TEST_CHECK(!std::filesystem::exists(workingDir / "movie.audio.mic.wav"));

	AudioIndex index;
	success&= UNIT_TEST_CHECK(index.loadFromFile(AudioIndex::sidecarPathForCapture(capturePath)));
	success&= UNIT_TEST_CHECK(index.getSessionId() == "session-a");
	success&= UNIT_TEST_CHECK(index.getStems().size() == 1);
	if (index.getStems().size() != 1)
	{
		UNIT_TEST_COMPLETE()
	}

	const AudioStemRecord& record= index.getStems()[0];
	success&= UNIT_TEST_CHECK(record.label == "mic");
	success&= UNIT_TEST_CHECK(record.kind == eAudioStemKind::Input);
	success&= UNIT_TEST_CHECK(record.file == stemPath.filename().string());
	success&= UNIT_TEST_CHECK(record.deviceName == "Take Recorder Test Microphone");
	success&= UNIT_TEST_CHECK(record.sampleRate == k_testRate && record.channelCount == 1);
	success&= UNIT_TEST_CHECK(record.sampleKind == eAudioSampleKind::Int16);
	success&= UNIT_TEST_CHECK(record.frameCount == k_testRate);
	success&= UNIT_TEST_CHECK(!record.anchors.empty());
	if (!record.anchors.empty())
	{
		success&= UNIT_TEST_CHECK(record.anchors[0].frameIndex == 0 && record.anchors[0].timeUs == 0);
	}
	for (const AudioStemAnchor& anchor : record.anchors)
	{
		// Each anchor's steady time is its frame's, carried to plate time
		const int64_t steadyOffsetUs= anchor.frameIndex * 1000000 / k_testRate;
		success&= UNIT_TEST_CHECK(std::abs(anchor.timeUs - steadyOffsetUs / 2) <= 1);
	}

	// A stem not written whole is left out, and with nothing left no index is written
	TakeAudioStemsResult failedResult;
	TakeAudioStemsResult::FinishedStem failedStem;
	failedStem.source= makeTakeAudioSource("", eAudioStemKind::Input, "broken");
	failedStem.workingPath= workingDir / "movie.audio.broken.wav";
	failedResult.stems.push_back(failedStem);
	const std::filesystem::path otherCapture= fixture.root / "other.trackcamera";
	success&= UNIT_TEST_CHECK(TakeAudioStems::placeBesideCapture(failedResult, plateRecords, otherCapture, "b") == 0);
	success&= UNIT_TEST_CHECK(!std::filesystem::exists(AudioIndex::sidecarPathForCapture(otherCapture)));
	success&= UNIT_TEST_CHECK(!std::filesystem::exists(AudioIndex::stemPathForCapture(otherCapture, "broken")));

	// A cancel removes the stem it was writing
	stems.open({makeTakeAudioSource("", eAudioStemKind::Input, "mic")}, workingDir / "movie");
	success&= UNIT_TEST_CHECK(std::filesystem::exists(workingDir / "movie.audio.mic.wav"));
	stems.setPlateZero(k_testPlateZeroUs);
	stems.cancel();
	success&= UNIT_TEST_CHECK(stems.isIdle());
	success&= UNIT_TEST_CHECK(std::filesystem::is_empty(workingDir));

	UNIT_TEST_COMPLETE()
}

bool run_take_recorder_tests()
{
	UNIT_TEST_MODULE_BEGIN("take_recorder")
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_audio_sources_round_trip);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_audio_sources_fixed_while_armed);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_arming_opens_stems_and_disarming_removes_them);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_recording_waits_for_the_first_audio);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_recording_begins_when_the_audio_wait_times_out);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_stems_finish_and_move_beside_the_capture);
	UNIT_TEST_MODULE_END()
}
