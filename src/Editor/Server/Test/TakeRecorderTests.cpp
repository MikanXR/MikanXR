#include "TakeRecorderTests.h"
#include "unit_test.h"

#include "AudioCapture.h"
#include "AudioStemAnchor.h"
#include "AvatarTrack.h"
#include "MikanCoreCAPI.h"
#include "MikanObject.h"
#include "MikanVariantTypes.h"
#include "MovieDecoder.h"
#include "PathUtils.h"
#include "RecordingRequestHandler.h"
#include "RGBPixelGridComponent.h"
#include "ShotAvatarJoiner.h"
#include "ShotExport.h"
#include "SurfaceShapeComponent.h"
#include "TakeAudioStems.h"
#include "TakeRecorderOutputComponent.h"
#include "TakeRecorderOutputSystem.h"
#include "TextureSourceComponent.h"

#include "opencv2/core.hpp"
#include "opencv2/imgcodecs.hpp"

#include "glm/ext/matrix_transform.hpp"
#include "glm/trigonometric.hpp"

#include <configuru.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <condition_variable>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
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
// The frames of a scripted shot arrive at 25 fps
constexpr int64_t k_testFramePeriodUs= 40000;
constexpr int k_testShotFrames= 15;
constexpr int k_testFrameWidth= 64;
constexpr int k_testFrameHeight= 48;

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

// The value of a scripted stream's sample n, counted from k_testCaptureStartUs
int16_t takeRecorderRampValue(uint64_t sampleIndex) { return static_cast<int16_t>((sampleIndex * 7) % 20000); }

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

// Hands the listener the scripted ramp's buffers firstBuffer up to endBuffer, buffer b taken at
// k_testCaptureStartUs + b buffer periods
void deliverGatedRamp(const TakeRecorderGatedStreamState& state, int firstBuffer, int endBuffer)
{
	IAudioCaptureListener* listener= state.listener;
	if (listener == nullptr)
		return;

	std::vector<int16_t> samples(k_testBufferFrames, 0);
	for (int bufferIndex= firstBuffer; bufferIndex < endBuffer; ++bufferIndex)
	{
		for (uint64_t frame= 0; frame < k_testBufferFrames; ++frame)
		{
			samples[frame]= takeRecorderRampValue(bufferIndex * k_testBufferFrames + frame);
		}

		AudioCaptureBuffer buffer;
		buffer.frames= samples.data();
		buffer.frameCount= k_testBufferFrames;
		buffer.firstSampleTimeUs= k_testCaptureStartUs + bufferIndex * k_testBufferUs;
		listener->onAudioBuffer(buffer);
	}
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
	component->setAudioStreamOpener(makeGatedStreamOpener(std::make_shared<TakeRecorderGatedStreamState>()));
	component->setAudioSources(sources);
	return component;
}

// Each compositor is its own scene, "Scene <id>" with id 10 times the compositor's, seen through camera 7 on a stage
// one meter along +X of the world
bool resolveTestShotSetup(const OutputFrame& frame, TakeShotSetup& outSetup, eTakeRecorderError& outError)
{
	outSetup= TakeShotSetup();
	outSetup.compositorId= frame.compositorId;
	outSetup.sceneId= frame.compositorId * 10;
	outSetup.sceneName= "Scene " + std::to_string(frame.compositorId);
	outSetup.cameraId= 7;
	outSetup.width= k_testFrameWidth;
	outSetup.height= k_testFrameHeight;
	outSetup.fx= 50.0;
	outSetup.fy= 50.0;
	outSetup.cx= 32.0;
	outSetup.cy= 24.0;
	outSetup.fps= 1000000.0 / k_testFramePeriodUs;
	outSetup.stageToWorld= glm::translate(glm::mat4(1.f), glm::vec3(1.f, 0.f, 0.f));
	return true;
}

// As resolveTestShotSetup, with a quad shape showing the texture source SRC_Browser and one showing SRC_Dark
constexpr int k_testSourceWidth= 96;
constexpr int k_testSourceHeight= 64;

bool resolveTestShotSetupWithSources(const OutputFrame& frame, TakeShotSetup& outSetup, eTakeRecorderError& outError)
{
	resolveTestShotSetup(frame, outSetup, outError);

	const char* sourceNames[2]= {"SRC_Browser", "SRC_Dark"};
	for (const char* sourceName : sourceNames)
	{
		TakeShotTextureSource textureSource;
		textureSource.name= sourceName;
		textureSource.width= k_testSourceWidth;
		textureSource.height= k_testSourceHeight;
		outSetup.textureSources.push_back(textureSource);

		ShotShape shape;
		shape.name= std::string("SHP_") + sourceName;
		shape.width= 0.4f;
		shape.height= 0.3f;
		shape.worldTransform= glm::translate(glm::mat4(1.f), glm::vec3(0.f, 1.f, -2.f));
		shape.materialName= "shapePT";
		shape.samplerName= "rgbaTexture";
		shape.textureName= sourceName;
		outSetup.shapes.push_back(shape);
	}
	return true;
}

// As resolveTestShotSetupWithSources, with SRC_Dark given no width, so its movie cannot be written
bool resolveTestShotSetupWithSizelessSource(const OutputFrame& frame, TakeShotSetup& outSetup,
											eTakeRecorderError& outError)
{
	resolveTestShotSetupWithSources(frame, outSetup, outError);
	outSetup.textureSources[1].width= 0;
	return true;
}

// SRC_Browser shows a mid grey picture on every frame, and SRC_Dark never has one
bool readTestSourcePixels(size_t sourceIndex, const std::string& sourceName, const OutputFrame& frame, cv::Mat& outBgr)
{
	if (sourceName != "SRC_Browser")
		return false;

	outBgr= cv::Mat(k_testSourceHeight, k_testSourceWidth, CV_8UC3, cv::Scalar(128, 128, 128));
	return true;
}

// The frames a movie decodes to, and the mean of their pixels
int64_t countTestMovieFrames(const std::filesystem::path& path, double& outMeanValue)
{
	MovieDecoder decoder;
	outMeanValue= 0.0;
	if (!decoder.open(path))
		return -1;

	cv::Mat frame;
	int64_t ptsUs= 0;
	int64_t frameCount= 0;
	double meanSum= 0.0;
	while (decoder.readNext(frame, ptsUs))
	{
		const cv::Scalar mean= cv::mean(frame);
		meanSum+= (mean[0] + mean[1] + mean[2]) / 3.0;
		++frameCount;
	}
	outMeanValue= frameCount > 0 ? meanSum / (double)frameCount : 0.0;
	return frameCount;
}

// Every frame through compositor 3 fails to read, so a shot through it takes nothing
bool readTestFramePixels(const OutputFrame& frame, cv::Mat& outBgr)
{
	if (frame.compositorId == 3)
		return false;

	outBgr= cv::Mat(k_testFrameHeight, k_testFrameWidth, CV_8UC3, cv::Scalar(frame.frameIndex % 255, 64, 128));
	return true;
}

// The recording events a system publishes, as "<method>" or "<method> <shot index>"
struct TakeRecorderEventLog
{
	std::vector<std::string> events;

	void onEvent(const std::string& eventJson)
	{
		const nlohmann::json event= nlohmann::json::parse(eventJson);
		std::string entry= event["method"].get<std::string>();
		if (event["params"].contains("shot_index"))
		{
			entry+= " " + std::to_string(event["params"]["shot_index"].get<int>());
		}
		events.push_back(entry);
	}
};

// A recorder that records scripted frames: its shots' setups come from resolveTestShotSetup, its pixels from
// readTestFramePixels, and its events go to the system
TakeRecorderOutputComponentPtr makeScriptedTakeRecorder(TakeRecorderOutputSystemPtr system,
														std::shared_ptr<TakeRecorderGatedStreamState> streamState,
														const std::vector<TakeAudioSource>& sources)
{
	auto component= std::make_shared<TakeRecorderOutputComponent>(MikanObjectWeakPtr());
	component->setDefinition(std::make_shared<TakeRecorderOutputDefinition>());
	component->setAudioStreamOpener(makeGatedStreamOpener(streamState));
	component->setAudioSources(sources);
	component->setShotSetupResolver(&resolveTestShotSetup);
	component->setFramePixelReader(&readTestFramePixels);
	component->setOwnerSystemOverride(system);
	return component;
}

OutputFrame makeTestFrame(MikanCompositorID compositorId, int64_t frameIndex, int64_t arrivalTimeUs)
{
	OutputFrame frame;
	frame.compositorId= compositorId;
	frame.frameRate= 1000000.f / k_testFramePeriodUs;
	frame.frameIndex= frameIndex;
	frame.arrivalTimeUs= arrivalTimeUs;
	frame.bHasAperturePose= true;
	frame.aperturePose_StageSpace=
		glm::translate(glm::mat4(1.f), glm::vec3(0.f, 0.f, static_cast<float>(frameIndex) * 0.01f));
	// A client whose own index runs at twice the frame index, so a frame map shows which picture each frame took
	frame.clientFrames.push_back({"tester", 2 * frameIndex});
	return frame;
}

// Writes a shot's frames, k_testShotFrames from firstArrivalUs a frame period apart. Each frame waits for the
// encoder to write the one before, so its queue never fills and drops one: the encoder opens its movie on the
// first frame, which takes longer than the queue holds frames for.
void writeTestShot(TakeRecorderOutputComponent& recorder, MikanCompositorID compositorId, int64_t firstFrameIndex,
				   int64_t firstArrivalUs)
{
	for (int index= 0; index < k_testShotFrames; ++index)
	{
		const int64_t framesBefore= recorder.getFramesWritten();
		recorder.writeFrame(
			makeTestFrame(compositorId, firstFrameIndex + index, firstArrivalUs + index * k_testFramePeriodUs));

		// A frame through the compositor whose pixels never read is not written
		if (compositorId == 3)
			continue;

		const auto deadline= std::chrono::steady_clock::now() + std::chrono::seconds(10);
		while (recorder.getFramesWritten() == framesBefore && std::chrono::steady_clock::now() < deadline)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
	}
}

// Updates the recorder until its recording is over
bool waitForTakeRecorderIdle(TakeRecorderOutputComponent& recorder)
{
	const auto deadline= std::chrono::steady_clock::now() + std::chrono::seconds(30);
	while (std::chrono::steady_clock::now() < deadline)
	{
		recorder.update(0.f);
		if (recorder.getState() == eTakeRecorderState::idle)
			return true;
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
	return false;
}

// Updates the recorder until every audio source of its arming has opened or failed
bool settleTakeRecorderAudio(TakeRecorderOutputComponent& recorder)
{
	const auto deadline= std::chrono::steady_clock::now() + std::chrono::seconds(10);
	while (recorder.isAudioOpening() && std::chrono::steady_clock::now() < deadline)
	{
		recorder.update(0.f);
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	recorder.update(0.f);
	return !recorder.isAudioOpening();
}

// Arms the recorder and waits for its audio sources to settle, as a recorder armed with sources that open at once
bool startTakeRecorderAndSettle(TakeRecorderOutputComponent& recorder)
{
	return recorder.startRecording() && settleTakeRecorderAudio(recorder);
}

configuru::Config parseTakeRecorderJsonFile(const std::filesystem::path& path)
{
	try
	{
		return configuru::parse_file(path.string(), configuru::JSON);
	}
	catch (std::exception&)
	{
		return configuru::Config();
	}
}

// The only folder in a directory, empty when it holds none or several
std::filesystem::path findOnlyFolder(const std::filesystem::path& directory)
{
	std::filesystem::path found;
	int count= 0;
	std::error_code ec;
	for (std::filesystem::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec))
	{
		if (it->is_directory(ec))
		{
			found= it->path();
			++count;
		}
	}
	return count == 1 ? found : std::filesystem::path();
}

// The samples of a mono s16 stem, empty when the file is not one
std::vector<int16_t> readTakeRecorderStemSamples(const std::filesystem::path& path)
{
	std::ifstream file(path, std::ios::binary);
	const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	// The writer's header holds a JUNK chunk it can turn into ds64, so the data chunk starts at byte 72
	const size_t k_dataChunkOffset= 72;
	const size_t k_samplesOffset= k_dataChunkOffset + 8;
	if (bytes.size() < k_samplesOffset || std::memcmp(bytes.data() + k_dataChunkOffset, "data", 4) != 0)
		return std::vector<int16_t>();

	uint32_t dataBytes= 0;
	std::memcpy(&dataBytes, bytes.data() + k_dataChunkOffset + 4, sizeof(dataBytes));
	if (k_samplesOffset + dataBytes > bytes.size())
		return std::vector<int16_t>();

	std::vector<int16_t> samples(dataBytes / 2);
	std::memcpy(samples.data(), bytes.data() + k_samplesOffset, samples.size() * 2);
	return samples;
}

bool isTakeRecorderRampFrom(const std::vector<int16_t>& samples, uint64_t firstSample)
{
	for (size_t index= 0; index < samples.size(); ++index)
	{
		if (samples[index] != takeRecorderRampValue(firstSample + index))
			return false;
	}
	return true;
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

bool take_recorder_test_output_folder()
{
	UNIT_TEST_BEGIN("the output folder defaults to the project's recordings, stores a project folder relative and "
					"another absolute, and round trips in the project")

	TakeRecorderFixtureDir fixture;
	const std::filesystem::path projectDir= fixture.root / "project";
	std::filesystem::create_directories(projectDir);
	ScopedTakeRecorderProjectDirectory scopedProject(projectDir);
	TakeRecorderOutputComponentPtr recorder= makeUnownedTakeRecorderWithSources({});
	TakeRecorderOutputDefinitionPtr definition= recorder->getTakeRecorderOutputDefinition();

	success&= UNIT_TEST_CHECK(definition->getOutputFolder().empty());
	success&= UNIT_TEST_CHECK(recorder->resolveOutputFolder() == (projectDir / "recordings").lexically_normal());

	// A folder in the project is stored relative to it
	success&= UNIT_TEST_CHECK(recorder->setOutputFolder((projectDir / "takes" / "day1").string()));
	success&= UNIT_TEST_CHECK(definition->getOutputFolder() == "takes/day1");
	success&= UNIT_TEST_CHECK(recorder->resolveOutputFolder() == (projectDir / "takes" / "day1").lexically_normal());

	// One outside it is stored whole
	const std::filesystem::path outsideFolder= fixture.root / "elsewhere";
	success&= UNIT_TEST_CHECK(recorder->setOutputFolder(outsideFolder.string()));
	success&= UNIT_TEST_CHECK(std::filesystem::path(definition->getOutputFolder()) == outsideFolder.lexically_normal());
	success&= UNIT_TEST_CHECK(recorder->resolveOutputFolder() == outsideFolder.lexically_normal());

	// The project file
	TakeRecorderOutputDefinition fromProject;
	fromProject.readFromJSON(definition->writeToJSON());
	success&= UNIT_TEST_CHECK(fromProject.getOutputFolder() == definition->getOutputFolder());

	// The property, as the generic property command reads and writes it
	MikanVariant value;
	value.setValue(std::string("takes/day2"));
	success&=
		UNIT_TEST_CHECK(recorder->setPropertyValue(TakeRecorderOutputDefinition::k_outputFolderPropertyId, value));
	MikanVariant readBack;
	success&=
		UNIT_TEST_CHECK(recorder->getPropertyValue(TakeRecorderOutputDefinition::k_outputFolderPropertyId, readBack));
	success&= UNIT_TEST_CHECK(std::string(readBack.getUtf8Value()) == "takes/day2");

	// Arming creates the folder, which is then fixed until the take is over
	success&= UNIT_TEST_CHECK(recorder->startRecording());
	success&= UNIT_TEST_CHECK(std::filesystem::is_directory(projectDir / "takes" / "day2"));
	success&= UNIT_TEST_CHECK(!recorder->setOutputFolder(std::string()));
	value.setValue(std::string("takes/day3"));
	success&=
		UNIT_TEST_CHECK(!recorder->setPropertyValue(TakeRecorderOutputDefinition::k_outputFolderPropertyId, value));
	success&= UNIT_TEST_CHECK(definition->getOutputFolder() == "takes/day2");
	success&= UNIT_TEST_CHECK(recorder->stopRecording());
	success&= UNIT_TEST_CHECK(recorder->setOutputFolder(std::string()));
	success&= UNIT_TEST_CHECK(definition->getOutputFolder().empty());

	// A folder that cannot be created refuses the arming
	std::ofstream(fixture.root / "a_file") << "x";
	success&= UNIT_TEST_CHECK(recorder->setOutputFolder((fixture.root / "a_file" / "takes").string()));
	success&= UNIT_TEST_CHECK(!recorder->startRecording());
	success&= UNIT_TEST_CHECK(recorder->getLastError() == eTakeRecorderError::outputFolderFailed);
	success&= UNIT_TEST_CHECK(recorder->getStatusText()
							  == TakeRecorderOutputComponent::getErrorText(eTakeRecorderError::outputFolderFailed));

	// With no project the default folder names nowhere
	{
		ScopedTakeRecorderProjectDirectory noProject((std::filesystem::path()));
		success&= UNIT_TEST_CHECK(recorder->setOutputFolder(std::string()));
		success&= UNIT_TEST_CHECK(recorder->resolveOutputFolder().empty());
		success&= UNIT_TEST_CHECK(!recorder->startRecording());
		success&= UNIT_TEST_CHECK(recorder->getLastError() == eTakeRecorderError::noProject);
	}

	UNIT_TEST_COMPLETE()
}

bool take_recorder_test_audio_sources_fixed_while_armed()
{
	UNIT_TEST_BEGIN("the audio sources cannot change while a take is armed")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	TakeRecorderOutputComponentPtr recorder=
		makeUnownedTakeRecorderWithSources({makeTakeAudioSource("", eAudioStemKind::Input, "mic")});

	success&= UNIT_TEST_CHECK(recorder->canEditRecordingSettings());
	success&= UNIT_TEST_CHECK(recorder->startRecording());
	success&= UNIT_TEST_CHECK(!recorder->canEditRecordingSettings());
	success&= UNIT_TEST_CHECK(!recorder->setAudioSources({}));

	MikanVariant value;
	value.setValue(std::string("[]"));
	success&=
		UNIT_TEST_CHECK(!recorder->setPropertyValue(TakeRecorderOutputDefinition::k_audioSourcesPropertyId, value));
	success&= UNIT_TEST_CHECK(recorder->getTakeRecorderOutputDefinition()->getAudioSources().size() == 1);

	success&= UNIT_TEST_CHECK(recorder->stopRecording());
	success&= UNIT_TEST_CHECK(recorder->canEditRecordingSettings());
	success&=
		UNIT_TEST_CHECK(recorder->setPropertyValue(TakeRecorderOutputDefinition::k_audioSourcesPropertyId, value));
	success&= UNIT_TEST_CHECK(recorder->getTakeRecorderOutputDefinition()->getAudioSources().empty());

	UNIT_TEST_COMPLETE()
}

bool take_recorder_test_arming_opens_stems_and_disarming_leaves_nothing()
{
	UNIT_TEST_BEGIN("arming opens a stem per source, names a failed one, and disarming leaves no recording")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	TakeRecorderOutputComponentPtr recorder=
		makeUnownedTakeRecorderWithSources({makeTakeAudioSource("", eAudioStemKind::Input, "mic"),
											makeTakeAudioSource("", eAudioStemKind::Loopback, "desk")});

	success&= UNIT_TEST_CHECK(startTakeRecorderAndSettle(*recorder));
	success&= UNIT_TEST_CHECK(recorder->getStatusText() == "armed, 1 audio stem, desk failed");

	success&= UNIT_TEST_CHECK(recorder->stopRecording());
	success&= UNIT_TEST_CHECK(recorder->getState() == eTakeRecorderState::idle);
	success&= UNIT_TEST_CHECK(recorder->getStatusText() == "idle");
	success&= UNIT_TEST_CHECK(std::filesystem::is_empty(fixture.root / "recordings"));

	// The output closing disarms the same way
	success&= UNIT_TEST_CHECK(recorder->startRecording());
	recorder->closeOutput();
	success&= UNIT_TEST_CHECK(recorder->getState() == eTakeRecorderState::idle);
	success&= UNIT_TEST_CHECK(std::filesystem::is_empty(fixture.root / "recordings"));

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
	success&= UNIT_TEST_CHECK(startTakeRecorderAndSettle(*recorder));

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
	success&= UNIT_TEST_CHECK(std::filesystem::is_empty(fixture.root / "recordings"));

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
	// The wait counts from the settling, which is no earlier than this
	const auto armedTime= std::chrono::steady_clock::now();
	success&= UNIT_TEST_CHECK(startTakeRecorderAndSettle(*recorder));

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
	success&= UNIT_TEST_CHECK(std::filesystem::is_empty(fixture.root / "recordings"));

	UNIT_TEST_COMPLETE()
}

bool take_recorder_test_two_compositors_make_two_shots()
{
	UNIT_TEST_BEGIN("frames through two compositors make two shot folders, listed in recording.json in order, with "
					"the recording's events in the order the clients hear them")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	auto system= std::make_shared<TakeRecorderOutputSystem>(ProjectManagerPtr());
	TakeRecorderEventLog eventLog;
	system->OnRecordingEventPublished+= MakeDelegate(&eventLog, &TakeRecorderEventLog::onEvent);
	TakeRecorderOutputComponentPtr recorder=
		makeScriptedTakeRecorder(system, std::make_shared<TakeRecorderGatedStreamState>(), {});

	success&= UNIT_TEST_CHECK(recorder->startRecording());
	const int64_t firstArrivalUs= getTestSteadyClockUs();
	writeTestShot(*recorder, 1, 100, firstArrivalUs);
	success&= UNIT_TEST_CHECK(recorder->getState() == eTakeRecorderState::recording);
	success&= UNIT_TEST_CHECK(recorder->getShotCount() == 1);
	writeTestShot(*recorder, 2, 200, firstArrivalUs + k_testShotFrames * k_testFramePeriodUs);
	success&= UNIT_TEST_CHECK(recorder->getShotCount() == 2);
	const std::string recordingStatus= recorder->getStatusText();
	success&= UNIT_TEST_CHECK(recordingStatus.rfind("recording ", 0) == 0
							  && recordingStatus.find(", shot 2") != std::string::npos);

	const std::string recordingId= recorder->getRecordingId();
	success&= UNIT_TEST_CHECK(recorder->stopRecording());
	success&= UNIT_TEST_CHECK(waitForTakeRecorderIdle(*recorder));
	success&= UNIT_TEST_CHECK(recorder->getLastError() == eTakeRecorderError::none);
	success&= UNIT_TEST_CHECK(recorder->getStatusText() == "idle");
	const int64_t framesTaken= 2 * k_testShotFrames - recorder->getFramesDropped();
	success&= UNIT_TEST_CHECK(recorder->getFramesWritten() == framesTaken);

	const std::vector<std::string> expectedEvents= {
		"MikanRecordingStartedEvent",       "MikanRecordingShotStartedEvent 0", "MikanRecordingShotStoppedEvent 0",
		"MikanRecordingShotStartedEvent 1", "MikanRecordingShotStoppedEvent 1", "MikanRecordingStoppedEvent"};
	success&= UNIT_TEST_CHECK(eventLog.events == expectedEvents);

	const std::filesystem::path recordingFolder= findOnlyFolder(fixture.root / "recordings");
	success&= UNIT_TEST_CHECK(!recordingFolder.empty());
	success&= UNIT_TEST_CHECK(recordingFolder.filename().string().rfind("take_", 0) == 0);
	success&= UNIT_TEST_CHECK(recorder->getLastRecordingPath() == PathUtils::makeStoredProjectPath(recordingFolder));
	MikanVariant lastPath;
	success&= UNIT_TEST_CHECK(
		recorder->getPropertyValue(TakeRecorderOutputComponent::k_lastRecordingPathPropertyId, lastPath));
	success&= UNIT_TEST_CHECK(std::string(lastPath.getUtf8Value()) == recorder->getLastRecordingPath());
	if (recordingFolder.empty())
	{
		UNIT_TEST_COMPLETE()
	}

	const configuru::Config recording= parseTakeRecorderJsonFile(recordingFolder / "recording.json");
	success&= UNIT_TEST_CHECK(recording.is_object() && recording["format"].as_string() == "mikan-recording");
	success&= UNIT_TEST_CHECK(recording["version"].as_integer<int>() == 1);
	success&= UNIT_TEST_CHECK(recording["recording_id"].as_string() == recordingId);
	success&= UNIT_TEST_CHECK(recording["shots"].is_array() && recording["shots"].array_size() == 2);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	int64_t framesInShots= 0;
	const char* expectedFolders[2]= {"shot_01_Scene_1", "shot_02_Scene_2"};
	for (int shotIndex= 0; shotIndex < 2; ++shotIndex)
	{
		const configuru::Config& entry= recording["shots"][shotIndex];
		success&= UNIT_TEST_CHECK(entry["folder"].as_string() == expectedFolders[shotIndex]);
		success&= UNIT_TEST_CHECK(entry["shot_index"].as_integer<int>() == shotIndex);
		success&= UNIT_TEST_CHECK(entry["scene"]["name"].as_string() == "Scene " + std::to_string(shotIndex + 1));
		success&= UNIT_TEST_CHECK(entry["scene"]["id"].as_integer<int>() == (shotIndex + 1) * 10);

		const std::filesystem::path shotFolder= recordingFolder / expectedFolders[shotIndex];
		const configuru::Config shot= parseTakeRecorderJsonFile(shotFolder / "shot.json");
		success&= UNIT_TEST_CHECK(shot.is_object() && shot["format"].as_string() == "mikan-shot");
		success&= UNIT_TEST_CHECK(shot["version"].as_integer<int>() == 2);
		success&= UNIT_TEST_CHECK(shot["recording"].as_string() == recordingId);
		success&= UNIT_TEST_CHECK(shot["shot_index"].as_integer<int>() == shotIndex);
		success&= UNIT_TEST_CHECK(shot["source"]["session_id"].as_string() == recordingId);
		success&=
			UNIT_TEST_CHECK(shot["frame_count"].as_integer<int64_t>() == entry["frame_count"].as_integer<int64_t>());
		success&= UNIT_TEST_CHECK(std::filesystem::exists(shotFolder / shot["plate"].as_string()));
		success&= UNIT_TEST_CHECK(std::filesystem::exists(shotFolder / "camera.json"));
		success&= UNIT_TEST_CHECK(std::filesystem::exists(shotFolder / "frames.json"));
		success&= UNIT_TEST_CHECK(!std::filesystem::exists(shotFolder / ".working"));
		// A camera at its default lens writes focus 1 meter and aperture 0
		success&= UNIT_TEST_CHECK(std::fabs(shot["lens"]["focus_distance"].as_double() - 1.0) < 1e-6);
		success&= UNIT_TEST_CHECK(shot["lens"]["aperture_diameter_mm"].as_double() == 0.0);
		// A scene with no spot lights writes no lights member
		success&= UNIT_TEST_CHECK(!shot.has_key("lights"));
		success&= UNIT_TEST_CHECK(!std::filesystem::exists(shotFolder / "lights.json"));

		// The frame map names the client frame each record's frame took
		const configuru::Config frames= parseTakeRecorderJsonFile(shotFolder / "frames.json");
		success&= UNIT_TEST_CHECK(frames.is_object() && frames["version"].as_integer<int>() == 2);
		if (success)
		{
			const configuru::Config& frameIndices= frames["frame_indices"];
			const configuru::Config& clientIndices= frames["client_frame_indices"]["tester"];
			success&=
				UNIT_TEST_CHECK(clientIndices.is_array() && clientIndices.array_size() == frameIndices.array_size());
			for (size_t recordIndex= 0; success && recordIndex < frameIndices.array_size(); ++recordIndex)
			{
				success&= UNIT_TEST_CHECK(clientIndices[recordIndex].as_integer<int64_t>()
										  == 2 * frameIndices[recordIndex].as_integer<int64_t>());
			}
		}
		framesInShots+= shot["frame_count"].as_integer<int64_t>();
	}
	success&= UNIT_TEST_CHECK(framesInShots == framesTaken);
	success&= UNIT_TEST_CHECK(std::filesystem::is_directory(recordingFolder / "shared"));

	system->OnRecordingEventPublished-= MakeDelegate(&eventLog, &TakeRecorderEventLog::onEvent);
	UNIT_TEST_COMPLETE()
}

bool take_recorder_test_zero_frame_shot_leaves_nothing()
{
	UNIT_TEST_BEGIN("a shot that takes no frame leaves no folder and no entry, and a recording of only such a shot "
					"leaves nothing")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	auto system= std::make_shared<TakeRecorderOutputSystem>(ProjectManagerPtr());
	TakeRecorderOutputComponentPtr recorder=
		makeScriptedTakeRecorder(system, std::make_shared<TakeRecorderGatedStreamState>(), {});

	// Compositor 3's frames never read, so its shot, the second, is empty
	success&= UNIT_TEST_CHECK(recorder->startRecording());
	const int64_t firstArrivalUs= getTestSteadyClockUs();
	writeTestShot(*recorder, 1, 100, firstArrivalUs);
	writeTestShot(*recorder, 3, 200, firstArrivalUs + k_testShotFrames * k_testFramePeriodUs);
	success&= UNIT_TEST_CHECK(recorder->stopRecording());
	success&= UNIT_TEST_CHECK(waitForTakeRecorderIdle(*recorder));
	success&= UNIT_TEST_CHECK(recorder->getLastError() == eTakeRecorderError::none);

	const std::filesystem::path recordingFolder= findOnlyFolder(fixture.root / "recordings");
	success&= UNIT_TEST_CHECK(!recordingFolder.empty());
	success&= UNIT_TEST_CHECK(std::filesystem::is_directory(recordingFolder / "shot_01_Scene_1"));
	success&= UNIT_TEST_CHECK(!std::filesystem::exists(recordingFolder / "shot_02_Scene_3"));
	const configuru::Config recording= parseTakeRecorderJsonFile(recordingFolder / "recording.json");
	success&= UNIT_TEST_CHECK(recording.is_object() && recording["shots"].array_size() == 1);

	// A recording of only an empty shot
	std::filesystem::remove_all(fixture.root / "recordings");
	success&= UNIT_TEST_CHECK(recorder->startRecording());
	writeTestShot(*recorder, 3, 300, getTestSteadyClockUs());
	success&= UNIT_TEST_CHECK(recorder->stopRecording());
	success&= UNIT_TEST_CHECK(waitForTakeRecorderIdle(*recorder));
	success&= UNIT_TEST_CHECK(recorder->getLastError() == eTakeRecorderError::noFrames);
	success&= UNIT_TEST_CHECK(recorder->getLastRecordingPath().empty());
	success&= UNIT_TEST_CHECK(std::filesystem::is_empty(fixture.root / "recordings"));

	UNIT_TEST_COMPLETE()
}

bool take_recorder_test_stems_per_shot()
{
	UNIT_TEST_BEGIN("each shot's stem starts at its plate zero and lasts as long as its plate, and the audio between "
					"two shots is in one stem or the other with no gap")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	auto system= std::make_shared<TakeRecorderOutputSystem>(ProjectManagerPtr());
	auto streamState= std::make_shared<TakeRecorderGatedStreamState>();
	TakeRecorderOutputComponentPtr recorder=
		makeScriptedTakeRecorder(system, streamState, {makeTakeAudioSource("", eAudioStemKind::Input, "mic")});

	success&= UNIT_TEST_CHECK(startTakeRecorderAndSettle(*recorder));
	// 1.5 s of the ramp, held before the first frame arrives
	deliverGatedRamp(*streamState, 0, 75);

	// The first shot's plate zero is 0.1 s into the ramp, and it ends one period after its last frame, at 0.7 s,
	// where the second begins
	const int64_t firstShotZeroUs= k_testCaptureStartUs + 100000;
	const int64_t secondShotZeroUs= firstShotZeroUs + k_testShotFrames * k_testFramePeriodUs;
	writeTestShot(*recorder, 1, 100, firstShotZeroUs);
	writeTestShot(*recorder, 2, 200, secondShotZeroUs);
	success&= UNIT_TEST_CHECK(recorder->getStatusText().find(", 1 audio stem") != std::string::npos);
	success&= UNIT_TEST_CHECK(recorder->stopRecording());
	success&= UNIT_TEST_CHECK(waitForTakeRecorderIdle(*recorder));
	success&= UNIT_TEST_CHECK(recorder->getLastError() == eTakeRecorderError::none);
	success&= UNIT_TEST_CHECK(recorder->getFramesDropped() == 0);

	const std::filesystem::path recordingFolder= findOnlyFolder(fixture.root / "recordings");
	success&= UNIT_TEST_CHECK(!recordingFolder.empty());
	if (recordingFolder.empty() || recorder->getFramesDropped() != 0)
	{
		UNIT_TEST_COMPLETE()
	}

	const uint64_t shotFrames= k_testShotFrames * k_testFramePeriodUs * k_testRate / 1000000;
	const uint64_t firstZeroSample= (firstShotZeroUs - k_testCaptureStartUs) * k_testRate / 1000000;
	const uint64_t secondZeroSample= (secondShotZeroUs - k_testCaptureStartUs) * k_testRate / 1000000;
	const std::filesystem::path stemPaths[2]= {recordingFolder / "shot_01_Scene_1" / "audio" / "mic.wav",
											   recordingFolder / "shot_02_Scene_2" / "audio" / "mic.wav"};
	const uint64_t zeroSamples[2]= {firstZeroSample, secondZeroSample};
	for (int shotIndex= 0; shotIndex < 2; ++shotIndex)
	{
		const std::vector<int16_t> samples= readTakeRecorderStemSamples(stemPaths[shotIndex]);
		success&= UNIT_TEST_CHECK(samples.size() == shotFrames);
		success&= UNIT_TEST_CHECK(isTakeRecorderRampFrom(samples, zeroSamples[shotIndex]));

		const configuru::Config shot=
			parseTakeRecorderJsonFile(stemPaths[shotIndex].parent_path().parent_path() / "shot.json");
		success&= UNIT_TEST_CHECK(shot.is_object() && shot["audio"]["stems"].array_size() == 1);
		if (shot.is_object() && shot["audio"]["stems"].array_size() == 1)
		{
			const configuru::Config& stem= shot["audio"]["stems"][0];
			success&=
				UNIT_TEST_CHECK(stem["label"].as_string() == "mic" && stem["file"].as_string() == "audio/mic.wav");
			success&= UNIT_TEST_CHECK(stem["frame_count"].as_integer<uint64_t>() == shotFrames);
			success&= UNIT_TEST_CHECK(stem["anchors"][0][0].as_integer<int64_t>() == 0
									  && stem["anchors"][0][1].as_integer<int64_t>() == 0);
		}
	}
	// The first stem ends where the second begins
	success&= UNIT_TEST_CHECK(firstZeroSample + shotFrames == secondZeroSample);

	UNIT_TEST_COMPLETE()
}

namespace
{
// Louder than any sample of the scripted ramp
constexpr int16_t k_testClickValue= 32000;

// The scripted ramp's sample at a steady time
int64_t steadyTimeToTestSample(int64_t steadyUs)
{
	return std::llround((double)(steadyUs - k_testCaptureStartUs) * (double)k_testRate / 1.0e6);
}

// Hands the listener the scripted ramp's buffers firstBuffer up to endBuffer as deliverGatedRamp does, with a click in
// place of each sample clickSamples names
void deliverGatedRampWithClicks(const TakeRecorderGatedStreamState& state, int firstBuffer, int endBuffer,
								const std::vector<int64_t>& clickSamples)
{
	IAudioCaptureListener* listener= state.listener;
	if (listener == nullptr)
		return;

	std::vector<int16_t> samples(k_testBufferFrames, 0);
	for (int bufferIndex= firstBuffer; bufferIndex < endBuffer; ++bufferIndex)
	{
		const int64_t firstSample= (int64_t)bufferIndex * (int64_t)k_testBufferFrames;
		for (uint64_t frame= 0; frame < k_testBufferFrames; ++frame)
		{
			samples[frame]= takeRecorderRampValue(firstSample + frame);
		}
		for (const int64_t clickSample : clickSamples)
		{
			if (clickSample >= firstSample && clickSample < firstSample + (int64_t)k_testBufferFrames)
			{
				samples[clickSample - firstSample]= k_testClickValue;
			}
		}

		AudioCaptureBuffer buffer;
		buffer.frames= samples.data();
		buffer.frameCount= k_testBufferFrames;
		buffer.firstSampleTimeUs= k_testCaptureStartUs + bufferIndex * k_testBufferUs;
		listener->onAudioBuffer(buffer);
	}
}

// Whether the frames after a pause wait for the shot's timeline to place them, outside the encoder's queue
bool hasTestFramesAwaitingPlace(const TakeRecorderOutputComponent& recorder)
{
	const std::shared_ptr<TakeShotWriter> shot= recorder.getCurrentShotWriter().lock();
	return shot && shot->getArrivalsAwaitingPlace() > 0;
}

// Writes a frame through compositorId at each arrival, frame indices counting from firstFrameIndex, calling
// beforeFrame with each arrival first. Each frame waits for the encoder to write the one before, as in writeTestShot,
// unless it waits outside the queue for its place.
void writeTestFramesAt(TakeRecorderOutputComponent& recorder, MikanCompositorID compositorId, int64_t firstFrameIndex,
					   const std::vector<int64_t>& arrivalsUs, const std::function<void(int64_t)>& beforeFrame)
{
	for (size_t index= 0; index < arrivalsUs.size(); ++index)
	{
		if (beforeFrame)
		{
			beforeFrame(arrivalsUs[index]);
		}

		const int64_t framesBefore= recorder.getFramesWritten();
		recorder.writeFrame(makeTestFrame(compositorId, firstFrameIndex + (int64_t)index, arrivalsUs[index]));
		const auto deadline= std::chrono::steady_clock::now() + std::chrono::seconds(10);
		while (recorder.getFramesWritten() == framesBefore && !hasTestFramesAwaitingPlace(recorder)
			   && std::chrono::steady_clock::now() < deadline)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
	}
}

// The plate time of a stem frame through the stem's anchors, interpolated between the two around it, or carried on
// from the nearest two past either end
double convertTestStemFrameToPlateUs(const configuru::Config& anchors, int64_t frameIndex)
{
	const size_t anchorCount= anchors.array_size();
	if (anchorCount == 0)
		return 0.0;
	if (anchorCount == 1)
		return (double)anchors[0][1].as_integer<int64_t>()
			   + (double)(frameIndex - anchors[0][0].as_integer<int64_t>()) * 1.0e6 / (double)k_testRate;

	size_t after= 1;
	while (after + 1 < anchorCount && anchors[after][0].as_integer<int64_t>() < frameIndex)
	{
		++after;
	}
	const double frameBefore= (double)anchors[after - 1][0].as_integer<int64_t>();
	const double timeBefore= (double)anchors[after - 1][1].as_integer<int64_t>();
	const double frameAfter= (double)anchors[after][0].as_integer<int64_t>();
	const double timeAfter= (double)anchors[after][1].as_integer<int64_t>();
	return timeBefore + ((double)frameIndex - frameBefore) * (timeAfter - timeBefore) / (frameAfter - frameBefore);
}

// The stem sample holding the one click, -1 with none or several
int64_t findTestClick(const std::vector<int16_t>& samples)
{
	int64_t found= -1;
	for (size_t index= 0; index < samples.size(); ++index)
	{
		if (samples[index] != k_testClickValue)
			continue;
		if (found >= 0)
			return -1;
		found= (int64_t)index;
	}
	return found;
}

// The plate zero a shot's arrivals settle
int64_t settleTestPlateZero(const std::vector<int64_t>& arrivalsUs)
{
	TakeArrivalFit fit;
	for (size_t index= 0; index < arrivalsUs.size(); ++index)
	{
		fit.addArrival((int64_t)index, arrivalsUs[index]);
	}
	fit.settle();
	int64_t plateZeroUs= 0;
	fit.getPlateZeroUs(plateZeroUs);
	return plateZeroUs;
}

// The stem is the scripted ramp from the sample at a steady time, the device's sample on either side of it
bool isTakeRecorderRampFromTime(const std::vector<int16_t>& samples, int64_t steadyUs)
{
	const int64_t sample= (int64_t)std::floor((double)(steadyUs - k_testCaptureStartUs) * (double)k_testRate / 1.0e6);
	return !samples.empty()
		   && (isTakeRecorderRampFrom(samples, (uint64_t)sample)
			   || isTakeRecorderRampFrom(samples, (uint64_t)sample + 1));
}

bool hasZeroFirstAnchor(const configuru::Config& shot)
{
	if (!shot.is_object() || !shot.has_key("audio") || shot["audio"]["stems"].array_size() != 1)
		return false;
	const configuru::Config& anchors= shot["audio"]["stems"][0]["anchors"];
	return anchors.array_size() > 0 && anchors[0][0].as_integer<int64_t>() == 0
		   && anchors[0][1].as_integer<int64_t>() == 0;
}

bool placeTestAvatarTrack(const std::filesystem::path& shotFolder, const std::string& recordingId, int32_t shotIndex,
						  const std::string& clientName, int64_t firstFrameIndex, int frameCount= k_testShotFrames,
						  int64_t frameIndexStep= 1);
} // namespace

bool take_recorder_test_stem_follows_the_steady_run_after_a_stall()
{
	UNIT_TEST_BEGIN("a shot whose first frame arrived 500 ms before the rest, and the next shot after a scene switch "
					"whose first frame is followed by a stall, each hold their first frame through the stall, put a "
					"click at its arrival's plate frame through the stem's anchors, get a stem as long as the plate, "
					"and join an avatar pose to every held frame")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	auto system= std::make_shared<TakeRecorderOutputSystem>(ProjectManagerPtr());
	auto streamState= std::make_shared<TakeRecorderGatedStreamState>();
	TakeRecorderOutputComponentPtr recorder=
		makeScriptedTakeRecorder(system, streamState, {makeTakeAudioSource("", eAudioStemKind::Input, "mic")});

	// Two shots of 40 frames, enough to measure the rate, with a millisecond and a half of jitter
	const int shotFrames= 40;
	const int clickFrame= 20;
	auto jitterUs= [](int64_t index) -> int64_t { return ((index * 7919) % 3001) - 1500; };
	const int64_t firstRunUs= k_testCaptureStartUs + 600000;
	std::vector<int64_t> firstArrivals;
	for (int index= 0; index < shotFrames; ++index)
	{
		firstArrivals.push_back(index == 0 ? firstRunUs - 500000
										   : firstRunUs + index * k_testFramePeriodUs + jitterUs(index));
	}
	const int64_t secondFirstArrivalUs= firstRunUs + shotFrames * k_testFramePeriodUs + jitterUs(shotFrames);
	const int64_t secondRunUs= secondFirstArrivalUs + 500000 - k_testFramePeriodUs;
	std::vector<int64_t> secondArrivals;
	for (int index= 0; index < shotFrames; ++index)
	{
		secondArrivals.push_back(index == 0 ? secondFirstArrivalUs
											: secondRunUs + index * k_testFramePeriodUs + jitterUs(shotFrames + index));
	}
	const std::vector<int64_t> clickSamples= {steadyTimeToTestSample(firstRunUs + clickFrame * k_testFramePeriodUs),
											  steadyTimeToTestSample(secondRunUs + clickFrame * k_testFramePeriodUs)};

	// The audio arrives up to each frame's arrival before the frame does
	int nextBuffer= 0;
	auto deliverAudioUntil= [&](int64_t untilUs)
	{
		const int endBuffer= (int)((untilUs - k_testCaptureStartUs) / k_testBufferUs) + 1;
		if (endBuffer > nextBuffer)
		{
			deliverGatedRampWithClicks(*streamState, nextBuffer, endBuffer, clickSamples);
			nextBuffer= endBuffer;
		}
	};

	success&= UNIT_TEST_CHECK(startTakeRecorderAndSettle(*recorder));
	writeTestFramesAt(*recorder, 1, 100, firstArrivals, deliverAudioUntil);
	writeTestFramesAt(*recorder, 2, 200, secondArrivals, deliverAudioUntil);
	deliverAudioUntil(secondArrivals.back() + 300000);
	const std::string recordingId= recorder->getRecordingId();
	success&= UNIT_TEST_CHECK(recorder->stopRecording());
	success&= UNIT_TEST_CHECK(waitForTakeRecorderIdle(*recorder));
	success&= UNIT_TEST_CHECK(recorder->getLastError() == eTakeRecorderError::none);
	success&= UNIT_TEST_CHECK(recorder->getFramesDropped() == 0);

	const std::filesystem::path recordingFolder= findOnlyFolder(fixture.root / "recordings");
	success&= UNIT_TEST_CHECK(!recordingFolder.empty());
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	// The stall before each shot's second frame lasts 12.5 periods past the first shot's first frame and 11.5 past the
	// second's, so the timeline holds the first frame the whole periods either side of that
	const char* shotFolders[2]= {"shot_01_Scene_1", "shot_02_Scene_2"};
	const double stallPeriods[2]= {12.5, 11.5};
	for (int shotIndex= 0; shotIndex < 2; ++shotIndex)
	{
		const std::filesystem::path shotFolder= recordingFolder / shotFolders[shotIndex];
		const std::vector<int16_t> samples= readTakeRecorderStemSamples(shotFolder / "audio" / "mic.wav");
		const int64_t clickStemFrame= findTestClick(samples);
		const configuru::Config shot= parseTakeRecorderJsonFile(shotFolder / "shot.json");
		success&= UNIT_TEST_CHECK(clickStemFrame >= 0);
		success&= UNIT_TEST_CHECK(hasZeroFirstAnchor(shot));
		if (clickStemFrame < 0 || !hasZeroFirstAnchor(shot))
			continue;

		const int64_t frameCount= shot["frame_count"].as_integer<int64_t>();
		const int64_t heldFrames= frameCount - shotFrames;
		success&= UNIT_TEST_CHECK(std::abs((double)heldFrames - stallPeriods[shotIndex]) <= 0.5);

		// The click rode in with arrival clickFrame, which the held frames put that many frames later on the plate
		const double frameRate= shot["frame_rate"].as_double();
		const double clickPlateUs= convertTestStemFrameToPlateUs(shot["audio"]["stems"][0]["anchors"], clickStemFrame);
		const double framePlateUs= (double)(clickFrame + heldFrames) * 1.0e6 / frameRate;
		printf("      shot %d at %.6f fps, %lld frames held: the click lands %.3f ms from plate frame %lld\n",
			   shotIndex + 1, frameRate, (long long)heldFrames, (clickPlateUs - framePlateUs) / 1000.0,
			   (long long)(clickFrame + heldFrames));
		success&= UNIT_TEST_CHECK(std::abs(clickPlateUs - framePlateUs) < 3000.0);

		// The stem runs on through the held frames to the plate's end, within two samples. Its anchors place it on the
		// plate, since a plate left at the nominal rate lasts a little longer or shorter than the sound does.
		const double stemEndUs=
			convertTestStemFrameToPlateUs(shot["audio"]["stems"][0]["anchors"], (int64_t)samples.size());
		const double plateEndUs= (double)frameCount * 1.0e6 / frameRate;
		printf("      shot %d: the stem ends %.3f ms from the plate's end\n", shotIndex + 1,
			   (stemEndUs - plateEndUs) / 1000.0);
		success&= UNIT_TEST_CHECK(std::abs(stemEndUs - plateEndUs) <= 2.0e6 / (double)k_testRate);
	}

	// A client's avatar posed on every frame it published joins every frame of the first shot, the held ones too,
	// through the client frames the frame map keeps for it
	const std::filesystem::path firstShotFolder= recordingFolder / shotFolders[0];
	success&= UNIT_TEST_CHECK(placeTestAvatarTrack(firstShotFolder, recordingId, 0, "tester", 200, shotFrames, 2));
	system->notifyAvatarTrackPlaced(recordingId, 0);
	system->finishAvatarJoins();
	const configuru::Config firstShot= parseTakeRecorderJsonFile(firstShotFolder / ShotExport::k_shotFileName);
	const configuru::Config avatarTable= parseTakeRecorderJsonFile(firstShotFolder / ShotExport::k_avatarTableFileName);
	success&= UNIT_TEST_CHECK(avatarTable.is_object() && avatarTable["avatars"].array_size() == 1);
	if (success)
	{
		printf("      %lld avatar records joined to %lld plate frames\n",
			   (long long)avatarTable["avatars"][0]["record_count"].as_integer<int64_t>(),
			   (long long)firstShot["frame_count"].as_integer<int64_t>());
		success&= UNIT_TEST_CHECK(avatarTable["avatars"][0]["record_count"].as_integer<int64_t>()
								  == firstShot["frame_count"].as_integer<int64_t>());
	}

	UNIT_TEST_COMPLETE()
}

bool take_recorder_test_consecutive_stems_may_overlap()
{
	UNIT_TEST_BEGIN("a shot whose first arrivals put its plate zero a few milliseconds before the last shot's stem "
					"ends gets a whole stem from the samples the recorder holds, overlapping the last one")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	auto system= std::make_shared<TakeRecorderOutputSystem>(ProjectManagerPtr());
	auto streamState= std::make_shared<TakeRecorderGatedStreamState>();
	TakeRecorderOutputComponentPtr recorder=
		makeScriptedTakeRecorder(system, streamState, {makeTakeAudioSource("", eAudioStemKind::Input, "mic")});

	success&= UNIT_TEST_CHECK(startTakeRecorderAndSettle(*recorder));
	deliverGatedRamp(*streamState, 0, 75);

	// The first shot runs steady and ends one period past its last frame. The second's run starts 5 ms before that,
	// and its first frame arrives 6 ms late on it.
	const int64_t firstZeroUs= k_testCaptureStartUs + 100000;
	const int64_t firstEndUs= firstZeroUs + k_testShotFrames * k_testFramePeriodUs;
	const int64_t secondRunUs= firstEndUs - 5000;
	std::vector<int64_t> secondArrivals;
	for (int index= 0; index < k_testShotFrames; ++index)
	{
		secondArrivals.push_back(secondRunUs + index * k_testFramePeriodUs + (index == 0 ? 6000 : 0));
	}
	const int64_t secondZeroUs= settleTestPlateZero(secondArrivals);
	const int64_t secondEndUs= secondArrivals.back() + k_testFramePeriodUs;

	writeTestShot(*recorder, 1, 100, firstZeroUs);
	writeTestFramesAt(*recorder, 2, 200, secondArrivals, nullptr);
	success&= UNIT_TEST_CHECK(recorder->stopRecording());
	success&= UNIT_TEST_CHECK(waitForTakeRecorderIdle(*recorder));
	success&= UNIT_TEST_CHECK(recorder->getLastError() == eTakeRecorderError::none);
	success&= UNIT_TEST_CHECK(recorder->getFramesDropped() == 0);

	const std::filesystem::path recordingFolder= findOnlyFolder(fixture.root / "recordings");
	success&= UNIT_TEST_CHECK(!recordingFolder.empty());
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	const std::vector<int16_t> firstSamples=
		readTakeRecorderStemSamples(recordingFolder / "shot_01_Scene_1" / "audio" / "mic.wav");
	const std::vector<int16_t> secondSamples=
		readTakeRecorderStemSamples(recordingFolder / "shot_02_Scene_2" / "audio" / "mic.wav");
	printf("      the second stem begins %.3f ms before the first ends\n", (firstEndUs - secondZeroUs) / 1000.0);
	success&= UNIT_TEST_CHECK(secondZeroUs < firstEndUs - 1000);
	success&= UNIT_TEST_CHECK(firstSamples.size()
							  == (size_t)(steadyTimeToTestSample(firstEndUs) - steadyTimeToTestSample(firstZeroUs)));
	success&= UNIT_TEST_CHECK(isTakeRecorderRampFromTime(firstSamples, firstZeroUs));
	success&= UNIT_TEST_CHECK(std::abs((int64_t)secondSamples.size()
									   - (steadyTimeToTestSample(secondEndUs) - steadyTimeToTestSample(secondZeroUs)))
							  <= 1);
	success&= UNIT_TEST_CHECK(isTakeRecorderRampFromTime(secondSamples, secondZeroUs));
	success&= UNIT_TEST_CHECK(
		hasZeroFirstAnchor(parseTakeRecorderJsonFile(recordingFolder / "shot_01_Scene_1" / "shot.json")));
	success&= UNIT_TEST_CHECK(
		hasZeroFirstAnchor(parseTakeRecorderJsonFile(recordingFolder / "shot_02_Scene_2" / "shot.json")));

	UNIT_TEST_COMPLETE()
}

bool take_recorder_test_three_frame_shot_has_a_whole_stem()
{
	UNIT_TEST_BEGIN("a shot of three frames, too short to fill its window, settles its plate zero as it ends and gets "
					"a whole stem from there whose first anchor is [0, 0]")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	auto system= std::make_shared<TakeRecorderOutputSystem>(ProjectManagerPtr());
	auto streamState= std::make_shared<TakeRecorderGatedStreamState>();
	TakeRecorderOutputComponentPtr recorder=
		makeScriptedTakeRecorder(system, streamState, {makeTakeAudioSource("", eAudioStemKind::Input, "mic")});

	success&= UNIT_TEST_CHECK(startTakeRecorderAndSettle(*recorder));
	deliverGatedRamp(*streamState, 0, 50);

	// The first frame arrives 12 ms early, so plate zero is not its arrival. All three lie within half a period of
	// the median line, and plate zero is the intercept of their least-squares line: against the run they are at
	// -12000, 40800 and 79400, a slope of 45700 and an intercept of -9633.
	const int64_t runUs= k_testCaptureStartUs + 100000;
	const std::vector<int64_t> arrivals= {runUs - 12000, runUs + k_testFramePeriodUs + 800,
										  runUs + 2 * k_testFramePeriodUs - 600};
	const int64_t plateZeroUs= runUs - 9633;
	const int64_t endUs= arrivals.back() + k_testFramePeriodUs;
	writeTestFramesAt(*recorder, 1, 100, arrivals, nullptr);
	success&= UNIT_TEST_CHECK(recorder->stopRecording());
	success&= UNIT_TEST_CHECK(waitForTakeRecorderIdle(*recorder));
	success&= UNIT_TEST_CHECK(recorder->getLastError() == eTakeRecorderError::none);

	const std::filesystem::path recordingFolder= findOnlyFolder(fixture.root / "recordings");
	success&= UNIT_TEST_CHECK(!recordingFolder.empty());
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	const std::filesystem::path shotFolder= recordingFolder / "shot_01_Scene_1";
	const std::vector<int16_t> samples= readTakeRecorderStemSamples(shotFolder / "audio" / "mic.wav");
	const configuru::Config shot= parseTakeRecorderJsonFile(shotFolder / "shot.json");
	success&= UNIT_TEST_CHECK(shot.is_object() && shot["frame_count"].as_integer<int64_t>() == 3);
	success&= UNIT_TEST_CHECK(hasZeroFirstAnchor(shot));
	success&= UNIT_TEST_CHECK(isTakeRecorderRampFromTime(samples, plateZeroUs));
	success&= UNIT_TEST_CHECK(
		std::abs((int64_t)samples.size() - (steadyTimeToTestSample(endUs) - steadyTimeToTestSample(plateZeroUs))) <= 1);
	if (hasZeroFirstAnchor(shot))
	{
		success&=
			UNIT_TEST_CHECK(shot["audio"]["stems"][0]["frame_count"].as_integer<int64_t>() == (int64_t)samples.size());
	}
	// The recorder settles the same plate zero the fit does
	success&= UNIT_TEST_CHECK(settleTestPlateZero(arrivals) == plateZeroUs);

	UNIT_TEST_COMPLETE()
}

namespace
{
// Records shotCount scripted shots whose scenes show the two test texture sources, and hands back the recording
// folder, empty when the recording failed
std::filesystem::path recordShotsWithSources(
	const std::filesystem::path& projectDir, int shotCount,
	TakeRecorderOutputComponent::ShotSetupResolver resolver= &resolveTestShotSetupWithSources)
{
	auto system= std::make_shared<TakeRecorderOutputSystem>(ProjectManagerPtr());
	TakeRecorderOutputComponentPtr recorder=
		makeScriptedTakeRecorder(system, std::make_shared<TakeRecorderGatedStreamState>(), {});
	recorder->setShotSetupResolver(std::move(resolver));
	recorder->setSourcePixelReader(&readTestSourcePixels);

	if (!recorder->startRecording())
		return std::filesystem::path();

	const int64_t firstArrivalUs= getTestSteadyClockUs();
	for (int shotIndex= 0; shotIndex < shotCount; ++shotIndex)
	{
		writeTestShot(*recorder, shotIndex + 1, 100 * (shotIndex + 1),
					  firstArrivalUs + shotIndex * k_testShotFrames * k_testFramePeriodUs);
	}
	if (!recorder->stopRecording() || !waitForTakeRecorderIdle(*recorder)
		|| recorder->getLastError() != eTakeRecorderError::none)
		return std::filesystem::path();

	return findOnlyFolder(projectDir / "recordings");
}

// The shot's movie of a texture source sits in textures/ under the source's name with the plate's frame count, and
// shot.json lists it and the shape that shows it. The mean of its pixels is handed back.
bool checkTextureMovie(const std::filesystem::path& shotFolder, const std::string& sourceName, double& outMeanValue)
{
	bool success= true;
	const configuru::Config shot= parseTakeRecorderJsonFile(shotFolder / "shot.json");
	success&= UNIT_TEST_CHECK(shot.is_object() && shot["textures"].is_array() && shot["shapes"].is_array());
	if (!success)
		return false;

	const configuru::Config* texture= nullptr;
	for (const configuru::Config& entry : shot["textures"].as_array())
	{
		if (entry["name"].as_string() == sourceName)
			texture= &entry;
	}
	success&= UNIT_TEST_CHECK(texture != nullptr);
	if (texture == nullptr)
		return false;

	// The extension is whichever its movie writer chose
	const std::string expectedFile= (*texture)["file"].as_string();
	const std::filesystem::path expectedPath(expectedFile);
	const int64_t plateFrames= shot["frame_count"].as_integer<int64_t>();
	success&= UNIT_TEST_CHECK(expectedPath.parent_path() == "textures");
	success&= UNIT_TEST_CHECK(expectedPath.stem() == sourceName);
	success&= UNIT_TEST_CHECK(!expectedPath.extension().empty());
	success&= UNIT_TEST_CHECK(std::filesystem::is_regular_file(shotFolder / expectedPath));
	success&= UNIT_TEST_CHECK((*texture)["width"].as_integer<int>() == k_testSourceWidth);
	success&= UNIT_TEST_CHECK((*texture)["height"].as_integer<int>() == k_testSourceHeight);
	success&= UNIT_TEST_CHECK((*texture)["frame_count"].as_integer<int64_t>() == plateFrames);

	int64_t plateDecodedFrames= 0;
	double plateMean= 0.0;
	plateDecodedFrames= countTestMovieFrames(shotFolder / shot["plate"].as_string(), plateMean);
	const int64_t movieFrames= countTestMovieFrames(shotFolder / expectedFile, outMeanValue);
	success&= UNIT_TEST_CHECK(movieFrames == plateFrames);
	success&= UNIT_TEST_CHECK(movieFrames == plateDecodedFrames);

	bool bShapeFound= false;
	for (const configuru::Config& shape : shot["shapes"].as_array())
	{
		if (shape["name"].as_string() == "SHP_" + sourceName)
		{
			bShapeFound= true;
			success&= UNIT_TEST_CHECK(shape["kind"].as_string() == "quad");
			success&= UNIT_TEST_CHECK(shape["texture"].as_string() == sourceName);
			success&= UNIT_TEST_CHECK(shape["sampler"].as_string() == "rgbaTexture");
		}
	}
	success&= UNIT_TEST_CHECK(bShapeFound);
	return success;
}
} // namespace

bool take_recorder_test_texture_movie_per_shot()
{
	UNIT_TEST_BEGIN("a texture source the shapes show is recorded as a movie in each shot's textures folder, with the "
					"plate's frame count")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	const std::filesystem::path recordingFolder= recordShotsWithSources(fixture.root, 2);
	success&= UNIT_TEST_CHECK(!recordingFolder.empty());
	if (recordingFolder.empty())
	{
		UNIT_TEST_COMPLETE()
	}

	const char* shotFolders[2]= {"shot_01_Scene_1", "shot_02_Scene_2"};
	for (const char* shotFolder : shotFolders)
	{
		double meanValue= 0.0;
		success&= checkTextureMovie(recordingFolder / shotFolder, "SRC_Browser", meanValue);
		// The grey survives the encode
		success&= UNIT_TEST_CHECK(std::abs(meanValue - 128.0) < 12.0);
		success&= UNIT_TEST_CHECK(!std::filesystem::exists(recordingFolder / shotFolder / ".working"));
	}

	UNIT_TEST_COMPLETE()
}

bool take_recorder_test_texture_movie_without_pictures_is_black()
{
	UNIT_TEST_BEGIN("a texture source that never has a picture records a movie of black frames with the plate's "
					"frame count")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	const std::filesystem::path recordingFolder= recordShotsWithSources(fixture.root, 1);
	success&= UNIT_TEST_CHECK(!recordingFolder.empty());
	if (recordingFolder.empty())
	{
		UNIT_TEST_COMPLETE()
	}

	double meanValue= 255.0;
	success&= checkTextureMovie(recordingFolder / "shot_01_Scene_1", "SRC_Dark", meanValue);
	success&= UNIT_TEST_CHECK(meanValue < 8.0);

	UNIT_TEST_COMPLETE()
}

bool take_recorder_test_texture_movie_that_fails_costs_only_its_binding()
{
	UNIT_TEST_BEGIN("a texture movie that cannot be written leaves the shot whole, its shape without a binding and the "
					"other source's movie intact")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	const std::filesystem::path recordingFolder=
		recordShotsWithSources(fixture.root, 1, &resolveTestShotSetupWithSizelessSource);
	success&= UNIT_TEST_CHECK(!recordingFolder.empty());
	if (recordingFolder.empty())
	{
		UNIT_TEST_COMPLETE()
	}

	const std::filesystem::path shotFolder= recordingFolder / "shot_01_Scene_1";
	double meanValue= 0.0;
	success&= checkTextureMovie(shotFolder, "SRC_Browser", meanValue);
	success&= UNIT_TEST_CHECK(std::abs(meanValue - 128.0) < 12.0);

	const configuru::Config shot= parseTakeRecorderJsonFile(shotFolder / "shot.json");
	success&= UNIT_TEST_CHECK(shot.is_object() && shot["textures"].is_array() && shot["shapes"].is_array());
	if (success)
	{
		success&= UNIT_TEST_CHECK(shot["textures"].as_array().size() == 1);
		bool bDarkShapeFound= false;
		for (const configuru::Config& shape : shot["shapes"].as_array())
		{
			if (shape["name"].as_string() == "SHP_SRC_Dark")
			{
				bDarkShapeFound= true;
				success&= UNIT_TEST_CHECK(!shape.has_key("material"));
				success&= UNIT_TEST_CHECK(!shape.has_key("sampler"));
				success&= UNIT_TEST_CHECK(!shape.has_key("texture"));
			}
		}
		success&= UNIT_TEST_CHECK(bDarkShapeFound);
	}

	// Only the one movie is left in the folder
	int movieCount= 0;
	std::error_code ec;
	for (const auto& entry : std::filesystem::directory_iterator(shotFolder / "textures", ec))
	{
		if (entry.is_regular_file())
			++movieCount;
	}
	success&= UNIT_TEST_CHECK(movieCount == 1);
	success&= UNIT_TEST_CHECK(!std::filesystem::exists(shotFolder / ".working"));

	UNIT_TEST_COMPLETE()
}

namespace
{
// As resolveTestShotSetup, with two spot lights on the scene's stage and a lens focused at 2 meters plus a tenth per
// compositor, its aperture 4 mm
bool resolveTestShotSetupWithLights(const OutputFrame& frame, TakeShotSetup& outSetup, eTakeRecorderError& outError)
{
	resolveTestShotSetup(frame, outSetup, outError);
	outSetup.lens.focusDistance= 2.f + 0.1f * static_cast<float>(frame.compositorId);
	outSetup.lens.apertureDiameterMM= 4.f;

	ShotLight key;
	key.name= "LIGHT_Key";
	key.worldTransform= glm::translate(glm::mat4(1.f), glm::vec3(0.5f, 2.f, -1.f));
	key.coneAngleDegrees= 90.f;
	key.coneRangeMeters= 0.3f;
	key.maxWattage= 0.3f;
	key.lumensPerWatt= 83.f;
	outSetup.lights.push_back(key);

	ShotLight dark= key;
	dark.name= "LIGHT_Dark";
	outSetup.lights.push_back(dark);
	return true;
}

// The frame index on which the key light's preset changes, the seventh frame of the first shot
constexpr int64_t k_testLightChangeFrameIndex= 106;

// The key light is warm until the change and blue after it, and the dark light's bytes never read
bool readTestLightBytes(size_t lightIndex, const std::string& lightName, const OutputFrame& frame,
						std::array<uint8_t, 3>& outRgb)
{
	if (lightName != "LIGHT_Key")
		return false;

	outRgb= frame.frameIndex < k_testLightChangeFrameIndex ? std::array<uint8_t, 3>{255, 180, 120}
														   : std::array<uint8_t, 3>{0, 40, 255};
	return true;
}

// The keys of a light in a shot's lights.json, each [frame, red, green, blue]
std::vector<std::vector<int64_t>> readTestLightKeys(const configuru::Config& lights, const std::string& lightName)
{
	std::vector<std::vector<int64_t>> keys;
	if (!lights.is_object() || !lights["lights"].is_array())
		return keys;

	for (const configuru::Config& light : lights["lights"].as_array())
	{
		if (light["name"].as_string() != lightName)
			continue;

		for (const configuru::Config& key : light["keys"].as_array())
		{
			std::vector<int64_t> values;
			for (const configuru::Config& value : key.as_array())
			{
				values.push_back(value.as_integer<int64_t>());
			}
			keys.push_back(values);
		}
	}
	return keys;
}
} // namespace

bool take_recorder_test_light_keys_per_shot()
{
	UNIT_TEST_BEGIN("a spot light whose color changes mid-shot is keyed on the plate frame it changed on, and the "
					"next shot keys it again on its own frame 0")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	auto system= std::make_shared<TakeRecorderOutputSystem>(ProjectManagerPtr());
	TakeRecorderOutputComponentPtr recorder=
		makeScriptedTakeRecorder(system, std::make_shared<TakeRecorderGatedStreamState>(), {});
	recorder->setShotSetupResolver(&resolveTestShotSetupWithLights);
	recorder->setLightByteReader(&readTestLightBytes);

	success&= UNIT_TEST_CHECK(recorder->startRecording());
	const int64_t firstArrivalUs= getTestSteadyClockUs();
	writeTestShot(*recorder, 1, 100, firstArrivalUs);
	writeTestShot(*recorder, 2, 200, firstArrivalUs + k_testShotFrames * k_testFramePeriodUs);
	success&= UNIT_TEST_CHECK(recorder->stopRecording());
	success&= UNIT_TEST_CHECK(waitForTakeRecorderIdle(*recorder));
	success&= UNIT_TEST_CHECK(recorder->getLastError() == eTakeRecorderError::none);
	// Each frame waits for the one before, so none drops and plate frame N is frame index first + N
	success&= UNIT_TEST_CHECK(recorder->getFramesDropped() == 0);

	const std::filesystem::path recordingFolder= findOnlyFolder(fixture.root / "recordings");
	success&= UNIT_TEST_CHECK(!recordingFolder.empty());
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	const std::vector<std::vector<int64_t>> expectedKeys[2]= {
		{{0, 255, 180, 120}, {k_testLightChangeFrameIndex - 100, 0, 40, 255}},
		{{0, 0, 40, 255}},
	};
	const char* shotFolders[2]= {"shot_01_Scene_1", "shot_02_Scene_2"};
	for (int shotIndex= 0; shotIndex < 2; ++shotIndex)
	{
		const std::filesystem::path shotFolder= recordingFolder / shotFolders[shotIndex];
		const configuru::Config shot= parseTakeRecorderJsonFile(shotFolder / "shot.json");
		success&= UNIT_TEST_CHECK(shot.is_object() && shot["lights"].as_string() == "lights.json");
		// Each shot carries the lens its own setup read
		const double expectedFocus= 2.0 + 0.1 * (double)(shotIndex + 1);
		success&= UNIT_TEST_CHECK(std::fabs(shot["lens"]["focus_distance"].as_double() - expectedFocus) < 1e-6);
		success&= UNIT_TEST_CHECK(std::fabs(shot["lens"]["aperture_diameter_mm"].as_double() - 4.0) < 1e-6);

		const configuru::Config lights= parseTakeRecorderJsonFile(shotFolder / "lights.json");
		success&= UNIT_TEST_CHECK(lights.is_object() && lights["format"].as_string() == "mikan-shot-lights");
		if (!success)
			break;

		success&=
			UNIT_TEST_CHECK(lights["frame_count"].as_integer<int64_t>() == shot["frame_count"].as_integer<int64_t>());
		success&= UNIT_TEST_CHECK(lights["lights"].array_size() == 2);
		success&= UNIT_TEST_CHECK(readTestLightKeys(lights, "LIGHT_Key") == expectedKeys[shotIndex]);
		// A light whose bytes never read is keyed dark on frame 0 and nowhere else
		const std::vector<std::vector<int64_t>> darkKeys= {{0, 0, 0, 0}};
		success&= UNIT_TEST_CHECK(readTestLightKeys(lights, "LIGHT_Dark") == darkKeys);
	}

	UNIT_TEST_COMPLETE()
}

namespace
{
constexpr int k_testGridColumns= 4;
constexpr int k_testGridRows= 3;

// As resolveTestShotSetupWithLights, with a box shape showing SRC_Browser, a model shape, a model stencil culled along
// its local Z, a quad and a box stencil, and a 4 by 3 pixel grid wired from its lower right corner in a zig-zag
bool resolveTestShotSetupWithSceneContent(const OutputFrame& frame, TakeShotSetup& outSetup,
										  eTakeRecorderError& outError)
{
	resolveTestShotSetupWithLights(frame, outSetup, outError);

	// Any GLB serves as the model's and the stencil's bytes
	auto glbBytes= std::make_shared<std::vector<uint8_t>>();
	ShotExport::makeSurfaceMeshGlb("mesh", {glm::vec3(0.f), glm::vec3(1.f, 0.f, 0.f), glm::vec3(0.f, 1.f, 0.f)},
								   {glm::vec3(0.f, 0.f, 1.f), glm::vec3(0.f, 0.f, 1.f), glm::vec3(0.f, 0.f, 1.f)},
								   {glm::vec2(0.f, 1.f), glm::vec2(1.f, 1.f), glm::vec2(0.f, 0.f)}, {0, 1, 2},
								   *glbBytes);

	TakeShotTextureSource textureSource;
	textureSource.name= "SRC_Browser";
	textureSource.width= k_testSourceWidth;
	textureSource.height= k_testSourceHeight;
	outSetup.textureSources.push_back(textureSource);

	ShotShape box;
	box.name= "SHP_Box";
	box.kind= eShotShapeKind::box;
	box.boxSize= glm::vec3(0.2f, 0.3f, 0.4f);
	box.bCastsShadow= true;
	box.worldTransform= glm::translate(glm::mat4(1.f), glm::vec3(0.f, 1.f, -2.f));
	box.materialName= "shapePT";
	box.samplerName= "rgbaTexture";
	box.textureName= "SRC_Browser";
	outSetup.shapes.push_back(box);

	ShotShape model;
	model.name= "SHP_Model";
	model.kind= eShotShapeKind::model;
	model.glbBytes= glbBytes;
	model.worldTransform= glm::translate(glm::mat4(1.f), glm::vec3(1.f, 0.f, -2.f));
	outSetup.shapes.push_back(model);

	ShotMesh occluder;
	occluder.name= "STN_Occluder";
	occluder.glbBytes= glbBytes;
	occluder.cullMode= "zAxis";
	outSetup.meshes.push_back(occluder);

	ShotStencil window;
	window.name= "STN_Window";
	window.kind= eShotStencilKind::quad;
	window.width= 1.2f;
	window.height= 0.8f;
	window.bDoubleSided= true;
	outSetup.stencils.push_back(window);

	ShotStencil desk;
	desk.name= "STN_Desk";
	desk.kind= eShotStencilKind::box;
	desk.boxSize= glm::vec3(1.5f, 0.75f, 0.6f);
	desk.cullMode= "xAxis";
	outSetup.stencils.push_back(desk);

	RGBPixelGridDefinition gridDefinition;
	gridDefinition.resizeGrid(k_testGridColumns, k_testGridRows);
	gridDefinition.setOriginPixel(eDMXPixelGridOrigin::lowerRight);
	gridDefinition.setZigZag(true);

	ShotPixelGrid grid;
	grid.name= "GRID_Panel";
	grid.worldTransform= glm::translate(glm::mat4(1.f), glm::vec3(0.f, 2.f, -1.f));
	grid.columns= k_testGridColumns;
	grid.rows= k_testGridRows;
	grid.pixelSizeMM= glm::vec3(30.f, 30.f, 10.f);
	grid.pixelSeparationMM= glm::vec2(40.f, 40.f);
	grid.maxWattage= 0.3f;
	grid.lumensPerWatt= 83.f;
	grid.wireIndices= TakeRecorderOutputComponent::makePixelGridWireIndices(gridDefinition);
	outSetup.pixelGrids.push_back(grid);
	return true;
}

// Each pixel's red is ten times its wire index and its blue 7, and its green is 0 until the key light's change and 200
// after it
bool readTestGridBytes(size_t gridIndex, const std::string& gridName, const OutputFrame& frame,
					   std::vector<uint8_t>& outWireBytes)
{
	outWireBytes.clear();
	for (int wireIndex= 0; wireIndex < k_testGridColumns * k_testGridRows; ++wireIndex)
	{
		outWireBytes.push_back(static_cast<uint8_t>(10 * wireIndex));
		outWireBytes.push_back(frame.frameIndex < k_testLightChangeFrameIndex ? 0 : 200);
		outWireBytes.push_back(7);
	}
	return true;
}
} // namespace

bool take_recorder_test_scene_content_per_shot()
{
	UNIT_TEST_BEGIN(
		"a shot carries its box and model shapes, its quad and box stencils, its model stencil's cull mode, "
		"and a pixel grid's image in grid order with a row per plate frame")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	auto system= std::make_shared<TakeRecorderOutputSystem>(ProjectManagerPtr());
	TakeRecorderOutputComponentPtr recorder=
		makeScriptedTakeRecorder(system, std::make_shared<TakeRecorderGatedStreamState>(), {});
	recorder->setShotSetupResolver(&resolveTestShotSetupWithSceneContent);
	recorder->setSourcePixelReader(&readTestSourcePixels);
	recorder->setLightByteReader(&readTestLightBytes);
	recorder->setPixelGridByteReader(&readTestGridBytes);

	success&= UNIT_TEST_CHECK(recorder->startRecording());
	writeTestShot(*recorder, 1, 100, getTestSteadyClockUs());
	success&= UNIT_TEST_CHECK(recorder->stopRecording());
	success&= UNIT_TEST_CHECK(waitForTakeRecorderIdle(*recorder));
	success&= UNIT_TEST_CHECK(recorder->getLastError() == eTakeRecorderError::none);
	success&= UNIT_TEST_CHECK(recorder->getFramesDropped() == 0);

	const std::filesystem::path recordingFolder= findOnlyFolder(fixture.root / "recordings");
	const std::filesystem::path shotFolder= recordingFolder / "shot_01_Scene_1";
	const configuru::Config shot= parseTakeRecorderJsonFile(shotFolder / "shot.json");
	success&= UNIT_TEST_CHECK(shot.is_object() && shot["shapes"].array_size() == 2 && shot["stencils"].array_size() == 2
							  && shot["meshes"].array_size() == 1);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	const configuru::Config& box= shot["shapes"][0];
	success&= UNIT_TEST_CHECK(box["kind"].as_string() == "box" && box["texture"].as_string() == "SRC_Browser");
	success&= UNIT_TEST_CHECK(std::fabs(box["size_z"].as_float() - 0.4f) < 1e-6f && box["casts_shadow"].as_bool());
	// The model's GLB lands in the shared folder, which its entry names
	const configuru::Config& model= shot["shapes"][1];
	success&= UNIT_TEST_CHECK(model["kind"].as_string() == "model" && model.has_key("mesh"));
	const std::string modelMesh= model.has_key("mesh") ? model["mesh"].as_string() : std::string();
	success&= UNIT_TEST_CHECK(modelMesh.rfind("../shared/meshes/", 0) == 0
							  && std::filesystem::exists((shotFolder / modelMesh).lexically_normal()));
	success&= UNIT_TEST_CHECK(shot["meshes"][0]["cull_mode"].as_string() == "zAxis");
	success&= UNIT_TEST_CHECK(shot["stencils"][0]["kind"].as_string() == "quad"
							  && shot["stencils"][0]["cull_mode"].as_string() == "none");
	success&= UNIT_TEST_CHECK(shot["stencils"][1]["kind"].as_string() == "box"
							  && shot["stencils"][1]["cull_mode"].as_string() == "xAxis");

	const configuru::Config lights= parseTakeRecorderJsonFile(shotFolder / "lights.json");
	success&= UNIT_TEST_CHECK(lights.is_object() && lights["lights"].array_size() == 3);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}
	// The grid's bytes follow the spot lights' without disturbing their keys
	const std::vector<std::vector<int64_t>> expectedKeyKeys= {{0, 255, 180, 120},
															  {k_testLightChangeFrameIndex - 100, 0, 40, 255}};
	success&= UNIT_TEST_CHECK(readTestLightKeys(lights, "LIGHT_Key") == expectedKeyKeys);
	const configuru::Config& gridConfig= lights["lights"][2];
	success&= UNIT_TEST_CHECK(gridConfig["kind"].as_string() == "pixel_grid");
	success&= UNIT_TEST_CHECK(gridConfig["pixels"].as_string() == "lights/GRID_Panel.png");

	std::ifstream imageFile(shotFolder / "lights" / "GRID_Panel.png", std::ios::binary);
	const std::vector<uint8_t> imageBytes((std::istreambuf_iterator<char>(imageFile)),
										  std::istreambuf_iterator<char>());
	const cv::Mat image= cv::imdecode(imageBytes, cv::IMREAD_UNCHANGED);
	success&= UNIT_TEST_CHECK(image.type() == CV_8UC3 && image.cols == k_testGridColumns * k_testGridRows
							  && image.rows == k_testShotFrames);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	// From the lower right corner in a zig-zag, the top row's wires run 11 to 8 from the left, the middle row's 4 to 7,
	// and the bottom row's 3 to 0. Pixel x is row * columns + column, and OpenCV hands the pixels back BGR.
	const int expectedWireIndices[k_testGridColumns * k_testGridRows]= {11, 10, 9, 8, 4, 5, 6, 7, 3, 2, 1, 0};
	for (int pixel= 0; pixel < k_testGridColumns * k_testGridRows; ++pixel)
	{
		const uint8_t red= static_cast<uint8_t>(10 * expectedWireIndices[pixel]);
		success&= UNIT_TEST_CHECK(image.at<cv::Vec3b>(0, pixel) == cv::Vec3b(7, 0, red));
		// Row 6 is the plate frame the change was composited on
		success&=
			UNIT_TEST_CHECK(image.at<cv::Vec3b>(k_testLightChangeFrameIndex - 101, pixel) == cv::Vec3b(7, 0, red));
		success&=
			UNIT_TEST_CHECK(image.at<cv::Vec3b>(k_testLightChangeFrameIndex - 100, pixel) == cv::Vec3b(7, 200, red));
	}

	UNIT_TEST_COMPLETE()
}

namespace
{
// The frame indices on which the model shape steps, the key light turns, and the lens pulls focus, the fifth,
// eleventh and eighth frames of a shot whose first frame index is 100
constexpr int64_t k_testShapeMoveFrameIndex= 104;
constexpr int64_t k_testLightMoveFrameIndex= 110;
constexpr int64_t k_testFocusPullFrameIndex= 107;

glm::mat4 makeTestMovedShapeTransform() { return glm::translate(glm::mat4(1.f), glm::vec3(1.5f, 0.25f, -2.f)); }

glm::mat4 makeTestMovedLightTransform()
{
	return glm::rotate(glm::translate(glm::mat4(1.f), glm::vec3(0.5f, 2.f, -1.f)), glm::radians(-30.f),
					   glm::vec3(1.f, 0.f, 0.f));
}

// SHP_Model steps and LIGHT_Key turns on their frames, and every other item is not read, so it holds its place
bool readTestItemTransform(size_t itemIndex, const std::string& itemName, const OutputFrame& frame,
						   glm::mat4& outWorldTransform)
{
	if (itemName == "SHP_Model" && frame.frameIndex >= k_testShapeMoveFrameIndex)
	{
		outWorldTransform= makeTestMovedShapeTransform();
		return true;
	}
	if (itemName == "LIGHT_Key" && frame.frameIndex >= k_testLightMoveFrameIndex)
	{
		outWorldTransform= makeTestMovedLightTransform();
		return true;
	}
	return false;
}

// The lens holds the focus compositor 1's setup reads, then pulls to 3 meters, its aperture 4 mm throughout
bool readTestLens(const OutputFrame& frame, float& outFocusDistance, float& outApertureDiameterMM)
{
	outFocusDistance=
		frame.frameIndex < k_testFocusPullFrameIndex ? 2.f + 0.1f * static_cast<float>(frame.compositorId) : 3.f;
	outApertureDiameterMM= 4.f;
	return true;
}

// The record of plate frame frameIndex in the track at trackOffset of tracks.bin's bytes, identity when the bytes fall
// short
glm::mat4 readTestTrackRecord(const std::vector<uint8_t>& bytes, int64_t trackOffset, int64_t frameIndex)
{
	glm::mat4 matrix(1.f);
	const size_t recordBytes= 16 * sizeof(float);
	const size_t offset= static_cast<size_t>(trackOffset) + static_cast<size_t>(frameIndex) * recordBytes;
	if (trackOffset < 0 || offset + recordBytes > bytes.size())
		return matrix;

	for (int row= 0; row < 4; ++row)
	{
		for (int column= 0; column < 4; ++column)
		{
			float value= 0.f;
			std::memcpy(&value, bytes.data() + offset + (row * 4 + column) * sizeof(float), sizeof(float));
			matrix[column][row]= value;
		}
	}
	return matrix;
}
} // namespace

bool take_recorder_test_item_tracks_and_lens_keys()
{
	UNIT_TEST_BEGIN("a shape and a spot light that move mid-shot get tracks with their records changing on the plate "
					"frames they moved on, the items that stood still get none, and a focus pull keys the lens")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	auto system= std::make_shared<TakeRecorderOutputSystem>(ProjectManagerPtr());
	TakeRecorderOutputComponentPtr recorder=
		makeScriptedTakeRecorder(system, std::make_shared<TakeRecorderGatedStreamState>(), {});
	recorder->setShotSetupResolver(&resolveTestShotSetupWithSceneContent);
	recorder->setSourcePixelReader(&readTestSourcePixels);
	recorder->setLightByteReader(&readTestLightBytes);
	recorder->setPixelGridByteReader(&readTestGridBytes);
	recorder->setItemTransformReader(&readTestItemTransform);
	recorder->setLensReader(&readTestLens);

	success&= UNIT_TEST_CHECK(recorder->startRecording());
	writeTestShot(*recorder, 1, 100, getTestSteadyClockUs());
	success&= UNIT_TEST_CHECK(recorder->stopRecording());
	success&= UNIT_TEST_CHECK(waitForTakeRecorderIdle(*recorder));
	success&= UNIT_TEST_CHECK(recorder->getLastError() == eTakeRecorderError::none);
	// Each frame waits for the one before, so none drops and plate frame N is frame index 100 + N
	success&= UNIT_TEST_CHECK(recorder->getFramesDropped() == 0);

	const std::filesystem::path recordingFolder= findOnlyFolder(fixture.root / "recordings");
	const std::filesystem::path shotFolder= recordingFolder / "shot_01_Scene_1";
	const configuru::Config shot= parseTakeRecorderJsonFile(shotFolder / "shot.json");
	const configuru::Config lights= parseTakeRecorderJsonFile(shotFolder / "lights.json");
	success&= UNIT_TEST_CHECK(shot.is_object() && shot.has_key("tracks") && shot["shapes"].array_size() == 2
							  && shot["stencils"].array_size() == 2 && shot["meshes"].array_size() == 1);
	success&= UNIT_TEST_CHECK(lights.is_object() && lights["lights"].array_size() == 3);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	success&= UNIT_TEST_CHECK(shot["tracks"]["file"].as_string() == "tracks.bin");
	success&= UNIT_TEST_CHECK(shot["tracks"]["frame_count"].as_integer<int64_t>() == k_testShotFrames);
	// The items run meshes, stencils, shapes, spot lights, then grids, so the model's track comes first and the key
	// light's second
	const int64_t trackBytes= k_testShotFrames * 16 * static_cast<int64_t>(sizeof(float));
	success&= UNIT_TEST_CHECK(!shot["meshes"][0].has_key("track"));
	success&= UNIT_TEST_CHECK(!shot["stencils"][0].has_key("track") && !shot["stencils"][1].has_key("track"));
	success&= UNIT_TEST_CHECK(!shot["shapes"][0].has_key("track"));
	success&= UNIT_TEST_CHECK(shot["shapes"][1]["name"].as_string() == "SHP_Model"
							  && shot["shapes"][1]["track"]["offset"].as_integer<int64_t>() == 0);
	success&= UNIT_TEST_CHECK(lights["lights"][0]["name"].as_string() == "LIGHT_Key"
							  && lights["lights"][0]["track"]["offset"].as_integer<int64_t>() == trackBytes);
	success&= UNIT_TEST_CHECK(!lights["lights"][1].has_key("track") && !lights["lights"][2].has_key("track"));

	std::ifstream tracksFile(shotFolder / "tracks.bin", std::ios::binary);
	const std::vector<uint8_t> trackFileBytes((std::istreambuf_iterator<char>(tracksFile)),
											  std::istreambuf_iterator<char>());
	success&= UNIT_TEST_CHECK(static_cast<int64_t>(trackFileBytes.size()) == 2 * trackBytes);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	// Each item's record holds its place at the shot's start until the plate frame it moved on
	const glm::mat4 shapeBegin= glm::translate(glm::mat4(1.f), glm::vec3(1.f, 0.f, -2.f));
	const glm::mat4 lightBegin= glm::translate(glm::mat4(1.f), glm::vec3(0.5f, 2.f, -1.f));
	for (int64_t frameIndex= 0; frameIndex < k_testShotFrames; ++frameIndex)
	{
		const glm::mat4 expectedShape=
			frameIndex < k_testShapeMoveFrameIndex - 100 ? shapeBegin : makeTestMovedShapeTransform();
		const glm::mat4 expectedLight=
			frameIndex < k_testLightMoveFrameIndex - 100 ? lightBegin : makeTestMovedLightTransform();
		success&= UNIT_TEST_CHECK(readTestTrackRecord(trackFileBytes, 0, frameIndex) == expectedShape);
		success&= UNIT_TEST_CHECK(readTestTrackRecord(trackFileBytes, trackBytes, frameIndex) == expectedLight);
	}

	// The lens keeps the values its setup read, keyed on frame 0 and on the plate frame the focus pulled on
	const configuru::Config& lens= shot["lens"];
	success&= UNIT_TEST_CHECK(std::fabs(lens["focus_distance"].as_double() - (double)2.1f) < 1e-6);
	success&= UNIT_TEST_CHECK(lens.has_key("keys") && lens["keys"].array_size() == 2);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}
	success&= UNIT_TEST_CHECK(lens["keys"][0][0].as_integer<int64_t>() == 0
							  && std::fabs(lens["keys"][0][1].as_double() - (double)2.1f) < 1e-6
							  && std::fabs(lens["keys"][0][2].as_double() - 4.0) < 1e-6);
	success&= UNIT_TEST_CHECK(lens["keys"][1][0].as_integer<int64_t>() == k_testFocusPullFrameIndex - 100
							  && std::fabs(lens["keys"][1][1].as_double() - 3.0) < 1e-6);

	UNIT_TEST_COMPLETE()
}

namespace
{
// As resolveTestShotSetup, with a surface drawing SRC_Character, which has a picture, and one drawing SRC_Absent,
// whose sender is gone, both kept with their alpha
bool resolveTestShotSetupWithSurfaces(const OutputFrame& frame, TakeShotSetup& outSetup, eTakeRecorderError& outError)
{
	resolveTestShotSetup(frame, outSetup, outError);

	const char* sourceNames[2]= {"SRC_Character", "SRC_Absent"};
	for (const char* sourceName : sourceNames)
	{
		TakeShotTextureSource textureSource;
		textureSource.name= sourceName;
		textureSource.width= k_testSourceWidth;
		textureSource.height= k_testSourceHeight;
		textureSource.bColorAlpha= true;
		outSetup.textureSources.push_back(textureSource);

		ShotShape shape;
		shape.name= std::string("SHP_") + sourceName;
		shape.kind= eShotShapeKind::surface;
		shape.bCastsShadow= true;
		shape.alphaCutoff= 0.5f;
		shape.materialName= "surfaceCutout";
		shape.samplerName= "rgbaTexture";
		shape.textureName= sourceName;
		outSetup.shapes.push_back(shape);
	}
	return true;
}

// SRC_Character shows a premultiplied grey at half alpha on every frame, and SRC_Absent never has a picture
bool readTestSurfacePixels(size_t sourceIndex, const std::string& sourceName, const OutputFrame& frame,
						   cv::Mat& outRgba)
{
	if (sourceName != "SRC_Character")
		return false;

	outRgba= cv::Mat(k_testSourceHeight, k_testSourceWidth, CV_8UC4, cv::Scalar(64, 64, 64, 128));
	return true;
}

// The mean of a movie's first frame over its left and its right half
bool readTestMovieHalfMeans(const std::filesystem::path& path, int& outWidth, double& outLeftMean, double& outRightMean)
{
	MovieDecoder decoder;
	cv::Mat frame;
	int64_t ptsUs= 0;
	if (!decoder.open(path) || !decoder.readNext(frame, ptsUs) || frame.cols < 2)
		return false;

	outWidth= frame.cols;
	const int half= frame.cols / 2;
	const cv::Scalar left= cv::mean(frame(cv::Rect(0, 0, half, frame.rows)));
	const cv::Scalar right= cv::mean(frame(cv::Rect(half, 0, half, frame.rows)));
	outLeftMean= (left[0] + left[1] + left[2]) / 3.0;
	outRightMean= (right[0] + right[1] + right[2]) / 3.0;
	return true;
}
} // namespace

bool take_recorder_test_texture_movie_size_rule()
{
	UNIT_TEST_BEGIN("a texture movie takes the source's picture size, else its own size, else the surface's last known "
					"size, rounded down to even, and none of them leaves it out")
	int width= 0;
	int height= 0;
	success&= UNIT_TEST_CHECK(
		TakeRecorderOutputComponent::pickTextureMovieSize({{640, 360}, {1280, 720}, {320, 180}}, width, height));
	success&= UNIT_TEST_CHECK(width == 640 && height == 360);
	success&= UNIT_TEST_CHECK(
		TakeRecorderOutputComponent::pickTextureMovieSize({{0, 0}, {1280, 720}, {320, 180}}, width, height));
	success&= UNIT_TEST_CHECK(width == 1280 && height == 720);
	// A Spout sender gone at the shot's start: no picture and no size of its own
	success&=
		UNIT_TEST_CHECK(TakeRecorderOutputComponent::pickTextureMovieSize({{0, 0}, {0, 0}, {641, 361}}, width, height));
	success&= UNIT_TEST_CHECK(width == 640 && height == 360);
	success&=
		UNIT_TEST_CHECK(!TakeRecorderOutputComponent::pickTextureMovieSize({{0, 0}, {0, 0}, {0, 0}}, width, height));
	// A dimension that rounds to nothing is unknown
	success&= UNIT_TEST_CHECK(
		TakeRecorderOutputComponent::pickTextureMovieSize({{1, 360}, {0, 0}, {320, 180}}, width, height));
	success&= UNIT_TEST_CHECK(width == 320 && height == 180);
	UNIT_TEST_COMPLETE()
}

namespace
{
// A texture source with no picture and the size it is set up for, 0 by 0 for none
class SizedTestTextureSource : public TextureSourceComponent
{
public:
	SizedTestTextureSource(int width, int height)
		: TextureSourceComponent(MikanObjectWeakPtr())
		, m_width(width)
		, m_height(height)
	{
	}

	virtual bool getNominalColorSize(int& outWidth, int& outHeight) const override
	{
		outWidth= m_width;
		outHeight= m_height;
		return m_width > 0 && m_height > 0;
	}

private:
	int m_width;
	int m_height;
};

TextureSourceComponentPtr makeSizedTestTextureSource(const std::string& name, int width, int height)
{
	auto source= std::make_shared<SizedTestTextureSource>(width, height);
	auto definition= std::make_shared<TextureSourceDefinition>();
	definition->setComponentName(name);
	source->setDefinition(definition);
	return source;
}

// A surface whose picture was last seen at the size given and is gone now
std::shared_ptr<SurfaceShapeComponent> makeWaitingTestSurface(uint32_t width, uint32_t height)
{
	auto surface= std::make_shared<SurfaceShapeComponent>(MikanObjectWeakPtr());
	surface->setDefinition(std::make_shared<SurfaceShapeDefinition>());
	surface->applyPictureState(eSurfaceShapeStatus::visible, width, height);
	surface->applyPictureState(eSurfaceShapeStatus::senderAbsent, 0, 0);
	return surface;
}
} // namespace

bool take_recorder_test_texture_source_layout_rule()
{
	UNIT_TEST_BEGIN("a source a surface draws is recorded with its alpha whichever shape adds it first, and a source "
					"with no size of its own takes the surface's last picture size")
	std::shared_ptr<SurfaceShapeComponent> surface= makeWaitingTestSurface(640, 360);

	// A quad alone cannot size a source with no picture and no size of its own
	{
		std::vector<TakeShotTextureSource> sources;
		std::vector<TextureSourceComponentWeakPtr> components;
		TextureSourceComponentPtr shared= makeSizedTestTextureSource("SRC_Shared", 0, 0);
		success&= UNIT_TEST_CHECK(
			TakeRecorderOutputComponent::addShotTextureSource(shared, nullptr, sources, components) == -1);
		success&= UNIT_TEST_CHECK(sources.empty());

		// The surface drawing it sizes it, and a quad drawing it after shares the movie
		success&= UNIT_TEST_CHECK(
			TakeRecorderOutputComponent::addShotTextureSource(shared, surface.get(), sources, components) == 0);
		success&= UNIT_TEST_CHECK(
			TakeRecorderOutputComponent::addShotTextureSource(shared, nullptr, sources, components) == 0);
		success&= UNIT_TEST_CHECK(sources.size() == 1 && sources[0].bColorAlpha);
		success&= UNIT_TEST_CHECK(sources[0].width == 640 && sources[0].height == 360);
		success&= UNIT_TEST_CHECK(sources[0].getMovieWidth() == 1280);
	}

	// A quad first, then a surface: the movie keeps the quad's index and gains the alpha
	{
		std::vector<TakeShotTextureSource> sources;
		std::vector<TextureSourceComponentWeakPtr> components;
		TextureSourceComponentPtr shared= makeSizedTestTextureSource("SRC_Sized", 320, 180);
		TextureSourceComponentPtr quadOnly= makeSizedTestTextureSource("SRC_QuadOnly", 160, 90);
		success&= UNIT_TEST_CHECK(
			TakeRecorderOutputComponent::addShotTextureSource(quadOnly, nullptr, sources, components) == 0);
		success&= UNIT_TEST_CHECK(
			TakeRecorderOutputComponent::addShotTextureSource(shared, nullptr, sources, components) == 1);
		success&= UNIT_TEST_CHECK(sources.size() == 2 && !sources[1].bColorAlpha);
		success&= UNIT_TEST_CHECK(
			TakeRecorderOutputComponent::addShotTextureSource(shared, surface.get(), sources, components) == 1);
		success&= UNIT_TEST_CHECK(sources.size() == 2 && sources[1].bColorAlpha && !sources[0].bColorAlpha);
		// Its own size comes before the surface's last picture size
		success&= UNIT_TEST_CHECK(sources[1].width == 320 && sources[1].height == 180);
		success&= UNIT_TEST_CHECK(sources[0].getMovieWidth() == 160 && sources[1].getMovieWidth() == 640);
	}
	UNIT_TEST_COMPLETE()
}

bool take_recorder_test_color_alpha_movies()
{
	UNIT_TEST_BEGIN("a source a surface draws records a movie twice as wide with its straight color and its alpha, "
					"and one whose sender is gone records black with alpha 0, each with the plate's frame count")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);

	auto system= std::make_shared<TakeRecorderOutputSystem>(ProjectManagerPtr());
	TakeRecorderOutputComponentPtr recorder=
		makeScriptedTakeRecorder(system, std::make_shared<TakeRecorderGatedStreamState>(), {});
	recorder->setShotSetupResolver(&resolveTestShotSetupWithSurfaces);
	recorder->setSourcePixelReader(&readTestSurfacePixels);
	success&= UNIT_TEST_CHECK(recorder->startRecording());
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}
	writeTestShot(*recorder, 1, 100, getTestSteadyClockUs());
	success&= UNIT_TEST_CHECK(recorder->stopRecording() && waitForTakeRecorderIdle(*recorder));
	success&= UNIT_TEST_CHECK(recorder->getLastError() == eTakeRecorderError::none);

	const std::filesystem::path recordingFolder= findOnlyFolder(fixture.root / "recordings");
	const std::filesystem::path shotFolder= recordingFolder / "shot_01_Scene_1";
	const configuru::Config shot= parseTakeRecorderJsonFile(shotFolder / "shot.json");
	success&= UNIT_TEST_CHECK(shot.is_object() && shot["textures"].is_array() && shot["shapes"].is_array());
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	const int64_t plateFrames= shot["frame_count"].as_integer<int64_t>();
	success&= UNIT_TEST_CHECK(shot["textures"].array_size() == 2);
	for (const configuru::Config& texture : shot["textures"].as_array())
	{
		success&= UNIT_TEST_CHECK(texture["layout"].as_string() == "color_alpha");
		success&= UNIT_TEST_CHECK(texture["width"].as_integer<int>() == k_testSourceWidth);
		success&= UNIT_TEST_CHECK(texture["height"].as_integer<int>() == k_testSourceHeight);
		success&= UNIT_TEST_CHECK(texture["frame_count"].as_integer<int64_t>() == plateFrames);

		double meanValue= 0.0;
		const std::filesystem::path moviePath= shotFolder / texture["file"].as_string();
		success&= UNIT_TEST_CHECK(countTestMovieFrames(moviePath, meanValue) == plateFrames);

		int movieWidth= 0;
		double leftMean= 0.0;
		double rightMean= 0.0;
		success&= UNIT_TEST_CHECK(readTestMovieHalfMeans(moviePath, movieWidth, leftMean, rightMean));
		success&= UNIT_TEST_CHECK(movieWidth == 2 * k_testSourceWidth);
		if (texture["name"].as_string() == "SRC_Character")
		{
			// Grey 128 straight, alpha 128
			success&= UNIT_TEST_CHECK(std::abs(leftMean - 128.0) < 12.0);
			success&= UNIT_TEST_CHECK(std::abs(rightMean - 128.0) < 12.0);
		}
		else
		{
			success&= UNIT_TEST_CHECK(leftMean < 8.0 && rightMean < 8.0);
		}
	}

	for (const configuru::Config& shape : shot["shapes"].as_array())
	{
		success&= UNIT_TEST_CHECK(shape["kind"].as_string() == "surface");
		// No mesh was handed in, so the entry names none
		success&= UNIT_TEST_CHECK(!shape.has_key("mesh"));
		success&= UNIT_TEST_CHECK(shape["casts_shadow"].as_bool() && shape["double_sided"].as_bool());
		success&= UNIT_TEST_CHECK(shape["texture"].as_string() == shape["name"].as_string().substr(4));
	}
	UNIT_TEST_COMPLETE()
}

namespace
{
// The streams a test opens per device id. Each delivers only what the test hands it, and the
// registry counts the streams alive per device, so a test sees a device opened twice.
struct TakeRecorderMeterStreams
{
	std::mutex mutex;
	std::map<std::string, std::vector<IAudioCaptureListener*>> listeners;
	std::map<std::string, int> openCounts;
	std::map<std::string, int> nextBuffers;
};

class TakeRecorderMeterStream : public IAudioCaptureStream
{
public:
	TakeRecorderMeterStream(std::shared_ptr<TakeRecorderMeterStreams> streams, const std::string& deviceId)
		: m_streams(std::move(streams))
		, m_deviceId(deviceId)
	{
		m_format.sampleRate= k_testRate;
		m_format.channelCount= 1;
		m_format.sampleKind= eAudioSampleKind::Int16;

		std::lock_guard<std::mutex> lock(m_streams->mutex);
		++m_streams->openCounts[m_deviceId];
	}

	~TakeRecorderMeterStream() override
	{
		stop();
		std::lock_guard<std::mutex> lock(m_streams->mutex);
		--m_streams->openCounts[m_deviceId];
	}

	const AudioStreamFormat& getFormat() const override { return m_format; }
	const std::string& getDeviceName() const override { return m_deviceId; }

	bool start(IAudioCaptureListener* listener) override
	{
		std::lock_guard<std::mutex> lock(m_streams->mutex);
		m_listener= listener;
		m_streams->listeners[m_deviceId].push_back(listener);
		return true;
	}

	// Delivery holds the same lock, so no listener call follows the return
	void stop() override
	{
		std::lock_guard<std::mutex> lock(m_streams->mutex);
		if (m_listener == nullptr)
			return;

		std::vector<IAudioCaptureListener*>& deviceListeners= m_streams->listeners[m_deviceId];
		deviceListeners.erase(std::remove(deviceListeners.begin(), deviceListeners.end(), m_listener),
							  deviceListeners.end());
		m_listener= nullptr;
	}

	bool isDeviceLost() const override { return false; }

private:
	std::shared_ptr<TakeRecorderMeterStreams> m_streams;
	std::string m_deviceId;
	AudioStreamFormat m_format;
	IAudioCaptureListener* m_listener= nullptr;
};

// The device "missing" cannot be opened
TakeAudioStems::StreamOpener makeMeterStreamOpener(std::shared_ptr<TakeRecorderMeterStreams> streams)
{
	return [streams](const AudioCaptureRequest& request, std::string& outError) -> std::unique_ptr<IAudioCaptureStream>
	{
		if (request.deviceId == "missing")
		{
			outError= "no such device";
			return nullptr;
		}
		return std::make_unique<TakeRecorderMeterStream>(streams, request.deviceId);
	};
}

int countOpenMeterStreams(TakeRecorderMeterStreams& streams, const std::string& deviceId)
{
	std::lock_guard<std::mutex> lock(streams.mutex);
	return streams.openCounts[deviceId];
}

// Hands every started stream of a device bufferCount buffers of a constant sample, each
// taken one buffer period after the last the device delivered, from k_testCaptureStartUs
void deliverMeterBuffers(TakeRecorderMeterStreams& streams, const std::string& deviceId, int bufferCount,
						 int16_t sampleValue)
{
	const std::vector<int16_t> samples(k_testBufferFrames, sampleValue);
	std::lock_guard<std::mutex> lock(streams.mutex);
	int& nextBuffer= streams.nextBuffers[deviceId];
	for (int index= 0; index < bufferCount; ++index, ++nextBuffer)
	{
		AudioCaptureBuffer buffer;
		buffer.frames= samples.data();
		buffer.frameCount= k_testBufferFrames;
		buffer.firstSampleTimeUs= k_testCaptureStartUs + nextBuffer * k_testBufferUs;
		for (IAudioCaptureListener* listener : streams.listeners[deviceId])
		{
			listener->onAudioBuffer(buffer);
		}
	}
}

// A scripted recorder whose stems and meters open the test's streams, with no default device to follow and a
// short retry interval
TakeRecorderOutputComponentPtr makeMeteredTakeRecorder(TakeRecorderOutputSystemPtr system,
													   std::shared_ptr<TakeRecorderMeterStreams> streams,
													   const std::vector<TakeAudioSource>& sources)
{
	TakeRecorderOutputComponentPtr component=
		makeScriptedTakeRecorder(system, std::make_shared<TakeRecorderGatedStreamState>(), sources);
	component->setAudioStreamOpener(makeMeterStreamOpener(streams));
	component->setAudioMeterDefaultDeviceReader([](eAudioStemKind) { return std::string(); });
	component->setAudioMeterRetryIntervalUs(50000);
	return component;
}

// Updates the recorder every 10 ms, requesting the meters first when bRequestMeters and running the step before
// each update, until the condition holds or 10 seconds pass
bool updateTakeRecorderUntil(TakeRecorderOutputComponent& recorder, bool bRequestMeters,
							 const std::function<void()>& step, const std::function<bool()>& condition)
{
	const auto deadline= std::chrono::steady_clock::now() + std::chrono::seconds(10);
	while (std::chrono::steady_clock::now() < deadline)
	{
		if (bRequestMeters)
		{
			recorder.requestAudioMeters();
		}
		if (step)
		{
			step();
		}
		recorder.update(0.01f);
		if (condition())
			return true;
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	return false;
}

// The names a definition notifies
struct TakeRecorderNotificationLog
{
	void onPropertyChanged(CommonConfigPtr configPtr, const ConfigPropertyChangeSet& changedPropertySet)
	{
		for (const std::string& name : changedPropertySet.getSet())
		{
			names.push_back(name);
		}
	}

	std::vector<std::string> names;
};

bool setTakeRecorderStringProperty(TakeRecorderOutputComponent& recorder, const std::string& propertyName,
								   const std::string& text)
{
	MikanVariant value;
	value.setValue(text);
	return recorder.setPropertyValue(propertyName, value);
}

std::string getTakeRecorderStringProperty(const TakeRecorderOutputComponent& recorder, const std::string& propertyName)
{
	MikanVariant value;
	if (!recorder.getPropertyValue(propertyName, value) || value.value_type != MikanVariantType::STRING)
		return std::string();
	return value.getUtf8Value();
}

// Whether any file under a folder has the name
bool containsFileNamed(const std::filesystem::path& folder, const std::string& fileName)
{
	std::error_code ec;
	for (std::filesystem::recursive_directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
	{
		if (it->path().filename() == fileName)
			return true;
	}
	return false;
}

// 16384 of full scale 32768, which reads -6.02 dB, and half of it, -12.04 dB
constexpr int16_t k_testHalfScaleSample= 16384;
constexpr int16_t k_testQuarterScaleSample= 8192;
constexpr float k_testHalfScaleDb= -6.0206f;
constexpr float k_testQuarterScaleDb= -12.0412f;
} // namespace

bool take_recorder_test_muted_source_records_no_stem()
{
	UNIT_TEST_BEGIN("a muted source opens no stem and is absent from the shot folder and its manifest while the other "
					"source records")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	auto system= std::make_shared<TakeRecorderOutputSystem>(ProjectManagerPtr());
	auto streams= std::make_shared<TakeRecorderMeterStreams>();
	TakeRecorderOutputComponentPtr recorder=
		makeMeteredTakeRecorder(system, streams,
								{makeTakeAudioSource("mic-device", eAudioStemKind::Input, "mic"),
								 makeTakeAudioSource("desk-device", eAudioStemKind::Input, "desktop")});
	success&= UNIT_TEST_CHECK(recorder->setAudioSourceMuted("desktop", true));

	success&= UNIT_TEST_CHECK(startTakeRecorderAndSettle(*recorder));
	success&= UNIT_TEST_CHECK(recorder->getStatusText() == "armed, 1 audio stem, desktop muted");
	success&= UNIT_TEST_CHECK(countOpenMeterStreams(*streams, "mic-device") == 1);
	success&= UNIT_TEST_CHECK(countOpenMeterStreams(*streams, "desk-device") == 0);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	deliverMeterBuffers(*streams, "mic-device", 75, k_testHalfScaleSample);
	deliverMeterBuffers(*streams, "desk-device", 75, k_testHalfScaleSample);
	writeTestShot(*recorder, 1, 100, k_testCaptureStartUs + 100000);
	success&= UNIT_TEST_CHECK(recorder->getStatusText().find(", 1 audio stem, desktop muted") != std::string::npos);
	success&= UNIT_TEST_CHECK(recorder->stopRecording());
	success&= UNIT_TEST_CHECK(waitForTakeRecorderIdle(*recorder));
	success&= UNIT_TEST_CHECK(recorder->getLastError() == eTakeRecorderError::none);

	const std::filesystem::path recordingFolder= findOnlyFolder(fixture.root / "recordings");
	success&= UNIT_TEST_CHECK(!recordingFolder.empty());
	if (recordingFolder.empty())
	{
		UNIT_TEST_COMPLETE()
	}

	const std::filesystem::path shotFolder= recordingFolder / "shot_01_Scene_1";
	success&= UNIT_TEST_CHECK(std::filesystem::exists(shotFolder / "audio" / "mic.wav"));
	success&= UNIT_TEST_CHECK(!containsFileNamed(recordingFolder, "desktop.wav"));
	const configuru::Config shot= parseTakeRecorderJsonFile(shotFolder / "shot.json");
	success&= UNIT_TEST_CHECK(shot.is_object() && shot["audio"]["stems"].array_size() == 1);
	if (shot.is_object() && shot["audio"]["stems"].array_size() == 1)
	{
		success&= UNIT_TEST_CHECK(shot["audio"]["stems"][0]["label"].as_string() == "mic");
	}

	UNIT_TEST_COMPLETE()
}

bool take_recorder_test_all_muted_records_without_audio()
{
	UNIT_TEST_BEGIN("with every source muted the recording begins on the first frame with no audio wait and records "
					"no audio")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	auto system= std::make_shared<TakeRecorderOutputSystem>(ProjectManagerPtr());
	auto streams= std::make_shared<TakeRecorderMeterStreams>();
	TakeRecorderOutputComponentPtr recorder=
		makeMeteredTakeRecorder(system, streams, {makeTakeAudioSource("mic-device", eAudioStemKind::Input, "mic")});
	success&= UNIT_TEST_CHECK(recorder->setAudioSourceMuted("mic", true));

	success&= UNIT_TEST_CHECK(recorder->startRecording());
	success&= UNIT_TEST_CHECK(countOpenMeterStreams(*streams, "mic-device") == 0);

	// No audio was delivered, and the first frame begins the recording at once
	recorder->writeFrame(makeTestFrame(1, 100, getTestSteadyClockUs()));
	success&= UNIT_TEST_CHECK(recorder->getState() == eTakeRecorderState::recording);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	writeTestShot(*recorder, 1, 101, getTestSteadyClockUs());
	success&= UNIT_TEST_CHECK(recorder->getStatusText().find(", 0 audio stems, mic muted") != std::string::npos);
	success&= UNIT_TEST_CHECK(recorder->stopRecording());
	success&= UNIT_TEST_CHECK(waitForTakeRecorderIdle(*recorder));
	success&= UNIT_TEST_CHECK(recorder->getLastError() == eTakeRecorderError::none);

	const std::filesystem::path recordingFolder= findOnlyFolder(fixture.root / "recordings");
	success&= UNIT_TEST_CHECK(!recordingFolder.empty());
	if (recordingFolder.empty())
	{
		UNIT_TEST_COMPLETE()
	}

	const configuru::Config shot= parseTakeRecorderJsonFile(recordingFolder / "shot_01_Scene_1" / "shot.json");
	success&= UNIT_TEST_CHECK(shot.is_object() && !shot.has_key("audio"));
	success&= UNIT_TEST_CHECK(!containsFileNamed(recordingFolder, "mic.wav"));

	UNIT_TEST_COMPLETE()
}

bool take_recorder_test_status_names_muted_sources()
{
	UNIT_TEST_BEGIN("the status of an armed recorder names each muted source after the failed ones")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	auto streams= std::make_shared<TakeRecorderMeterStreams>();
	TakeRecorderOutputComponentPtr recorder=
		makeMeteredTakeRecorder(TakeRecorderOutputSystemPtr(), streams,
								{makeTakeAudioSource("mic-device", eAudioStemKind::Input, "mic"),
								 makeTakeAudioSource("missing", eAudioStemKind::Input, "room"),
								 makeTakeAudioSource("desk-device", eAudioStemKind::Loopback, "desktop")});
	success&= UNIT_TEST_CHECK(recorder->setAudioSourceMuted("desktop", true));
	success&= UNIT_TEST_CHECK(startTakeRecorderAndSettle(*recorder));
	success&= UNIT_TEST_CHECK(recorder->getStatusText() == "armed, 1 audio stem, room failed, desktop muted");
	success&= UNIT_TEST_CHECK(recorder->stopRecording());

	// Every source muted still names the stem count
	success&=
		UNIT_TEST_CHECK(recorder->setAudioSources({makeTakeAudioSource("mic-device", eAudioStemKind::Input, "mic")}));
	success&= UNIT_TEST_CHECK(recorder->setAudioSourceMuted("mic", true));
	success&= UNIT_TEST_CHECK(recorder->startRecording());
	success&= UNIT_TEST_CHECK(recorder->getStatusText() == "armed, 0 audio stems, mic muted");
	success&= UNIT_TEST_CHECK(recorder->stopRecording());
	success&= UNIT_TEST_CHECK(recorder->getStatusText() == "idle");

	UNIT_TEST_COMPLETE()
}

bool take_recorder_test_mutes_follow_their_rows()
{
	UNIT_TEST_BEGIN("a mute follows its row through a rename and a kind change, goes with a removed source, is refused "
					"while armed and for an unknown label, and never marks the project changed")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	auto streams= std::make_shared<TakeRecorderMeterStreams>();
	const TakeAudioSource mic= makeTakeAudioSource("mic-device", eAudioStemKind::Input, "mic");
	const TakeAudioSource desktop= makeTakeAudioSource("desk-device", eAudioStemKind::Input, "desktop");
	TakeRecorderOutputComponentPtr recorder=
		makeMeteredTakeRecorder(TakeRecorderOutputSystemPtr(), streams, {mic, desktop});
	TakeRecorderOutputDefinitionPtr definition= recorder->getTakeRecorderOutputDefinition();
	TakeRecorderNotificationLog notifications;
	definition->OnPropertyChanged+= MakeDelegate(&notifications, &TakeRecorderNotificationLog::onPropertyChanged);

	// A mute alone notifies nothing, so it reaches neither undo nor the project file
	success&= UNIT_TEST_CHECK(recorder->setAudioSourceMuted("desktop", true));
	success&= UNIT_TEST_CHECK(recorder->isAudioSourceMuted("desktop") && !recorder->isAudioSourceMuted("mic"));
	success&= UNIT_TEST_CHECK(setTakeRecorderStringProperty(
		*recorder, TakeRecorderOutputComponent::k_mutedAudioSourcesPropertyId, "[\"desktop\"]"));
	success&= UNIT_TEST_CHECK(notifications.names.empty());
	success&= UNIT_TEST_CHECK(!recorder->setAudioSourceMuted("nothing", true));
	success&= UNIT_TEST_CHECK(!recorder->isAudioSourceMuted("nothing"));

	// The panel writes the list with a flag per row, so a rename keeps the row's mute
	std::vector<TakeAudioSource> rows= definition->getAudioSources();
	rows[1].label= "music";
	success&= UNIT_TEST_CHECK(recorder->setAudioSourcesWithMutes(rows, {false, true}));
	success&= UNIT_TEST_CHECK(recorder->isAudioSourceMuted("music") && !recorder->isAudioSourceMuted("desktop"));
	success&= UNIT_TEST_CHECK(recorder->getMutedAudioLabels() == std::vector<std::string>({"music"}));

	// A label the list sanitizes keeps the mute of its row too
	rows= definition->getAudioSources();
	rows[1].label= "my music";
	rows[1].kind= eAudioStemKind::Loopback;
	rows[1].deviceId.clear();
	success&= UNIT_TEST_CHECK(recorder->setAudioSourcesWithMutes(rows, {false, true}));
	success&= UNIT_TEST_CHECK(recorder->getMutedAudioLabels() == std::vector<std::string>({"my_music"}));

	// A removed source loses its mute, and a source added later with its label is not muted
	success&= UNIT_TEST_CHECK(recorder->setAudioSourcesWithMutes({mic}, {false}));
	success&= UNIT_TEST_CHECK(recorder->getMutedAudioLabels().empty());
	success&=
		UNIT_TEST_CHECK(recorder->setAudioSources({mic, makeTakeAudioSource("", eAudioStemKind::Input, "my_music")}));
	success&= UNIT_TEST_CHECK(!recorder->isAudioSourceMuted("my_music"));

	// The same through the automation property
	success&= UNIT_TEST_CHECK(recorder->setAudioSourceMuted("my_music", true));
	success&= UNIT_TEST_CHECK(
		setTakeRecorderStringProperty(*recorder, TakeRecorderOutputDefinition::k_audioSourcesPropertyId,
									  "[{\"device_id\":\"mic-device\",\"kind\":\"input\",\"label\":\"mic\"}]"));
	success&= UNIT_TEST_CHECK(!recorder->isAudioSourceMuted("my_music"));
	success&=
		UNIT_TEST_CHECK(recorder->setAudioSources({mic, makeTakeAudioSource("", eAudioStemKind::Input, "my_music")}));
	success&= UNIT_TEST_CHECK(!recorder->isAudioSourceMuted("my_music"));

	// Fixed while armed, whichever way it is asked
	success&= UNIT_TEST_CHECK(recorder->startRecording());
	success&= UNIT_TEST_CHECK(!recorder->setAudioSourceMuted("mic", true));
	success&= UNIT_TEST_CHECK(!recorder->setAudioSourcesWithMutes(definition->getAudioSources(), {true, true}));
	success&= UNIT_TEST_CHECK(!setTakeRecorderStringProperty(
		*recorder, TakeRecorderOutputComponent::k_mutedAudioSourcesPropertyId, "[\"mic\"]"));
	success&= UNIT_TEST_CHECK(recorder->getMutedAudioLabels().empty());
	success&= UNIT_TEST_CHECK(recorder->stopRecording());

	// Only the list changes notified, never a mute
	notifications.names.clear();
	success&= UNIT_TEST_CHECK(recorder->setAudioSourceMuted("mic", true));
	success&= UNIT_TEST_CHECK(recorder->setAudioSourcesWithMutes(definition->getAudioSources(), {false, true}));
	success&= UNIT_TEST_CHECK(recorder->getMutedAudioLabels() == std::vector<std::string>({"my_music"}));
	success&= UNIT_TEST_CHECK(notifications.names.empty());

	definition->OnPropertyChanged-= MakeDelegate(&notifications, &TakeRecorderNotificationLog::onPropertyChanged);
	UNIT_TEST_COMPLETE()
}

bool take_recorder_test_mute_and_level_properties()
{
	UNIT_TEST_BEGIN("muted_audio_sources refuses anything but an array of known labels, and audio_levels reads each "
					"source's meter as JSON")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	auto streams= std::make_shared<TakeRecorderMeterStreams>();
	TakeRecorderOutputComponentPtr recorder=
		makeMeteredTakeRecorder(TakeRecorderOutputSystemPtr(), streams,
								{makeTakeAudioSource("mic-device", eAudioStemKind::Input, "mic"),
								 makeTakeAudioSource("missing", eAudioStemKind::Input, "room"),
								 makeTakeAudioSource("desk-device", eAudioStemKind::Input, "desktop")});
	const std::string& mutedId= TakeRecorderOutputComponent::k_mutedAudioSourcesPropertyId;

	success&= UNIT_TEST_CHECK(getTakeRecorderStringProperty(*recorder, mutedId) == "[]");
	success&= UNIT_TEST_CHECK(setTakeRecorderStringProperty(*recorder, mutedId, "[\"desktop\"]"));
	success&= UNIT_TEST_CHECK(getTakeRecorderStringProperty(*recorder, mutedId) == "[\"desktop\"]");
	for (const char* refused : {"{}", "[1]", "[\"desktop\", 2]", "not json", "[\"nothing\"]", "[\"mic\", \"nothing\"]"})
	{
		success&= UNIT_TEST_CHECK(!setTakeRecorderStringProperty(*recorder, mutedId, refused));
		success&= UNIT_TEST_CHECK(getTakeRecorderStringProperty(*recorder, mutedId) == "[\"desktop\"]");
	}

	// Reading the levels runs the meters, so the drive needs no panel
	nlohmann::json levels;
	auto readLevels= [&]()
	{
		levels= nlohmann::json::parse(
			getTakeRecorderStringProperty(*recorder, TakeRecorderOutputComponent::k_audioLevelsPropertyId), nullptr,
			false);
	};
	auto findLevel= [&](const std::string& label) -> nlohmann::json
	{
		if (levels.is_array())
		{
			for (const nlohmann::json& level : levels)
			{
				if (level.value("label", "") == label)
					return level;
			}
		}
		return nlohmann::json::object();
	};
	readLevels();
	success&= UNIT_TEST_CHECK(levels.is_array() && levels.size() == 3);
	success&= UNIT_TEST_CHECK(updateTakeRecorderUntil(
		*recorder, false,
		[&]()
		{
			deliverMeterBuffers(*streams, "mic-device", 1, k_testHalfScaleSample);
			readLevels();
		},
		[&]()
		{
			const nlohmann::json mic= findLevel("mic");
			const nlohmann::json room= findLevel("room");
			return mic.value("state", "") == "receiving" && room.value("state", "") == "failed";
		}));

	const nlohmann::json mic= findLevel("mic");
	success&= UNIT_TEST_CHECK(std::abs(mic.value("level_db", 0.f) - k_testHalfScaleDb) < 0.1f);
	success&= UNIT_TEST_CHECK(std::abs(mic.value("peak_db", 0.f) - k_testHalfScaleDb) < 0.1f);
	success&= UNIT_TEST_CHECK(mic.value("muted", true) == false && !mic.contains("error"));
	const nlohmann::json room= findLevel("room");
	success&= UNIT_TEST_CHECK(!room.value("error", std::string()).empty());
	success&= UNIT_TEST_CHECK(room.value("level_db", 0.f) == AudioLevelMeter::k_floorDb);
	const nlohmann::json desktop= findLevel("desktop");
	success&= UNIT_TEST_CHECK(desktop.value("muted", false) == true);
	success&= UNIT_TEST_CHECK(desktop.value("state", "") == "opening" || desktop.value("state", "") == "no_audio");

	// Fixed while armed
	success&= UNIT_TEST_CHECK(recorder->startRecording());
	success&= UNIT_TEST_CHECK(!setTakeRecorderStringProperty(*recorder, mutedId, "[]"));
	success&= UNIT_TEST_CHECK(recorder->stopRecording());
	success&= UNIT_TEST_CHECK(setTakeRecorderStringProperty(*recorder, mutedId, "[]"));
	success&= UNIT_TEST_CHECK(getTakeRecorderStringProperty(*recorder, mutedId) == "[]");

	UNIT_TEST_COMPLETE()
}

bool take_recorder_test_meter_monitors_follow_requests_and_stems()
{
	UNIT_TEST_BEGIN("meter monitors open on a request and close after the last one, hand a source over to its stem "
					"while recording and take it back after, and a muted source keeps its monitor throughout")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	auto system= std::make_shared<TakeRecorderOutputSystem>(ProjectManagerPtr());
	auto streams= std::make_shared<TakeRecorderMeterStreams>();
	TakeRecorderOutputComponentPtr recorder=
		makeMeteredTakeRecorder(system, streams,
								{makeTakeAudioSource("mic-device", eAudioStemKind::Input, "mic"),
								 makeTakeAudioSource("desk-device", eAudioStemKind::Input, "desktop")});
	TakeRecorderOutputComponent& meters= *recorder;
	auto streamsOpen= [&](int micCount, int deskCount)
	{
		return countOpenMeterStreams(*streams, "mic-device") == micCount
			   && countOpenMeterStreams(*streams, "desk-device") == deskCount;
	};

	// Nothing opens without a request
	recorder->update(0.01f);
	success&= UNIT_TEST_CHECK(meters.getAudioMeterMonitorCount() == 0 && streamsOpen(0, 0));

	success&= UNIT_TEST_CHECK(updateTakeRecorderUntil(
		*recorder, true, nullptr, [&]()
		{ return meters.hasAudioMeterMonitor("mic") && meters.hasAudioMeterMonitor("desktop") && streamsOpen(1, 1); }));

	// The meters stop once the requests do
	success&= UNIT_TEST_CHECK(updateTakeRecorderUntil(*recorder, false, nullptr,
													  [&]()
													  {
														  return meters.getAudioMeterMonitorCount() == 0
																 && meters.getStoppingAudioMeterMonitorCount() == 0
																 && streamsOpen(0, 0);
													  }));

	// Armed, the stem meters the unmuted source and the muted one keeps its monitor, one stream per device
	success&= UNIT_TEST_CHECK(recorder->setAudioSourceMuted("desktop", true));
	success&= UNIT_TEST_CHECK(
		updateTakeRecorderUntil(*recorder, true, nullptr, [&]() { return meters.getAudioMeterMonitorCount() == 2; }));
	success&= UNIT_TEST_CHECK(recorder->startRecording());
	success&= UNIT_TEST_CHECK(updateTakeRecorderUntil(*recorder, true, nullptr,
													  [&]()
													  {
														  return !meters.hasAudioMeterMonitor("mic")
																 && meters.hasAudioMeterMonitor("desktop")
																 && meters.getStoppingAudioMeterMonitorCount() == 0
																 && streamsOpen(1, 1);
													  }));

	// Through a recording
	deliverMeterBuffers(*streams, "mic-device", 75, k_testHalfScaleSample);
	writeTestShot(*recorder, 1, 100, k_testCaptureStartUs + 100000);
	success&= UNIT_TEST_CHECK(recorder->getState() == eTakeRecorderState::recording);
	success&= UNIT_TEST_CHECK(updateTakeRecorderUntil(*recorder, true, nullptr,
													  [&]()
													  {
														  return !meters.hasAudioMeterMonitor("mic")
																 && meters.hasAudioMeterMonitor("desktop")
																 && streamsOpen(1, 1);
													  }));
	success&= UNIT_TEST_CHECK(recorder->stopRecording());
	success&= UNIT_TEST_CHECK(updateTakeRecorderUntil(*recorder, true, nullptr, [&]()
													  { return recorder->getState() == eTakeRecorderState::idle; }));

	// After the recording the monitor takes the source back
	success&= UNIT_TEST_CHECK(updateTakeRecorderUntil(*recorder, true, nullptr,
													  [&]()
													  {
														  return meters.hasAudioMeterMonitor("mic")
																 && meters.hasAudioMeterMonitor("desktop")
																 && meters.getStoppingAudioMeterMonitorCount() == 0
																 && streamsOpen(1, 1);
													  }));

	// A rename keeps the source's monitor, and a new device replaces it
	std::vector<TakeAudioSource> rows= recorder->getTakeRecorderOutputDefinition()->getAudioSources();
	rows[0].label= "voice";
	success&= UNIT_TEST_CHECK(recorder->setAudioSourcesWithMutes(rows, {false, true}));
	recorder->requestAudioMeters();
	recorder->update(0.01f);
	success&= UNIT_TEST_CHECK(meters.hasAudioMeterMonitor("voice") && meters.getStoppingAudioMeterMonitorCount() == 0);
	rows[0].deviceId= "voice-device";
	success&= UNIT_TEST_CHECK(recorder->setAudioSourcesWithMutes(rows, {false, true}));
	success&= UNIT_TEST_CHECK(updateTakeRecorderUntil(*recorder, true, nullptr,
													  [&]()
													  {
														  return meters.hasAudioMeterMonitor("voice")
																 && countOpenMeterStreams(*streams, "voice-device") == 1
																 && countOpenMeterStreams(*streams, "mic-device") == 0;
													  }));

	// The recorder's end waits for every monitor to stop
	recorder.reset();
	success&= UNIT_TEST_CHECK(countOpenMeterStreams(*streams, "voice-device") == 0
							  && countOpenMeterStreams(*streams, "desk-device") == 0);

	UNIT_TEST_COMPLETE()
}

bool take_recorder_test_meter_levels_match_the_amplitude()
{
	UNIT_TEST_BEGIN("the level a monitor stream and a stem stream read matches the amplitude delivered")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	auto streams= std::make_shared<TakeRecorderMeterStreams>();
	TakeRecorderOutputComponentPtr recorder= makeMeteredTakeRecorder(
		TakeRecorderOutputSystemPtr(), streams, {makeTakeAudioSource("mic-device", eAudioStemKind::Input, "mic")});

	TakeAudioLevel level;
	auto levelIs= [&](float expectedDb)
	{
		return recorder->getAudioLevel("mic", level) && level.state == eAudioLevelMonitorState::Receiving
			   && std::abs(level.levelDb - expectedDb) < 0.1f && std::abs(level.heldPeakDb - expectedDb) < 0.1f;
	};

	// From the monitor
	success&= UNIT_TEST_CHECK(updateTakeRecorderUntil(
		*recorder, true, [&]() { deliverMeterBuffers(*streams, "mic-device", 1, k_testHalfScaleSample); },
		[&]() { return recorder->hasAudioMeterMonitor("mic") && levelIs(k_testHalfScaleDb); }));

	// From the stem, at a quarter of full scale, once the meter has fallen to it and the held peak has followed
	success&= UNIT_TEST_CHECK(recorder->startRecording());
	success&= UNIT_TEST_CHECK(updateTakeRecorderUntil(
		*recorder, true, [&]() { deliverMeterBuffers(*streams, "mic-device", 1, k_testQuarterScaleSample); },
		[&]() { return !recorder->hasAudioMeterMonitor("mic") && levelIs(k_testQuarterScaleDb); }));
	success&= UNIT_TEST_CHECK(recorder->stopRecording());

	UNIT_TEST_COMPLETE()
}

namespace
{
// Holds the opens of a device until the test releases it. The first blockCount opens wait, and any later one goes
// through at once. An open waits k_testOpenGateLimit at most, so a test whose check fails does not hang.
struct TakeRecorderOpenGate
{
	std::mutex mutex;
	std::condition_variable condition;
	int blockCount= 1;
	int blockedCount= 0;
	bool bReleased= false;

	void release()
	{
		{
			std::lock_guard<std::mutex> lock(mutex);
			bReleased= true;
		}
		condition.notify_all();
	}

	// Waits until an open is held, so a later open of the device is not the one held in its place
	bool waitForHeldOpen()
	{
		std::unique_lock<std::mutex> lock(mutex);
		return condition.wait_for(lock, std::chrono::seconds(10), [this]() { return blockedCount > 0; });
	}
};

constexpr auto k_testOpenGateLimit= std::chrono::seconds(4);
// What a call that returns at once takes, with room for a loaded machine
constexpr auto k_testPromptCallLimit= std::chrono::milliseconds(200);

using TakeRecorderOpenGates= std::map<std::string, std::shared_ptr<TakeRecorderOpenGate>>;

// Opens the test's meter streams, holding the opens of each gated device at its gate
TakeAudioStems::StreamOpener makeGatedOpenStreamOpener(std::shared_ptr<TakeRecorderMeterStreams> streams,
													   TakeRecorderOpenGates gates)
{
	TakeAudioStems::StreamOpener streamOpener= makeMeterStreamOpener(streams);
	return [streamOpener, gates](const AudioCaptureRequest& request,
								 std::string& outError) -> std::unique_ptr<IAudioCaptureStream>
	{
		auto gateIt= gates.find(request.deviceId);
		if (gateIt != gates.end())
		{
			TakeRecorderOpenGate& gate= *gateIt->second;
			std::unique_lock<std::mutex> lock(gate.mutex);
			if (gate.blockedCount < gate.blockCount)
			{
				++gate.blockedCount;
				gate.condition.notify_all();
				gate.condition.wait_for(lock, k_testOpenGateLimit, [&gate]() { return gate.bReleased; });
			}
		}
		return streamOpener(request, outError);
	};
}

// A metered recorder whose sources' opens wait at the gates
TakeRecorderOutputComponentPtr makeGatedTakeRecorder(TakeRecorderOutputSystemPtr system,
													 std::shared_ptr<TakeRecorderMeterStreams> streams,
													 const TakeRecorderOpenGates& gates,
													 const std::vector<TakeAudioSource>& sources)
{
	TakeRecorderOutputComponentPtr component= makeMeteredTakeRecorder(system, streams, sources);
	component->setAudioStreamOpener(makeGatedOpenStreamOpener(streams, gates));
	return component;
}

bool isPromptCall(std::chrono::steady_clock::time_point callStart)
{
	return std::chrono::steady_clock::now() - callStart < k_testPromptCallLimit;
}
} // namespace

bool take_recorder_test_arming_does_not_wait_for_an_open()
{
	UNIT_TEST_BEGIN("arming returns at once while a source's open blocks, names it in the status, takes no frame while "
					"it opens, and records its stem once it has opened")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	auto system= std::make_shared<TakeRecorderOutputSystem>(ProjectManagerPtr());
	auto streams= std::make_shared<TakeRecorderMeterStreams>();
	auto micGate= std::make_shared<TakeRecorderOpenGate>();
	TakeRecorderOutputComponentPtr recorder= makeGatedTakeRecorder(
		system, streams, {{"mic-device", micGate}}, {makeTakeAudioSource("mic-device", eAudioStemKind::Input, "mic")});

	const auto startTime= std::chrono::steady_clock::now();
	success&= UNIT_TEST_CHECK(recorder->startRecording());
	success&= UNIT_TEST_CHECK(isPromptCall(startTime));
	success&= UNIT_TEST_CHECK(recorder->getState() == eTakeRecorderState::armed);
	success&= UNIT_TEST_CHECK(recorder->getStatusText() == "armed, 0 audio stems, opening mic");

	// The frames that arrive while the source opens begin nothing
	for (int index= 0; index < 5; ++index)
	{
		recorder->writeFrame(makeTestFrame(1, 90 + index, getTestSteadyClockUs()));
		recorder->update(0.f);
		std::this_thread::sleep_for(std::chrono::milliseconds(20));
	}
	success&= UNIT_TEST_CHECK(recorder->getState() == eTakeRecorderState::armed);
	success&= UNIT_TEST_CHECK(recorder->isAudioOpening());
	success&= UNIT_TEST_CHECK(recorder->getFramesWritten() == 0);

	micGate->release();
	success&= UNIT_TEST_CHECK(settleTakeRecorderAudio(*recorder));
	success&= UNIT_TEST_CHECK(recorder->getStatusText() == "armed, 1 audio stem");

	deliverMeterBuffers(*streams, "mic-device", 75, k_testHalfScaleSample);
	writeTestShot(*recorder, 1, 100, k_testCaptureStartUs + 100000);
	success&= UNIT_TEST_CHECK(recorder->getState() == eTakeRecorderState::recording);
	success&= UNIT_TEST_CHECK(recorder->stopRecording());
	success&= UNIT_TEST_CHECK(waitForTakeRecorderIdle(*recorder));
	success&= UNIT_TEST_CHECK(recorder->getLastError() == eTakeRecorderError::none);

	const std::filesystem::path recordingFolder= findOnlyFolder(fixture.root / "recordings");
	success&= UNIT_TEST_CHECK(!recordingFolder.empty());
	if (recordingFolder.empty())
	{
		UNIT_TEST_COMPLETE()
	}

	const std::filesystem::path shotFolder= recordingFolder / "shot_01_Scene_1";
	success&= UNIT_TEST_CHECK(std::filesystem::exists(shotFolder / "audio" / "mic.wav"));
	const configuru::Config shot= parseTakeRecorderJsonFile(shotFolder / "shot.json");
	success&= UNIT_TEST_CHECK(shot.is_object() && shot["audio"]["stems"].array_size() == 1);

	UNIT_TEST_COMPLETE()
}

bool take_recorder_test_stems_keep_the_order_of_their_sources()
{
	UNIT_TEST_BEGIN("two sources whose opens finish in the reverse order hold their stems in the order of the sources")

	auto streams= std::make_shared<TakeRecorderMeterStreams>();
	auto micGate= std::make_shared<TakeRecorderOpenGate>();
	auto deskGate= std::make_shared<TakeRecorderOpenGate>();
	TakeAudioStems stems;
	stems.setStreamOpener(makeGatedOpenStreamOpener(streams, {{"mic-device", micGate}, {"desk-device", deskGate}}));
	auto updateUntil= [&stems](const std::function<bool()>& condition)
	{
		const auto deadline= std::chrono::steady_clock::now() + std::chrono::seconds(10);
		while (std::chrono::steady_clock::now() < deadline)
		{
			stems.update();
			if (condition())
				return true;
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		return false;
	};

	stems.open({makeTakeAudioSource("mic-device", eAudioStemKind::Input, "mic"),
				makeTakeAudioSource("desk-device", eAudioStemKind::Input, "desktop")});
	success&= UNIT_TEST_CHECK(stems.getOpeningLabels() == std::vector<std::string>({"mic", "desktop"}));

	deskGate->release();
	success&= UNIT_TEST_CHECK(
		updateUntil([&stems]() { return stems.getOpenLabels() == std::vector<std::string>({"desktop"}); }));
	success&= UNIT_TEST_CHECK(stems.getOpeningLabels() == std::vector<std::string>({"mic"}));

	micGate->release();
	success&= UNIT_TEST_CHECK(updateUntil([&stems]() { return !stems.isOpening(); }));
	success&= UNIT_TEST_CHECK(stems.getOpenLabels() == std::vector<std::string>({"mic", "desktop"}));

	stems.shutdown();
	success&= UNIT_TEST_CHECK(stems.getOpenThreadCount() == 0);
	success&= UNIT_TEST_CHECK(countOpenMeterStreams(*streams, "mic-device") == 0
							  && countOpenMeterStreams(*streams, "desk-device") == 0);

	UNIT_TEST_COMPLETE()
}

bool take_recorder_test_stop_while_a_source_opens()
{
	UNIT_TEST_BEGIN("stopping while a source opens returns at once and leaves nothing, a new arming records while the "
					"abandoned open still runs, and the stream it opens late is closed and its thread reaped")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	auto system= std::make_shared<TakeRecorderOutputSystem>(ProjectManagerPtr());
	auto streams= std::make_shared<TakeRecorderMeterStreams>();
	auto micGate= std::make_shared<TakeRecorderOpenGate>();
	TakeRecorderOutputComponentPtr recorder= makeGatedTakeRecorder(
		system, streams, {{"mic-device", micGate}}, {makeTakeAudioSource("mic-device", eAudioStemKind::Input, "mic")});

	success&= UNIT_TEST_CHECK(recorder->startRecording());
	success&= UNIT_TEST_CHECK(recorder->isAudioOpening());
	success&= UNIT_TEST_CHECK(micGate->waitForHeldOpen());
	const auto stopTime= std::chrono::steady_clock::now();
	success&= UNIT_TEST_CHECK(recorder->stopRecording());
	success&= UNIT_TEST_CHECK(isPromptCall(stopTime));
	success&= UNIT_TEST_CHECK(recorder->getState() == eTakeRecorderState::idle);
	success&= UNIT_TEST_CHECK(recorder->getStatusText() == "idle");
	success&= UNIT_TEST_CHECK(std::filesystem::is_empty(fixture.root / "recordings"));
	success&= UNIT_TEST_CHECK(recorder->getAudioOpenThreadCount() == 1);

	// The gate holds only the first open, so the next arming's open goes through while the first still waits
	success&= UNIT_TEST_CHECK(startTakeRecorderAndSettle(*recorder));
	success&= UNIT_TEST_CHECK(recorder->getStatusText() == "armed, 1 audio stem");
	deliverMeterBuffers(*streams, "mic-device", 75, k_testHalfScaleSample);
	writeTestShot(*recorder, 1, 100, k_testCaptureStartUs + 100000);
	success&= UNIT_TEST_CHECK(recorder->stopRecording());
	success&= UNIT_TEST_CHECK(waitForTakeRecorderIdle(*recorder));
	success&= UNIT_TEST_CHECK(recorder->getLastError() == eTakeRecorderError::none);
	const std::filesystem::path recordingFolder= findOnlyFolder(fixture.root / "recordings");
	success&= UNIT_TEST_CHECK(!recordingFolder.empty());
	success&= UNIT_TEST_CHECK(std::filesystem::exists(recordingFolder / "shot_01_Scene_1" / "audio" / "mic.wav"));
	success&= UNIT_TEST_CHECK(recorder->getAudioOpenThreadCount() == 1);
	success&= UNIT_TEST_CHECK(countOpenMeterStreams(*streams, "mic-device") == 0);

	micGate->release();
	success&= UNIT_TEST_CHECK(
		updateTakeRecorderUntil(*recorder, false, nullptr, [&]() { return recorder->getAudioOpenThreadCount() == 0; }));
	success&= UNIT_TEST_CHECK(countOpenMeterStreams(*streams, "mic-device") == 0);

	UNIT_TEST_COMPLETE()
}

bool take_recorder_test_source_left_out_after_the_open_timeout()
{
	UNIT_TEST_BEGIN("a source still opening after the open timeout is left out and named failed, the recording begins "
					"with the other stem, and the stream that opens after is closed")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	auto system= std::make_shared<TakeRecorderOutputSystem>(ProjectManagerPtr());
	auto streams= std::make_shared<TakeRecorderMeterStreams>();
	auto micGate= std::make_shared<TakeRecorderOpenGate>();
	TakeRecorderOutputComponentPtr recorder=
		makeGatedTakeRecorder(system, streams, {{"mic-device", micGate}},
							  {makeTakeAudioSource("mic-device", eAudioStemKind::Input, "mic"),
							   makeTakeAudioSource("desk-device", eAudioStemKind::Input, "desktop")});
	recorder->setAudioOpenTimeoutUs(300000);

	success&= UNIT_TEST_CHECK(startTakeRecorderAndSettle(*recorder));
	success&= UNIT_TEST_CHECK(recorder->getStatusText() == "armed, 1 audio stem, mic failed");

	deliverMeterBuffers(*streams, "desk-device", 75, k_testHalfScaleSample);
	writeTestShot(*recorder, 1, 100, k_testCaptureStartUs + 100000);
	success&= UNIT_TEST_CHECK(recorder->getState() == eTakeRecorderState::recording);
	success&= UNIT_TEST_CHECK(recorder->stopRecording());
	success&= UNIT_TEST_CHECK(waitForTakeRecorderIdle(*recorder));
	success&= UNIT_TEST_CHECK(recorder->getLastError() == eTakeRecorderError::none);

	const std::filesystem::path recordingFolder= findOnlyFolder(fixture.root / "recordings");
	success&= UNIT_TEST_CHECK(!recordingFolder.empty());
	if (!recordingFolder.empty())
	{
		const std::filesystem::path shotFolder= recordingFolder / "shot_01_Scene_1";
		success&= UNIT_TEST_CHECK(std::filesystem::exists(shotFolder / "audio" / "desktop.wav"));
		success&= UNIT_TEST_CHECK(!containsFileNamed(recordingFolder, "mic.wav"));
		const configuru::Config shot= parseTakeRecorderJsonFile(shotFolder / "shot.json");
		success&= UNIT_TEST_CHECK(shot.is_object() && shot["audio"]["stems"].array_size() == 1);
	}

	micGate->release();
	success&= UNIT_TEST_CHECK(
		updateTakeRecorderUntil(*recorder, false, nullptr, [&]() { return recorder->getAudioOpenThreadCount() == 0; }));
	success&= UNIT_TEST_CHECK(countOpenMeterStreams(*streams, "mic-device") == 0);

	UNIT_TEST_COMPLETE()
}

bool take_recorder_test_dispose_waits_for_an_open()
{
	UNIT_TEST_BEGIN("disposing a recorder while a source opens waits for the open and ends with its stream closed")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	auto system= std::make_shared<TakeRecorderOutputSystem>(ProjectManagerPtr());
	auto object= std::make_shared<MikanObject>(system);
	auto streams= std::make_shared<TakeRecorderMeterStreams>();
	auto micGate= std::make_shared<TakeRecorderOpenGate>();
	auto recorder= std::make_shared<TakeRecorderOutputComponent>(object);
	recorder->setDefinition(std::make_shared<TakeRecorderOutputDefinition>());
	recorder->setAudioStreamOpener(makeGatedOpenStreamOpener(streams, {{"mic-device", micGate}}));
	recorder->setAudioSources({makeTakeAudioSource("mic-device", eAudioStemKind::Input, "mic")});

	success&= UNIT_TEST_CHECK(recorder->startRecording());
	success&= UNIT_TEST_CHECK(recorder->isAudioOpening());

	const auto releaseDelay= std::chrono::milliseconds(300);
	std::thread releaser(
		[micGate, releaseDelay]()
		{
			std::this_thread::sleep_for(releaseDelay);
			micGate->release();
		});
	const auto disposeTime= std::chrono::steady_clock::now();
	recorder->dispose();
	const auto disposeDuration= std::chrono::steady_clock::now() - disposeTime;
	releaser.join();

	success&= UNIT_TEST_CHECK(disposeDuration >= releaseDelay - std::chrono::milliseconds(50));
	success&= UNIT_TEST_CHECK(recorder->getAudioOpenThreadCount() == 0);
	success&= UNIT_TEST_CHECK(countOpenMeterStreams(*streams, "mic-device") == 0);
	success&= UNIT_TEST_CHECK(std::filesystem::is_empty(fixture.root / "recordings"));

	UNIT_TEST_COMPLETE()
}

bool take_recorder_test_meter_of_an_opening_source()
{
	UNIT_TEST_BEGIN("the meter of a source whose stem is opening reads opening with no error and opens no device of "
					"its own")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	auto streams= std::make_shared<TakeRecorderMeterStreams>();
	auto micGate= std::make_shared<TakeRecorderOpenGate>();
	TakeRecorderOutputComponentPtr recorder=
		makeGatedTakeRecorder(TakeRecorderOutputSystemPtr(), streams, {{"mic-device", micGate}},
							  {makeTakeAudioSource("mic-device", eAudioStemKind::Input, "mic")});

	success&= UNIT_TEST_CHECK(recorder->startRecording());
	// Past the silence a stem is allowed, so an opening source is not mistaken for a silent stream
	const auto meterUntil=
		std::chrono::steady_clock::now() + std::chrono::microseconds(AudioLevelMonitor::k_silentStreamUs + 200000);
	while (std::chrono::steady_clock::now() < meterUntil)
	{
		recorder->requestAudioMeters();
		recorder->update(0.01f);
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}

	TakeAudioLevel level;
	success&= UNIT_TEST_CHECK(recorder->isAudioOpening());
	success&= UNIT_TEST_CHECK(recorder->getAudioLevel("mic", level));
	success&= UNIT_TEST_CHECK(level.state == eAudioLevelMonitorState::Opening && level.error.empty());
	success&= UNIT_TEST_CHECK(!recorder->hasAudioMeterMonitor("mic") && recorder->getAudioMeterMonitorCount() == 0);
	success&= UNIT_TEST_CHECK(countOpenMeterStreams(*streams, "mic-device") == 0);

	micGate->release();
	success&= UNIT_TEST_CHECK(settleTakeRecorderAudio(*recorder));
	success&= UNIT_TEST_CHECK(recorder->stopRecording());

	UNIT_TEST_COMPLETE()
}

bool take_recorder_test_audio_wait_counts_from_the_last_open()
{
	UNIT_TEST_BEGIN("the wait for the stems' first audio counts from the moment the last source opened, not from the "
					"arming")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	auto streams= std::make_shared<TakeRecorderMeterStreams>();
	auto micGate= std::make_shared<TakeRecorderOpenGate>();
	TakeRecorderOutputComponentPtr recorder=
		makeUnownedTakeRecorderWithSources({makeTakeAudioSource("mic-device", eAudioStemKind::Input, "mic")});
	recorder->setAudioStreamOpener(makeGatedOpenStreamOpener(streams, {{"mic-device", micGate}}));

	// The source opens longer after the arming than the wait lasts
	success&= UNIT_TEST_CHECK(recorder->startRecording());
	const auto openUntil= std::chrono::steady_clock::now()
						  + std::chrono::microseconds(TakeRecorderOutputComponent::k_audioStartTimeoutUs + 200000);
	while (std::chrono::steady_clock::now() < openUntil)
	{
		recorder->writeFrame(OutputFrame());
		recorder->update(0.f);
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	success&= UNIT_TEST_CHECK(recorder->getState() == eTakeRecorderState::armed);

	// No audio has arrived, and the wait has just begun
	const auto openedTime= std::chrono::steady_clock::now();
	micGate->release();
	success&= UNIT_TEST_CHECK(settleTakeRecorderAudio(*recorder));
	recorder->writeFrame(OutputFrame());
	if (std::chrono::steady_clock::now() - openedTime
		< std::chrono::microseconds(TakeRecorderOutputComponent::k_audioStartTimeoutUs))
	{
		success&= UNIT_TEST_CHECK(recorder->getState() == eTakeRecorderState::armed);
	}

	// Once it has run out the recording begins, which this unowned recorder refuses for want of a camera
	std::this_thread::sleep_for(std::chrono::microseconds(TakeRecorderOutputComponent::k_audioStartTimeoutUs + 50000));
	recorder->writeFrame(OutputFrame());
	success&= UNIT_TEST_CHECK(recorder->getState() == eTakeRecorderState::idle);
	success&= UNIT_TEST_CHECK(recorder->getLastError() == eTakeRecorderError::noCamera);

	UNIT_TEST_COMPLETE()
}

namespace
{
const std::string k_avatarTestModelSha= "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff";

// A client's avatar track for a shot, written through the client SDK with a pose on frameCount frame indices from
// firstFrameIndex, frameIndexStep apart, and placed where its upload lands in the shot folder. A client the frame map
// keeps no client frames for publishes under the editor's frame indices, so the join goes by frame index.
bool placeTestAvatarTrack(const std::filesystem::path& shotFolder, const std::string& recordingId, int32_t shotIndex,
						  const std::string& clientName, int64_t firstFrameIndex, int frameCount,
						  int64_t frameIndexStep)
{
	MikanContext context= nullptr;
	if (Mikan_Initialize(clientName.c_str(), MikanLogLevel_Error, nullptr, &context) != MikanCoreResult_Success
		|| context == nullptr)
		return false;

	const int32_t parents[1]= {-1};
	const float rest[7]= {0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 1.f};
	MikanAvatarDescriptor avatar= {};
	avatar.avatar_id= 1;
	avatar.name= "Performer";
	avatar.model_sha256= k_avatarTestModelSha.c_str();
	avatar.joint_count= 1;
	avatar.joint_names= "root";
	avatar.joint_parents= parents;
	avatar.rest_pose= rest;

	const float root[16]= {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f};
	bool bSuccess= Mikan_OpenAvatarDataBuffer(context, recordingId.c_str(), shotIndex) == MikanCoreResult_Success;
	bSuccess&= Mikan_RegisterAvatar(context, &avatar) == MikanCoreResult_Success;
	for (int index= 0; index < frameCount; ++index)
	{
		bSuccess&=
			Mikan_WriteAvatarPose(context, 1, firstFrameIndex + index * frameIndexStep, root, rest, 7, nullptr, 0)
			== MikanCoreResult_Success;
	}
	bSuccess&= Mikan_CloseAvatarDataBuffer(context) == MikanCoreResult_Success;

	// The SDK names its buffer from the client name, the recording id and the shot index
	const std::filesystem::path bufferPath=
		std::filesystem::temp_directory_path()
		/ ("mikan_avatars_" + AvatarTrack::sanitizeClientName(clientName) + "_"
		   + AvatarTrack::sanitizeClientName(recordingId) + "_" + std::to_string(shotIndex) + ".mkavtrk");
	std::error_code ec;
	if (bSuccess)
	{
		const std::filesystem::path trackPath=
			RecordingRequestHandler::makeAvatarTrackPath(shotFolder, recordingId, shotIndex, clientName);
		std::filesystem::create_directories(trackPath.parent_path(), ec);
		std::filesystem::copy_file(bufferPath, trackPath, std::filesystem::copy_options::overwrite_existing, ec);
		bSuccess&= !ec;
	}
	std::filesystem::remove(bufferPath, ec);
	// The client deletes its closed buffers as it shuts down, so the copy is taken first
	Mikan_Shutdown(context);
	return bSuccess;
}

// The avatar table entries of a shot, 0 when it has no table
size_t countTestShotAvatars(const std::filesystem::path& shotFolder)
{
	const configuru::Config table= parseTakeRecorderJsonFile(shotFolder / ShotExport::k_avatarTableFileName);
	return table.is_object() && table.has_key("avatars") ? table["avatars"].array_size() : 0;
}

bool hasTestAvatarsMember(const std::filesystem::path& shotFolder)
{
	const configuru::Config shot= parseTakeRecorderJsonFile(shotFolder / ShotExport::k_shotFileName);
	return shot.is_object() && shot.has_key(ShotExport::k_avatarsKey)
		   && shot[ShotExport::k_avatarsKey].as_string() == ShotExport::k_avatarTableFileName;
}

// The first shot's folder of the only recording in the fixture
std::filesystem::path findTestFirstShotFolder(const TakeRecorderFixtureDir& fixture)
{
	const std::filesystem::path recordingFolder= findOnlyFolder(fixture.root / "recordings");
	return recordingFolder.empty() ? std::filesystem::path() : recordingFolder / "shot_01_Scene_1";
}

// As makeScriptedTakeRecorder, owned by an object of the system, so it can be disposed
TakeRecorderOutputComponentPtr makeOwnedScriptedTakeRecorder(TakeRecorderOutputSystemPtr system, MikanObjectPtr object)
{
	auto component= std::make_shared<TakeRecorderOutputComponent>(object);
	component->setDefinition(std::make_shared<TakeRecorderOutputDefinition>());
	component->setAudioStreamOpener(makeGatedStreamOpener(std::make_shared<TakeRecorderGatedStreamState>()));
	component->setShotSetupResolver(&resolveTestShotSetup);
	component->setFramePixelReader(&readTestFramePixels);
	component->setOwnerSystemOverride(system);
	return component;
}

// Records one shot through compositor 1 from frame index 100 and stops, handing back the recording's id
bool recordTestAvatarShot(TakeRecorderOutputComponent& recorder, std::string& outRecordingId)
{
	if (!recorder.startRecording())
		return false;

	writeTestShot(recorder, 1, 100, getTestSteadyClockUs());
	outRecordingId= recorder.getRecordingId();
	return recorder.stopRecording() && waitForTakeRecorderIdle(recorder);
}
} // namespace

bool take_recorder_test_avatar_track_before_the_shot_is_written()
{
	UNIT_TEST_BEGIN("an avatar track that lands while its shot is recorded is joined once the shot is written")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	auto system= std::make_shared<TakeRecorderOutputSystem>(ProjectManagerPtr());
	TakeRecorderOutputComponentPtr recorder=
		makeScriptedTakeRecorder(system, std::make_shared<TakeRecorderGatedStreamState>(), {});

	success&= UNIT_TEST_CHECK(recorder->startRecording());
	writeTestShot(*recorder, 1, 100, getTestSteadyClockUs());
	const std::string recordingId= recorder->getRecordingId();
	const std::filesystem::path shotFolder= findTestFirstShotFolder(fixture);
	success&= UNIT_TEST_CHECK(!shotFolder.empty());
	success&= UNIT_TEST_CHECK(placeTestAvatarTrack(shotFolder, recordingId, 0, "Avatar Client", 100));
	system->notifyAvatarTrackPlaced(recordingId, 0);
	success&= UNIT_TEST_CHECK(!system->getAvatarJoiner().isThreadRunning());

	success&= UNIT_TEST_CHECK(recorder->stopRecording());
	success&= UNIT_TEST_CHECK(waitForTakeRecorderIdle(*recorder));
	system->finishAvatarJoins();
	success&= UNIT_TEST_CHECK(hasTestAvatarsMember(shotFolder));
	success&= UNIT_TEST_CHECK(countTestShotAvatars(shotFolder) == 1);

	UNIT_TEST_COMPLETE()
}

bool take_recorder_test_avatar_track_after_the_shot_is_written()
{
	UNIT_TEST_BEGIN("an avatar track that lands after its shot is written is joined, and a shot with none starts no "
					"join")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	auto system= std::make_shared<TakeRecorderOutputSystem>(ProjectManagerPtr());
	TakeRecorderOutputComponentPtr recorder=
		makeScriptedTakeRecorder(system, std::make_shared<TakeRecorderGatedStreamState>(), {});

	std::string recordingId;
	success&= UNIT_TEST_CHECK(recordTestAvatarShot(*recorder, recordingId));
	const std::filesystem::path shotFolder= findTestFirstShotFolder(fixture);
	success&= UNIT_TEST_CHECK(!shotFolder.empty() && !hasTestAvatarsMember(shotFolder));
	success&= UNIT_TEST_CHECK(!system->getAvatarJoiner().isThreadRunning());

	success&= UNIT_TEST_CHECK(placeTestAvatarTrack(shotFolder, recordingId, 0, "Avatar Client", 100));
	system->notifyAvatarTrackPlaced(recordingId, 0);
	system->finishAvatarJoins();
	success&= UNIT_TEST_CHECK(hasTestAvatarsMember(shotFolder));
	success&= UNIT_TEST_CHECK(countTestShotAvatars(shotFolder) == 1);

	UNIT_TEST_COMPLETE()
}

bool take_recorder_test_avatar_model_after_its_track()
{
	UNIT_TEST_BEGIN("an avatar model that lands after its track gives the shot's avatar its model")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	auto system= std::make_shared<TakeRecorderOutputSystem>(ProjectManagerPtr());
	TakeRecorderOutputComponentPtr recorder=
		makeScriptedTakeRecorder(system, std::make_shared<TakeRecorderGatedStreamState>(), {});

	std::string recordingId;
	success&= UNIT_TEST_CHECK(recordTestAvatarShot(*recorder, recordingId));
	const std::filesystem::path shotFolder= findTestFirstShotFolder(fixture);
	success&= UNIT_TEST_CHECK(placeTestAvatarTrack(shotFolder, recordingId, 0, "Avatar Client", 100));
	system->notifyAvatarTrackPlaced(recordingId, 0);
	system->finishAvatarJoins();
	configuru::Config table= parseTakeRecorderJsonFile(shotFolder / ShotExport::k_avatarTableFileName);
	success&= UNIT_TEST_CHECK(table.is_object() && table["avatars"].array_size() == 1);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}
	success&= UNIT_TEST_CHECK(!table["avatars"][0].has_key("model"));

	// The model lands in the recording's shared folder
	const std::filesystem::path modelPath= RecordingRequestHandler::makeAvatarModelPath(
		shotFolder.parent_path() / ShotExport::k_sharedFolderName, k_avatarTestModelSha);
	std::filesystem::create_directories(modelPath.parent_path());
	{
		std::ofstream model(modelPath, std::ios::binary);
		model << "glTF";
	}
	system->notifyAvatarModelPlaced(recordingId);
	system->finishAvatarJoins();
	table= parseTakeRecorderJsonFile(shotFolder / ShotExport::k_avatarTableFileName);
	success&= UNIT_TEST_CHECK(table.is_object() && table["avatars"].array_size() == 1);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}
	success&= UNIT_TEST_CHECK(table["avatars"][0].has_key("model")
							  && table["avatars"][0]["model"].as_string()
									 == "../shared/avatars/" + k_avatarTestModelSha + ".vrm");

	UNIT_TEST_COMPLETE()
}

bool take_recorder_test_avatar_tracks_around_the_output_disposal()
{
	UNIT_TEST_BEGIN("a shot finished by its output's disposal joins the track that landed before, and a track that "
					"lands after the disposal is joined too")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	auto system= std::make_shared<TakeRecorderOutputSystem>(ProjectManagerPtr());
	auto object= std::make_shared<MikanObject>(system);
	TakeRecorderOutputComponentPtr recorder= makeOwnedScriptedTakeRecorder(system, object);

	success&= UNIT_TEST_CHECK(recorder->startRecording());
	writeTestShot(*recorder, 1, 100, getTestSteadyClockUs());
	const std::string recordingId= recorder->getRecordingId();
	const std::filesystem::path shotFolder= findTestFirstShotFolder(fixture);
	success&= UNIT_TEST_CHECK(placeTestAvatarTrack(shotFolder, recordingId, 0, "First Client", 100));
	system->notifyAvatarTrackPlaced(recordingId, 0);

	// The output goes away mid recording, which finishes and writes the shot
	recorder->dispose();
	system->finishAvatarJoins();
	success&= UNIT_TEST_CHECK(hasTestAvatarsMember(shotFolder));
	success&= UNIT_TEST_CHECK(countTestShotAvatars(shotFolder) == 1);

	success&= UNIT_TEST_CHECK(placeTestAvatarTrack(shotFolder, recordingId, 0, "Second Client", 100));
	system->notifyAvatarTrackPlaced(recordingId, 0);
	system->finishAvatarJoins();
	success&= UNIT_TEST_CHECK(countTestShotAvatars(shotFolder) == 2);

	UNIT_TEST_COMPLETE()
}

// No project loads in the tests, so the system is disposed as a project unload disposes it, and the upload arrives
// at the same system object, which lives on into the next project
bool take_recorder_test_avatar_track_after_the_project_unloads()
{
	UNIT_TEST_BEGIN("an avatar track for a recording of a project since unloaded is joined")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	auto system= std::make_shared<TakeRecorderOutputSystem>(ProjectManagerPtr());
	auto object= std::make_shared<MikanObject>(system);
	TakeRecorderOutputComponentPtr recorder= makeOwnedScriptedTakeRecorder(system, object);

	std::string recordingId;
	success&= UNIT_TEST_CHECK(recordTestAvatarShot(*recorder, recordingId));
	const std::filesystem::path shotFolder= findTestFirstShotFolder(fixture);
	recorder->dispose();
	system->dispose();
	success&= UNIT_TEST_CHECK(!system->getAvatarJoiner().isThreadRunning());

	success&= UNIT_TEST_CHECK(placeTestAvatarTrack(shotFolder, recordingId, 0, "Avatar Client", 100));
	system->notifyAvatarTrackPlaced(recordingId, 0);
	system->finishAvatarJoins();
	success&= UNIT_TEST_CHECK(hasTestAvatarsMember(shotFolder));
	success&= UNIT_TEST_CHECK(countTestShotAvatars(shotFolder) == 1);

	UNIT_TEST_COMPLETE()
}

bool take_recorder_test_finished_shot_writer_is_released()
{
	UNIT_TEST_BEGIN("a shot's writer is released once the shot is written, and the frame counts stay")

	TakeRecorderFixtureDir fixture;
	ScopedTakeRecorderProjectDirectory projectDir(fixture.root);
	auto system= std::make_shared<TakeRecorderOutputSystem>(ProjectManagerPtr());
	TakeRecorderOutputComponentPtr recorder=
		makeScriptedTakeRecorder(system, std::make_shared<TakeRecorderGatedStreamState>(), {});

	success&= UNIT_TEST_CHECK(recorder->startRecording());
	writeTestShot(*recorder, 1, 100, getTestSteadyClockUs());
	const std::weak_ptr<TakeShotWriter> shotWriter= recorder->getCurrentShotWriter();
	success&= UNIT_TEST_CHECK(!shotWriter.expired());
	success&= UNIT_TEST_CHECK(recorder->stopRecording());
	success&= UNIT_TEST_CHECK(waitForTakeRecorderIdle(*recorder));
	success&= UNIT_TEST_CHECK(shotWriter.expired());
	success&= UNIT_TEST_CHECK(recorder->getFramesWritten() == k_testShotFrames - recorder->getFramesDropped());
	success&= UNIT_TEST_CHECK(recorder->getFramesWritten() > 0);

	UNIT_TEST_COMPLETE()
}

bool run_take_recorder_tests()
{
	UNIT_TEST_MODULE_BEGIN("take_recorder")
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_audio_sources_round_trip);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_output_folder);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_audio_sources_fixed_while_armed);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_arming_opens_stems_and_disarming_leaves_nothing);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_recording_waits_for_the_first_audio);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_recording_begins_when_the_audio_wait_times_out);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_two_compositors_make_two_shots);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_zero_frame_shot_leaves_nothing);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_stems_per_shot);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_stem_follows_the_steady_run_after_a_stall);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_consecutive_stems_may_overlap);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_three_frame_shot_has_a_whole_stem);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_texture_movie_per_shot);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_texture_movie_without_pictures_is_black);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_texture_movie_that_fails_costs_only_its_binding);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_light_keys_per_shot);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_scene_content_per_shot);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_item_tracks_and_lens_keys);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_texture_movie_size_rule);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_texture_source_layout_rule);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_color_alpha_movies);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_muted_source_records_no_stem);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_all_muted_records_without_audio);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_status_names_muted_sources);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_mutes_follow_their_rows);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_mute_and_level_properties);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_meter_monitors_follow_requests_and_stems);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_meter_levels_match_the_amplitude);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_arming_does_not_wait_for_an_open);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_stems_keep_the_order_of_their_sources);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_stop_while_a_source_opens);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_source_left_out_after_the_open_timeout);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_dispose_waits_for_an_open);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_meter_of_an_opening_source);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_audio_wait_counts_from_the_last_open);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_avatar_track_before_the_shot_is_written);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_avatar_track_after_the_shot_is_written);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_avatar_model_after_its_track);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_avatar_tracks_around_the_output_disposal);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_avatar_track_after_the_project_unloads);
	UNIT_TEST_MODULE_CALL_TEST(take_recorder_test_finished_shot_writer_is_released);
	UNIT_TEST_MODULE_END()
}
