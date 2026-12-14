//-- includes -----
#include "AudioCapture.h"
#include "AudioStemAligner.h"
#include "AudioStemAnchor.h"
#include "AudioStemKind.h"
#include "AudioStemRecorder.h"
#include "AudioStemWriter.h"
#include "AudioStreamFormat.h"
#include "IAudioFrameSink.h"
#include "PathUtils.h"
#include "unit_test.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

//-- private functions -----
namespace
{
std::filesystem::path getAudioTestDirectory()
{
	return std::filesystem::temp_directory_path() / "mikan_audio_unit_tests";
}

std::vector<uint8_t> readAudioTestFile(const std::filesystem::path& path)
{
	std::ifstream file(path, std::ios::binary);
	return std::vector<uint8_t>((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
}

uint64_t readAudioTestLE(const std::vector<uint8_t>& bytes, size_t offset, size_t byteCount)
{
	if (offset + byteCount > bytes.size())
		return ~0ull;

	uint64_t value= 0;
	for (size_t byteIndex= 0; byteIndex < byteCount; ++byteIndex)
	{
		value|= static_cast<uint64_t>(bytes[offset + byteIndex]) << (8 * byteIndex);
	}
	return value;
}

uint16_t readAudioTestU16(const std::vector<uint8_t>& bytes, size_t offset)
{
	return static_cast<uint16_t>(readAudioTestLE(bytes, offset, 2));
}

uint32_t readAudioTestU32(const std::vector<uint8_t>& bytes, size_t offset)
{
	return static_cast<uint32_t>(readAudioTestLE(bytes, offset, 4));
}

uint64_t readAudioTestU64(const std::vector<uint8_t>& bytes, size_t offset)
{
	return readAudioTestLE(bytes, offset, 8);
}

bool hasAudioTestFourCC(const std::vector<uint8_t>& bytes, size_t offset, const char* fourCC)
{
	if (offset + 4 > bytes.size())
		return false;

	for (size_t charIndex= 0; charIndex < 4; ++charIndex)
	{
		if (bytes[offset + charIndex] != static_cast<uint8_t>(fourCC[charIndex]))
			return false;
	}
	return true;
}

AudioStreamFormat makeAudioTestFormat(uint32_t sampleRate, uint16_t channelCount, eAudioSampleKind sampleKind,
									  uint32_t channelMask= 0)
{
	AudioStreamFormat format;
	format.sampleRate= sampleRate;
	format.channelCount= channelCount;
	format.sampleKind= sampleKind;
	format.channelMask= channelMask;
	return format;
}

// Mono s16 samples that name their own position in the capture, from 1 so none is silence
std::vector<int16_t> makeAudioTestRamp(uint64_t firstSample, uint64_t sampleCount)
{
	std::vector<int16_t> samples(sampleCount);
	for (uint64_t sampleIndex= 0; sampleIndex < sampleCount; ++sampleIndex)
	{
		samples[sampleIndex]= static_cast<int16_t>(1 + (firstSample + sampleIndex) % 30000);
	}
	return samples;
}

int16_t audioTestRampValue(uint64_t sample) { return static_cast<int16_t>(1 + sample % 30000); }

// Keeps every frame it is handed, silence as zero samples, for mono s16 streams
class AudioTestSink : public IAudioFrameSink
{
public:
	void appendFrames(const void* frames, uint64_t frameCount) override
	{
		const int16_t* samples= static_cast<const int16_t*>(frames);
		m_samples.insert(m_samples.end(), samples, samples + frameCount);
	}

	void appendSilence(uint64_t frameCount) override
	{
		m_samples.insert(m_samples.end(), frameCount, 0);
		m_silenceFrames+= frameCount;
	}

	std::vector<int16_t> m_samples;
	uint64_t m_silenceFrames= 0;
};

constexpr uint32_t k_audioTestRate= 48000;
constexpr uint64_t k_audioTestBufferFrames= 480;
constexpr int64_t k_audioTestBufferUs= 10000;

// Pushes buffers of the capture ramp, the first holding capture sample firstSample, at evenly spaced times
void pushAudioTestBuffers(AudioStemAligner& aligner, uint64_t firstSample, int64_t firstTimeUs, int bufferCount,
						  bool bFirstIsDiscontinuity= false)
{
	for (int bufferIndex= 0; bufferIndex < bufferCount; ++bufferIndex)
	{
		const uint64_t sample= firstSample + static_cast<uint64_t>(bufferIndex) * k_audioTestBufferFrames;
		const std::vector<int16_t> samples= makeAudioTestRamp(sample, k_audioTestBufferFrames);
		aligner.pushBuffer(samples.data(), k_audioTestBufferFrames, firstTimeUs + bufferIndex * k_audioTestBufferUs,
						   bFirstIsDiscontinuity && bufferIndex == 0);
	}
}

bool hasAudioTestAnchor(const std::vector<AudioStemAnchor>& anchors, int64_t frameIndex, int64_t timeUs)
{
	for (const AudioStemAnchor& anchor : anchors)
	{
		if (anchor.frameIndex == frameIndex && anchor.timeUs == timeUs)
			return true;
	}
	return false;
}

bool isAudioTestNear(int64_t value, int64_t expected) { return value >= expected - 1 && value <= expected + 1; }

// One buffer a fake capture stream delivers: frames of the capture ramp from firstSample
struct AudioTestScriptedBuffer
{
	uint64_t firstSample= 0;
	int64_t timeUs= 0;
};

// What a test sees of a fake stream the recorder owns
struct AudioTestFeedState
{
	std::atomic<bool> bStarted= false;
	std::atomic<bool> bFinished= false;
};

// Plays a script of buffers to the listener from its own thread, as a device's capture thread would
class AudioTestCaptureStream : public IAudioCaptureStream
{
public:
	AudioTestCaptureStream(std::vector<AudioTestScriptedBuffer> script, bool bLoseDevice,
						   std::shared_ptr<AudioTestFeedState> feedState)
		: m_script(std::move(script))
		, m_feedState(std::move(feedState))
		, m_bLoseDevice(bLoseDevice)
	{
		m_format= makeAudioTestFormat(k_audioTestRate, 1, eAudioSampleKind::Int16);
	}

	~AudioTestCaptureStream() override { AudioTestCaptureStream::stop(); }

	const AudioStreamFormat& getFormat() const override { return m_format; }
	const std::string& getDeviceName() const override { return m_deviceName; }

	bool start(IAudioCaptureListener* listener) override
	{
		m_feedState->bStarted= true;
		m_thread= std::thread(
			[this, listener]()
			{
				for (const AudioTestScriptedBuffer& scripted : m_script)
				{
					const std::vector<int16_t> samples=
						makeAudioTestRamp(scripted.firstSample, k_audioTestBufferFrames);
					AudioCaptureBuffer buffer;
					buffer.frames= samples.data();
					buffer.frameCount= k_audioTestBufferFrames;
					buffer.firstSampleTimeUs= scripted.timeUs;
					listener->onAudioBuffer(buffer);
				}

				if (m_bLoseDevice)
				{
					m_bDeviceLost= true;
					listener->onAudioDeviceLost(m_script.empty() ? 0 : m_script.back().timeUs + k_audioTestBufferUs);
				}
				m_feedState->bFinished= true;
			});
		return true;
	}

	void stop() override
	{
		if (m_thread.joinable())
		{
			m_thread.join();
		}
	}

	bool isDeviceLost() const override { return m_bDeviceLost; }

private:
	std::vector<AudioTestScriptedBuffer> m_script;
	std::shared_ptr<AudioTestFeedState> m_feedState;
	AudioStreamFormat m_format;
	std::string m_deviceName= "Test Microphone";
	std::thread m_thread;
	bool m_bLoseDevice= false;
	std::atomic<bool> m_bDeviceLost= false;
};

// Evenly spaced buffers of the capture ramp, leaving out those from skipFirst up to skipEnd
std::vector<AudioTestScriptedBuffer> makeAudioTestScript(int64_t firstTimeUs, int bufferCount, int skipFirst= -1,
														 int skipEnd= -1)
{
	std::vector<AudioTestScriptedBuffer> script;
	for (int bufferIndex= 0; bufferIndex < bufferCount; ++bufferIndex)
	{
		if (bufferIndex >= skipFirst && bufferIndex < skipEnd)
			continue;

		AudioTestScriptedBuffer scripted;
		scripted.firstSample= static_cast<uint64_t>(bufferIndex) * k_audioTestBufferFrames;
		scripted.timeUs= firstTimeUs + bufferIndex * k_audioTestBufferUs;
		script.push_back(scripted);
	}
	return script;
}

bool waitForAudioTestFeed(const AudioTestFeedState& feedState)
{
	const std::chrono::steady_clock::time_point deadline= std::chrono::steady_clock::now() + std::chrono::seconds(10);
	while (!feedState.bFinished)
	{
		if (std::chrono::steady_clock::now() > deadline)
			return false;

		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	return true;
}

// The listener of a stream that delivers only when a test hands it buffers
struct AudioTestGatedState
{
	std::atomic<IAudioCaptureListener*> listener= nullptr;
};

// A started device whose buffers arrive on the test's own thread, when the test says
class AudioTestGatedStream : public IAudioCaptureStream
{
public:
	AudioTestGatedStream(std::shared_ptr<AudioTestGatedState> state)
		: m_state(std::move(state))
	{
		m_format= makeAudioTestFormat(k_audioTestRate, 1, eAudioSampleKind::Int16);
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
	std::shared_ptr<AudioTestGatedState> m_state;
	AudioStreamFormat m_format;
	std::string m_deviceName= "Gated Test Microphone";
};

// Hands buffers firstBuffer up to endBuffer of the capture ramp to the gated stream's listener, buffer n
// taken at captureStartUs + n buffer periods
void deliverAudioTestBuffers(const AudioTestGatedState& state, int64_t captureStartUs, int firstBuffer, int endBuffer)
{
	IAudioCaptureListener* listener= state.listener;
	if (listener == nullptr)
		return;

	for (int bufferIndex= firstBuffer; bufferIndex < endBuffer; ++bufferIndex)
	{
		const uint64_t firstSample= static_cast<uint64_t>(bufferIndex) * k_audioTestBufferFrames;
		const std::vector<int16_t> samples= makeAudioTestRamp(firstSample, k_audioTestBufferFrames);
		AudioCaptureBuffer buffer;
		buffer.frames= samples.data();
		buffer.frameCount= k_audioTestBufferFrames;
		buffer.firstSampleTimeUs= captureStartUs + bufferIndex * k_audioTestBufferUs;
		listener->onAudioBuffer(buffer);
	}
}

// The samples of a mono s16 stem, empty when the file is not one
std::vector<int16_t> readAudioTestStemSamples(const std::filesystem::path& path)
{
	const std::vector<uint8_t> bytes= readAudioTestFile(path);
	if (bytes.size() < 80 || !hasAudioTestFourCC(bytes, 72, "data"))
		return {};

	const size_t sampleCount= readAudioTestU32(bytes, 76) / 2;
	if (80 + sampleCount * 2 > bytes.size())
		return {};

	std::vector<int16_t> samples(sampleCount);
	std::memcpy(samples.data(), bytes.data() + 80, sampleCount * 2);
	return samples;
}

// The fake capture starts 200 ms (9600 frames) before plate zero at 1 s, and plate time ends at 2 s
constexpr int64_t k_audioTestCaptureStartUs= 800000;
constexpr int64_t k_audioTestPlateZeroUs= 1000000;
constexpr int64_t k_audioTestPlateEndUs= 2000000;
constexpr uint64_t k_audioTestPlateZeroSample= 9600;
} // namespace

//-- writer tests -----
static bool audio_stem_writer_test_plain_pcm()
{
	UNIT_TEST_BEGIN("mono s16 and odd-length s24 files carry plain PCM headers")

	const std::filesystem::path path= getAudioTestDirectory() / "mono_s16.wav";
	const std::vector<int16_t> samples= makeAudioTestRamp(0, 1000);

	AudioStemWriter writer;
	success&= UNIT_TEST_CHECK(writer.open(path, makeAudioTestFormat(48000, 1, eAudioSampleKind::Int16)));
	writer.appendFrames(samples.data(), samples.size());
	success&= UNIT_TEST_CHECK(writer.getFramesWritten() == 1000);
	success&= UNIT_TEST_CHECK(writer.close());

	const std::vector<uint8_t> bytes= readAudioTestFile(path);
	success&= UNIT_TEST_CHECK(bytes.size() == 2080);
	success&= UNIT_TEST_CHECK(hasAudioTestFourCC(bytes, 0, "RIFF"));
	success&= UNIT_TEST_CHECK(readAudioTestU32(bytes, 4) == 2072);
	success&= UNIT_TEST_CHECK(hasAudioTestFourCC(bytes, 8, "WAVE"));
	success&= UNIT_TEST_CHECK(hasAudioTestFourCC(bytes, 12, "JUNK"));
	success&= UNIT_TEST_CHECK(readAudioTestU32(bytes, 16) == 28);
	bool bJunkIsZero= true;
	for (size_t offset= 20; offset < 48 && offset < bytes.size(); ++offset)
	{
		bJunkIsZero&= bytes[offset] == 0;
	}
	success&= UNIT_TEST_CHECK(bJunkIsZero);
	success&= UNIT_TEST_CHECK(hasAudioTestFourCC(bytes, 48, "fmt "));
	success&= UNIT_TEST_CHECK(readAudioTestU32(bytes, 52) == 16);
	success&= UNIT_TEST_CHECK(readAudioTestU16(bytes, 56) == 1);
	success&= UNIT_TEST_CHECK(readAudioTestU16(bytes, 58) == 1);
	success&= UNIT_TEST_CHECK(readAudioTestU32(bytes, 60) == 48000);
	success&= UNIT_TEST_CHECK(readAudioTestU32(bytes, 64) == 96000);
	success&= UNIT_TEST_CHECK(readAudioTestU16(bytes, 68) == 2);
	success&= UNIT_TEST_CHECK(readAudioTestU16(bytes, 70) == 16);
	success&= UNIT_TEST_CHECK(hasAudioTestFourCC(bytes, 72, "data"));
	success&= UNIT_TEST_CHECK(readAudioTestU32(bytes, 76) == 2000);
	if (bytes.size() != 2080)
	{
		UNIT_TEST_COMPLETE()
	}

	bool bSamplesMatch= true;
	for (size_t sampleIndex= 0; sampleIndex < samples.size(); ++sampleIndex)
	{
		bSamplesMatch&= static_cast<int16_t>(readAudioTestU16(bytes, 80 + sampleIndex * 2)) == samples[sampleIndex];
	}
	success&= UNIT_TEST_CHECK(bSamplesMatch);

	// Three packed 24-bit frames are 9 data bytes, padded to an even chunk outside the data size
	const std::filesystem::path oddPath= getAudioTestDirectory() / "mono_s24_odd.wav";
	const uint8_t s24Frames[9]= {1, 2, 3, 4, 5, 6, 7, 8, 9};
	AudioStemWriter oddWriter;
	success&= UNIT_TEST_CHECK(oddWriter.open(oddPath, makeAudioTestFormat(48000, 1, eAudioSampleKind::Int24Packed)));
	oddWriter.appendFrames(s24Frames, 3);
	success&= UNIT_TEST_CHECK(oddWriter.close());

	const std::vector<uint8_t> oddBytes= readAudioTestFile(oddPath);
	success&= UNIT_TEST_CHECK(oddBytes.size() == 90);
	success&= UNIT_TEST_CHECK(readAudioTestU32(oddBytes, 4) == 82);
	success&= UNIT_TEST_CHECK(readAudioTestU16(oddBytes, 56) == 1);
	success&= UNIT_TEST_CHECK(readAudioTestU16(oddBytes, 68) == 3);
	success&= UNIT_TEST_CHECK(readAudioTestU16(oddBytes, 70) == 24);
	success&= UNIT_TEST_CHECK(readAudioTestU32(oddBytes, 76) == 9);
	success&= UNIT_TEST_CHECK(oddBytes.size() == 90 && oddBytes[80] == 1 && oddBytes[88] == 9 && oddBytes[89] == 0);

	UNIT_TEST_COMPLETE()
}

static bool audio_stem_writer_test_stereo_float()
{
	UNIT_TEST_BEGIN("stereo f32 file carries the IEEE float tag and a fact chunk")

	const std::filesystem::path path= getAudioTestDirectory() / "stereo_f32.wav";
	std::vector<float> samples(20);
	for (size_t sampleIndex= 0; sampleIndex < samples.size(); ++sampleIndex)
	{
		samples[sampleIndex]= 0.05f * static_cast<float>(sampleIndex) - 0.5f;
	}

	AudioStemWriter writer;
	success&= UNIT_TEST_CHECK(writer.open(path, makeAudioTestFormat(44100, 2, eAudioSampleKind::Float32)));
	writer.appendFrames(samples.data(), 10);
	success&= UNIT_TEST_CHECK(writer.close());

	const std::vector<uint8_t> bytes= readAudioTestFile(path);
	success&= UNIT_TEST_CHECK(bytes.size() == 174);
	success&= UNIT_TEST_CHECK(hasAudioTestFourCC(bytes, 0, "RIFF"));
	success&= UNIT_TEST_CHECK(readAudioTestU32(bytes, 4) == 166);
	success&= UNIT_TEST_CHECK(hasAudioTestFourCC(bytes, 48, "fmt "));
	success&= UNIT_TEST_CHECK(readAudioTestU32(bytes, 52) == 18);
	success&= UNIT_TEST_CHECK(readAudioTestU16(bytes, 56) == 3);
	success&= UNIT_TEST_CHECK(readAudioTestU16(bytes, 58) == 2);
	success&= UNIT_TEST_CHECK(readAudioTestU32(bytes, 60) == 44100);
	success&= UNIT_TEST_CHECK(readAudioTestU32(bytes, 64) == 44100 * 8);
	success&= UNIT_TEST_CHECK(readAudioTestU16(bytes, 68) == 8);
	success&= UNIT_TEST_CHECK(readAudioTestU16(bytes, 70) == 32);
	success&= UNIT_TEST_CHECK(readAudioTestU16(bytes, 72) == 0);
	success&= UNIT_TEST_CHECK(hasAudioTestFourCC(bytes, 74, "fact"));
	success&= UNIT_TEST_CHECK(readAudioTestU32(bytes, 78) == 4);
	success&= UNIT_TEST_CHECK(readAudioTestU32(bytes, 82) == 10);
	success&= UNIT_TEST_CHECK(hasAudioTestFourCC(bytes, 86, "data"));
	success&= UNIT_TEST_CHECK(readAudioTestU32(bytes, 90) == 80);
	if (bytes.size() != 174)
	{
		UNIT_TEST_COMPLETE()
	}

	bool bSamplesMatch= true;
	for (size_t sampleIndex= 0; sampleIndex < samples.size(); ++sampleIndex)
	{
		uint32_t expectedBits= 0;
		std::memcpy(&expectedBits, &samples[sampleIndex], sizeof(expectedBits));
		bSamplesMatch&= readAudioTestU32(bytes, 94 + sampleIndex * 4) == expectedBits;
	}
	success&= UNIT_TEST_CHECK(bSamplesMatch);

	UNIT_TEST_COMPLETE()
}

static bool audio_stem_writer_test_extensible()
{
	UNIT_TEST_BEGIN("six channels and a masked stereo stream use WAVE_FORMAT_EXTENSIBLE")

	const std::filesystem::path path= getAudioTestDirectory() / "six_s24.wav";
	const std::vector<uint8_t> frame(18, 0x11);

	AudioStemWriter writer;
	success&= UNIT_TEST_CHECK(writer.open(path, makeAudioTestFormat(48000, 6, eAudioSampleKind::Int24Packed, 0x3F)));
	writer.appendFrames(frame.data(), 1);
	success&= UNIT_TEST_CHECK(writer.close());

	const std::vector<uint8_t> bytes= readAudioTestFile(path);
	success&= UNIT_TEST_CHECK(bytes.size() == 122);
	success&= UNIT_TEST_CHECK(readAudioTestU32(bytes, 4) == 114);
	success&= UNIT_TEST_CHECK(hasAudioTestFourCC(bytes, 48, "fmt "));
	success&= UNIT_TEST_CHECK(readAudioTestU32(bytes, 52) == 40);
	success&= UNIT_TEST_CHECK(readAudioTestU16(bytes, 56) == 0xFFFE);
	success&= UNIT_TEST_CHECK(readAudioTestU16(bytes, 58) == 6);
	success&= UNIT_TEST_CHECK(readAudioTestU32(bytes, 60) == 48000);
	success&= UNIT_TEST_CHECK(readAudioTestU32(bytes, 64) == 48000 * 18);
	success&= UNIT_TEST_CHECK(readAudioTestU16(bytes, 68) == 18);
	success&= UNIT_TEST_CHECK(readAudioTestU16(bytes, 70) == 24);
	success&= UNIT_TEST_CHECK(readAudioTestU16(bytes, 72) == 22);
	success&= UNIT_TEST_CHECK(readAudioTestU16(bytes, 74) == 24);
	success&= UNIT_TEST_CHECK(readAudioTestU32(bytes, 76) == 0x3F);

	// KSDATAFORMAT_SUBTYPE_PCM
	const uint8_t pcmGuid[16]= {0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00,
								0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71};
	bool bGuidMatches= bytes.size() >= 96;
	for (size_t byteIndex= 0; bGuidMatches && byteIndex < 16; ++byteIndex)
	{
		bGuidMatches&= bytes[80 + byteIndex] == pcmGuid[byteIndex];
	}
	success&= UNIT_TEST_CHECK(bGuidMatches);
	success&= UNIT_TEST_CHECK(hasAudioTestFourCC(bytes, 96, "data"));
	success&= UNIT_TEST_CHECK(readAudioTestU32(bytes, 100) == 18);

	// A channel mask alone asks for the extensible header, with the float subformat for f32
	const std::filesystem::path maskedPath= getAudioTestDirectory() / "masked_stereo_f32.wav";
	const float stereoFrame[2]= {0.25f, -0.25f};
	AudioStemWriter maskedWriter;
	success&=
		UNIT_TEST_CHECK(maskedWriter.open(maskedPath, makeAudioTestFormat(48000, 2, eAudioSampleKind::Float32, 0x3)));
	maskedWriter.appendFrames(stereoFrame, 1);
	success&= UNIT_TEST_CHECK(maskedWriter.close());

	const std::vector<uint8_t> maskedBytes= readAudioTestFile(maskedPath);
	success&= UNIT_TEST_CHECK(readAudioTestU16(maskedBytes, 56) == 0xFFFE);
	success&= UNIT_TEST_CHECK(readAudioTestU32(maskedBytes, 76) == 0x3);
	success&= UNIT_TEST_CHECK(readAudioTestU16(maskedBytes, 80) == 3);
	success&= UNIT_TEST_CHECK(hasAudioTestFourCC(maskedBytes, 96, "fact"));
	success&= UNIT_TEST_CHECK(readAudioTestU32(maskedBytes, 104) == 1);
	success&= UNIT_TEST_CHECK(hasAudioTestFourCC(maskedBytes, 108, "data"));
	success&= UNIT_TEST_CHECK(maskedBytes.size() == 124 && readAudioTestU32(maskedBytes, 4) == 116);

	UNIT_TEST_COMPLETE()
}

static bool audio_stem_writer_test_rf64()
{
	UNIT_TEST_BEGIN("a file past the size limit is rewritten as RF64")

	const std::filesystem::path path= getAudioTestDirectory() / "forced_rf64.wav";
	const std::vector<int16_t> samples= makeAudioTestRamp(0, 100);

	// 100 mono s16 frames make a RIFF size of 272
	AudioStemWriter writer(100);
	success&= UNIT_TEST_CHECK(writer.open(path, makeAudioTestFormat(48000, 1, eAudioSampleKind::Int16)));
	writer.appendFrames(samples.data(), samples.size());
	success&= UNIT_TEST_CHECK(writer.close());

	const std::vector<uint8_t> bytes= readAudioTestFile(path);
	success&= UNIT_TEST_CHECK(bytes.size() == 280);
	success&= UNIT_TEST_CHECK(hasAudioTestFourCC(bytes, 0, "RF64"));
	success&= UNIT_TEST_CHECK(readAudioTestU32(bytes, 4) == 0xFFFFFFFFu);
	success&= UNIT_TEST_CHECK(hasAudioTestFourCC(bytes, 8, "WAVE"));
	success&= UNIT_TEST_CHECK(hasAudioTestFourCC(bytes, 12, "ds64"));
	success&= UNIT_TEST_CHECK(readAudioTestU32(bytes, 16) == 28);
	success&= UNIT_TEST_CHECK(readAudioTestU64(bytes, 20) == 272);
	success&= UNIT_TEST_CHECK(readAudioTestU64(bytes, 28) == 200);
	success&= UNIT_TEST_CHECK(readAudioTestU64(bytes, 36) == 100);
	success&= UNIT_TEST_CHECK(readAudioTestU32(bytes, 44) == 0);
	success&= UNIT_TEST_CHECK(hasAudioTestFourCC(bytes, 48, "fmt "));
	success&= UNIT_TEST_CHECK(hasAudioTestFourCC(bytes, 72, "data"));
	success&= UNIT_TEST_CHECK(readAudioTestU32(bytes, 76) == 0xFFFFFFFFu);
	success&= UNIT_TEST_CHECK(static_cast<int16_t>(readAudioTestU16(bytes, 80)) == samples[0]);

	// A RIFF size equal to the limit still fits
	const std::filesystem::path fitPath= getAudioTestDirectory() / "fits_riff.wav";
	AudioStemWriter fitWriter(272);
	success&= UNIT_TEST_CHECK(fitWriter.open(fitPath, makeAudioTestFormat(48000, 1, eAudioSampleKind::Int16)));
	fitWriter.appendFrames(samples.data(), samples.size());
	success&= UNIT_TEST_CHECK(fitWriter.close());

	const std::vector<uint8_t> fitBytes= readAudioTestFile(fitPath);
	success&= UNIT_TEST_CHECK(hasAudioTestFourCC(fitBytes, 0, "RIFF"));
	success&= UNIT_TEST_CHECK(readAudioTestU32(fitBytes, 4) == 272);
	success&= UNIT_TEST_CHECK(hasAudioTestFourCC(fitBytes, 12, "JUNK"));

	// Under RF64 a float file's fact chunk defers its frame count to ds64
	const std::filesystem::path floatPath= getAudioTestDirectory() / "forced_rf64_f32.wav";
	const std::vector<float> floatSamples(100, 0.5f);
	AudioStemWriter floatWriter(100);
	success&= UNIT_TEST_CHECK(floatWriter.open(floatPath, makeAudioTestFormat(48000, 1, eAudioSampleKind::Float32)));
	floatWriter.appendFrames(floatSamples.data(), floatSamples.size());
	success&= UNIT_TEST_CHECK(floatWriter.close());

	const std::vector<uint8_t> floatBytes= readAudioTestFile(floatPath);
	success&= UNIT_TEST_CHECK(floatBytes.size() == 494);
	success&= UNIT_TEST_CHECK(hasAudioTestFourCC(floatBytes, 0, "RF64"));
	success&= UNIT_TEST_CHECK(readAudioTestU64(floatBytes, 20) == 486);
	success&= UNIT_TEST_CHECK(readAudioTestU64(floatBytes, 36) == 100);
	success&= UNIT_TEST_CHECK(hasAudioTestFourCC(floatBytes, 74, "fact"));
	success&= UNIT_TEST_CHECK(readAudioTestU32(floatBytes, 82) == 0xFFFFFFFFu);
	success&= UNIT_TEST_CHECK(hasAudioTestFourCC(floatBytes, 86, "data"));
	success&= UNIT_TEST_CHECK(readAudioTestU32(floatBytes, 90) == 0xFFFFFFFFu);

	UNIT_TEST_COMPLETE()
}

static bool audio_stem_writer_test_silence()
{
	UNIT_TEST_BEGIN("appendSilence writes zero frames between real ones")

	const std::filesystem::path path= getAudioTestDirectory() / "silence_s16.wav";
	const int16_t head[8]= {1, -1, 2, -2, 3, -3, 4, -4};
	const int16_t tail[4]= {5, -5, 6, -6};
	const uint64_t silenceFrames= 70000;

	AudioStemWriter writer;
	success&= UNIT_TEST_CHECK(writer.open(path, makeAudioTestFormat(48000, 2, eAudioSampleKind::Int16)));
	writer.appendFrames(head, 4);
	writer.appendSilence(silenceFrames);
	writer.appendFrames(tail, 2);
	success&= UNIT_TEST_CHECK(writer.getFramesWritten() == 4 + silenceFrames + 2);
	success&= UNIT_TEST_CHECK(writer.close());

	const std::vector<uint8_t> bytes= readAudioTestFile(path);
	const size_t dataBytes= static_cast<size_t>((4 + silenceFrames + 2) * 4);
	success&= UNIT_TEST_CHECK(bytes.size() == 80 + dataBytes);
	success&= UNIT_TEST_CHECK(readAudioTestU32(bytes, 76) == dataBytes);
	if (bytes.size() != 80 + dataBytes)
	{
		UNIT_TEST_COMPLETE()
	}

	bool bHeadMatches= true;
	for (size_t sampleIndex= 0; sampleIndex < 8; ++sampleIndex)
	{
		bHeadMatches&= static_cast<int16_t>(readAudioTestU16(bytes, 80 + sampleIndex * 2)) == head[sampleIndex];
	}
	success&= UNIT_TEST_CHECK(bHeadMatches);

	bool bSilenceIsZero= true;
	const size_t silenceStart= 80 + 16;
	for (size_t offset= silenceStart; offset < silenceStart + silenceFrames * 4; ++offset)
	{
		bSilenceIsZero&= bytes[offset] == 0;
	}
	success&= UNIT_TEST_CHECK(bSilenceIsZero);

	bool bTailMatches= true;
	const size_t tailStart= silenceStart + static_cast<size_t>(silenceFrames) * 4;
	for (size_t sampleIndex= 0; sampleIndex < 4; ++sampleIndex)
	{
		bTailMatches&= static_cast<int16_t>(readAudioTestU16(bytes, tailStart + sampleIndex * 2)) == tail[sampleIndex];
	}
	success&= UNIT_TEST_CHECK(bTailMatches);

	UNIT_TEST_COMPLETE()
}

static bool audio_stem_writer_test_unopenable_path()
{
	UNIT_TEST_BEGIN("a write to an unopenable path reports failure")

	const std::filesystem::path path= getAudioTestDirectory() / "no_such_folder" / "stem.wav";
	const int16_t samples[2]= {1, 2};

	AudioStemWriter writer;
	success&= UNIT_TEST_CHECK(!writer.open(path, makeAudioTestFormat(48000, 1, eAudioSampleKind::Int16)));
	writer.appendFrames(samples, 2);
	success&= UNIT_TEST_CHECK(writer.hasFailed());
	success&= UNIT_TEST_CHECK(writer.getFramesWritten() == 0);
	success&= UNIT_TEST_CHECK(!writer.close());

	std::error_code ec;
	success&= UNIT_TEST_CHECK(!std::filesystem::exists(path, ec));

	UNIT_TEST_COMPLETE()
}

//-- aligner tests -----
static bool audio_stem_aligner_test_trim()
{
	UNIT_TEST_BEGIN("frames before plate zero are cut")

	const AudioStreamFormat format= makeAudioTestFormat(k_audioTestRate, 1, eAudioSampleKind::Int16);
	AudioTestSink sink;
	AudioStemAligner aligner(format, &sink);

	// The capture starts 25 ms (1200 frames) before plate zero
	const int64_t plateZeroUs= 1000000;
	aligner.setPlateZero(plateZeroUs);
	pushAudioTestBuffers(aligner, 0, plateZeroUs - 25000, 10);
	aligner.finish(plateZeroUs - 25000 + 10 * k_audioTestBufferUs);

	success&= UNIT_TEST_CHECK(aligner.getFramesEmitted() == 3600);
	success&= UNIT_TEST_CHECK(sink.m_samples.size() == 3600);
	success&= UNIT_TEST_CHECK(sink.m_silenceFrames == 0);
	success&= UNIT_TEST_CHECK(!sink.m_samples.empty() && sink.m_samples.front() == audioTestRampValue(1200));
	success&= UNIT_TEST_CHECK(!sink.m_samples.empty() && sink.m_samples.back() == audioTestRampValue(4799));
	success&= UNIT_TEST_CHECK(hasAudioTestAnchor(aligner.getAnchors(), 0, plateZeroUs));

	UNIT_TEST_COMPLETE()
}

static bool audio_stem_aligner_test_late_start()
{
	UNIT_TEST_BEGIN("a stream that starts late is padded from plate zero")

	const AudioStreamFormat format= makeAudioTestFormat(k_audioTestRate, 1, eAudioSampleKind::Int16);
	AudioTestSink sink;
	AudioStemAligner aligner(format, &sink);

	const int64_t plateZeroUs= 1000000;
	aligner.setPlateZero(plateZeroUs);
	pushAudioTestBuffers(aligner, 0, plateZeroUs + 30000, 10);
	aligner.finish(plateZeroUs + 30000 + 10 * k_audioTestBufferUs);

	// 30 ms is 1440 frames of silence ahead of the first sample
	success&= UNIT_TEST_CHECK(sink.m_silenceFrames == 1440);
	success&= UNIT_TEST_CHECK(sink.m_samples.size() == 1440 + 4800);
	if (sink.m_samples.size() != 1440 + 4800)
	{
		UNIT_TEST_COMPLETE()
	}

	success&= UNIT_TEST_CHECK(sink.m_samples[1439] == 0);
	success&= UNIT_TEST_CHECK(sink.m_samples[1440] == audioTestRampValue(0));
	success&= UNIT_TEST_CHECK(hasAudioTestAnchor(aligner.getAnchors(), 0, plateZeroUs));
	success&= UNIT_TEST_CHECK(hasAudioTestAnchor(aligner.getAnchors(), 1440, plateZeroUs + 30000));

	UNIT_TEST_COMPLETE()
}

static bool audio_stem_aligner_test_late_plate_zero()
{
	UNIT_TEST_BEGIN("plate zero arriving after buffers aligns the held pre-roll")

	const AudioStreamFormat format= makeAudioTestFormat(k_audioTestRate, 1, eAudioSampleKind::Int16);
	AudioTestSink sink;
	AudioStemAligner aligner(format, &sink);

	// One second of capture before plate zero is known, then half a second more
	pushAudioTestBuffers(aligner, 0, 0, 100);
	success&= UNIT_TEST_CHECK(sink.m_samples.empty());
	aligner.setPlateZero(500000);
	pushAudioTestBuffers(aligner, 48000, 1000000, 50);
	aligner.finish(1500000);

	success&= UNIT_TEST_CHECK(sink.m_samples.size() == 48000);
	success&= UNIT_TEST_CHECK(sink.m_silenceFrames == 0);
	success&= UNIT_TEST_CHECK(!sink.m_samples.empty() && sink.m_samples.front() == audioTestRampValue(24000));
	success&= UNIT_TEST_CHECK(!sink.m_samples.empty() && sink.m_samples.back() == audioTestRampValue(71999));
	// Frame 0 only, since the second whole second of output was never reached
	success&= UNIT_TEST_CHECK(aligner.getAnchors().size() == 1);
	success&= UNIT_TEST_CHECK(hasAudioTestAnchor(aligner.getAnchors(), 0, 500000));

	UNIT_TEST_COMPLETE()
}

static bool audio_stem_aligner_test_pre_roll_overflow()
{
	UNIT_TEST_BEGIN("a pre-roll overflow keeps the newest frames")

	const AudioStreamFormat format= makeAudioTestFormat(k_audioTestRate, 1, eAudioSampleKind::Int16);
	AudioTestSink sink;
	AudioStemAligner aligner(format, &sink);

	// Seven seconds against the 5 s pre-roll: the first two seconds are dropped
	pushAudioTestBuffers(aligner, 0, 0, 700);
	aligner.setPlateZero(0);
	aligner.finish(7000000);

	success&= UNIT_TEST_CHECK(sink.m_samples.size() == 7 * 48000);
	success&= UNIT_TEST_CHECK(sink.m_silenceFrames == 2 * 48000);
	if (sink.m_samples.size() != 7 * 48000)
	{
		UNIT_TEST_COMPLETE()
	}

	success&= UNIT_TEST_CHECK(sink.m_samples[2 * 48000 - 1] == 0);
	success&= UNIT_TEST_CHECK(sink.m_samples[2 * 48000] == audioTestRampValue(2 * 48000));
	success&= UNIT_TEST_CHECK(sink.m_samples.back() == audioTestRampValue(7 * 48000 - 1));

	UNIT_TEST_COMPLETE()
}

static bool audio_stem_aligner_test_gap()
{
	UNIT_TEST_BEGIN("a 500 ms gap inserts exactly the missing frames and anchors after them")

	const AudioStreamFormat format= makeAudioTestFormat(k_audioTestRate, 1, eAudioSampleKind::Int16);
	AudioTestSink sink;
	AudioStemAligner aligner(format, &sink);

	aligner.setPlateZero(0);
	pushAudioTestBuffers(aligner, 0, 0, 100);
	pushAudioTestBuffers(aligner, 48000, 1500000, 50);
	aligner.finish(2000000);

	success&= UNIT_TEST_CHECK(sink.m_silenceFrames == 24000);
	success&= UNIT_TEST_CHECK(sink.m_samples.size() == 96000);
	if (sink.m_samples.size() != 96000)
	{
		UNIT_TEST_COMPLETE()
	}

	success&= UNIT_TEST_CHECK(sink.m_samples[47999] == audioTestRampValue(47999));
	success&= UNIT_TEST_CHECK(sink.m_samples[48000] == 0 && sink.m_samples[71999] == 0);
	success&= UNIT_TEST_CHECK(sink.m_samples[72000] == audioTestRampValue(48000));

	const std::vector<AudioStemAnchor>& anchors= aligner.getAnchors();
	success&= UNIT_TEST_CHECK(anchors.size() == 3);
	success&= UNIT_TEST_CHECK(hasAudioTestAnchor(anchors, 0, 0));
	success&= UNIT_TEST_CHECK(hasAudioTestAnchor(anchors, 48000, 1000000));
	success&= UNIT_TEST_CHECK(hasAudioTestAnchor(anchors, 72000, 1500000));

	// A discontinuity fills even a gap under the threshold: 5 ms is 240 frames
	AudioTestSink flaggedSink;
	AudioStemAligner flaggedAligner(format, &flaggedSink);
	flaggedAligner.setPlateZero(0);
	pushAudioTestBuffers(flaggedAligner, 0, 0, 10);
	pushAudioTestBuffers(flaggedAligner, 4800, 105000, 10, true);
	flaggedAligner.finish(205000);

	success&= UNIT_TEST_CHECK(flaggedSink.m_silenceFrames == 240);
	success&= UNIT_TEST_CHECK(flaggedSink.m_samples.size() == 9600 + 240);
	success&= UNIT_TEST_CHECK(hasAudioTestAnchor(flaggedAligner.getAnchors(), 4800 + 240, 105000));

	UNIT_TEST_COMPLETE()
}

static bool audio_stem_aligner_test_drift()
{
	UNIT_TEST_BEGIN("50 ppm drift over 60 s inserts nothing and loses nothing")

	const AudioStreamFormat format= makeAudioTestFormat(k_audioTestRate, 1, eAudioSampleKind::Int16);
	const int bufferCount= 6000;
	const std::vector<int16_t> samples= makeAudioTestRamp(0, k_audioTestBufferFrames);

	// A device clock 50 ppm fast, then one 50 ppm slow, against the steady clock
	const double driftRates[2]= {1.0 + 50e-6, 1.0 - 50e-6};
	for (const double driftRate : driftRates)
	{
		AudioTestSink sink;
		AudioStemAligner aligner(format, &sink);
		aligner.setPlateZero(0);
		for (int bufferIndex= 0; bufferIndex < bufferCount; ++bufferIndex)
		{
			const int64_t timeUs= std::llround(static_cast<double>(bufferIndex) * k_audioTestBufferUs * driftRate);
			aligner.pushBuffer(samples.data(), k_audioTestBufferFrames, timeUs, false);
		}
		aligner.finish(std::llround(static_cast<double>(bufferCount) * k_audioTestBufferUs * driftRate));

		success&= UNIT_TEST_CHECK(sink.m_silenceFrames == 0);
		success&= UNIT_TEST_CHECK(sink.m_samples.size() == bufferCount * k_audioTestBufferFrames);
		success&= UNIT_TEST_CHECK(aligner.getEarlyBufferCount() == 0);
		// An anchor for frame 0 and each whole second after it, timed by the device clock
		success&= UNIT_TEST_CHECK(aligner.getAnchors().size() == 60);
		success&= UNIT_TEST_CHECK(
			!aligner.getAnchors().empty()
			&& isAudioTestNear(aligner.getAnchors().back().timeUs, std::llround(59.0 * 1000000.0 * driftRate)));
	}

	UNIT_TEST_COMPLETE()
}

static bool audio_stem_aligner_test_finish()
{
	UNIT_TEST_BEGIN("finish cuts frames past the end and pads a stream that ended early")

	const AudioStreamFormat format= makeAudioTestFormat(k_audioTestRate, 1, eAudioSampleKind::Int16);

	AudioTestSink trimSink;
	AudioStemAligner trimAligner(format, &trimSink);
	trimAligner.setPlateZero(0);
	pushAudioTestBuffers(trimAligner, 0, 0, 200);
	trimAligner.finish(1500000);

	success&= UNIT_TEST_CHECK(trimAligner.getFramesEmitted() == 72000);
	success&= UNIT_TEST_CHECK(trimSink.m_samples.size() == 72000);
	success&= UNIT_TEST_CHECK(trimSink.m_silenceFrames == 0);
	success&= UNIT_TEST_CHECK(!trimSink.m_samples.empty() && trimSink.m_samples.back() == audioTestRampValue(71999));
	success&= UNIT_TEST_CHECK(trimAligner.getAnchors().size() == 2);

	AudioTestSink padSink;
	AudioStemAligner padAligner(format, &padSink);
	padAligner.setPlateZero(0);
	pushAudioTestBuffers(padAligner, 0, 0, 100);
	padAligner.finish(1500000);

	success&= UNIT_TEST_CHECK(padSink.m_samples.size() == 72000);
	success&= UNIT_TEST_CHECK(padSink.m_silenceFrames == 24000);
	success&= UNIT_TEST_CHECK(padSink.m_samples.size() == 72000 && padSink.m_samples[47999] == audioTestRampValue(47999)
							  && padSink.m_samples[48000] == 0 && padSink.m_samples.back() == 0);
	success&= UNIT_TEST_CHECK(hasAudioTestAnchor(padAligner.getAnchors(), 48000, 1000000));

	// Buffers after finish are ignored
	pushAudioTestBuffers(padAligner, 48000, 1000000, 10);
	success&= UNIT_TEST_CHECK(padSink.m_samples.size() == 72000);

	UNIT_TEST_COMPLETE()
}

static bool audio_stem_aligner_test_early_buffer()
{
	UNIT_TEST_BEGIN("an early buffer is counted, kept and re-anchors the expected time")

	const AudioStreamFormat format= makeAudioTestFormat(k_audioTestRate, 1, eAudioSampleKind::Int16);
	AudioTestSink sink;
	AudioStemAligner aligner(format, &sink);

	aligner.setPlateZero(0);
	pushAudioTestBuffers(aligner, 0, 0, 50);
	// Expected at 500 ms, stamped 100 ms earlier, and the clock carries on from the step
	pushAudioTestBuffers(aligner, 24000, 400000, 10);
	aligner.finish(500000);

	success&= UNIT_TEST_CHECK(aligner.getEarlyBufferCount() == 1);
	success&= UNIT_TEST_CHECK(sink.m_silenceFrames == 0);
	success&= UNIT_TEST_CHECK(sink.m_samples.size() == 28800);
	success&= UNIT_TEST_CHECK(!sink.m_samples.empty() && sink.m_samples.back() == audioTestRampValue(28799));
	success&= UNIT_TEST_CHECK(hasAudioTestAnchor(aligner.getAnchors(), 24000, 400000));

	UNIT_TEST_COMPLETE()
}

//-- recorder tests -----
// True when every sample of a stem is the capture ramp from firstSample on
bool isAudioTestRampFrom(const std::vector<int16_t>& samples, uint64_t firstSample)
{
	for (size_t sampleIndex= 0; sampleIndex < samples.size(); ++sampleIndex)
	{
		if (samples[sampleIndex] != audioTestRampValue(firstSample + sampleIndex))
			return false;
	}
	return true;
}

static bool audio_stem_recorder_test_aligned()
{
	UNIT_TEST_BEGIN("a segment's stem starts at its plate zero and runs to its end")

	const std::filesystem::path path= getAudioTestDirectory() / "recorder_aligned.wav";
	std::shared_ptr<AudioTestFeedState> feedState= std::make_shared<AudioTestFeedState>();
	std::unique_ptr<AudioTestCaptureStream> stream=
		std::make_unique<AudioTestCaptureStream>(makeAudioTestScript(k_audioTestCaptureStartUs, 130), false, feedState);

	AudioStemRecorder recorder;
	std::string error;
	success&= UNIT_TEST_CHECK(recorder.open(std::move(stream), error));
	success&= UNIT_TEST_CHECK(recorder.isOpen());
	success&= UNIT_TEST_CHECK(recorder.getFormat().sampleRate == k_audioTestRate);
	success&= UNIT_TEST_CHECK(recorder.getDeviceName() == "Test Microphone");
	const int segmentId= recorder.beginSegment(path, k_audioTestPlateZeroUs, error);
	success&= UNIT_TEST_CHECK(segmentId != AudioStemRecorder::k_invalidSegmentId);
	success&= UNIT_TEST_CHECK(waitForAudioTestFeed(*feedState));

	const AudioStemRecorderResult result= recorder.endSegment(segmentId, k_audioTestPlateEndUs);
	// Capture goes on past a segment's end
	success&= UNIT_TEST_CHECK(recorder.isOpen());
	recorder.close();
	success&= UNIT_TEST_CHECK(!recorder.isOpen());
	success&= UNIT_TEST_CHECK(result.bSuccess);
	success&= UNIT_TEST_CHECK(result.deviceName == "Test Microphone");
	success&= UNIT_TEST_CHECK(result.format.sampleKind == eAudioSampleKind::Int16);
	success&= UNIT_TEST_CHECK(result.frameCount == 48000);
	success&= UNIT_TEST_CHECK(result.silenceFramesInserted == 0);
	success&= UNIT_TEST_CHECK(result.buffersDropped == 0);
	success&= UNIT_TEST_CHECK(!result.bDeviceLost);
	success&= UNIT_TEST_CHECK(hasAudioTestAnchor(result.steadyAnchors, 0, k_audioTestPlateZeroUs));

	const std::vector<int16_t> samples= readAudioTestStemSamples(path);
	success&= UNIT_TEST_CHECK(samples.size() == 48000);
	success&= UNIT_TEST_CHECK(isAudioTestRampFrom(samples, k_audioTestPlateZeroSample));

	UNIT_TEST_COMPLETE()
}

static bool audio_stem_recorder_test_dropped_stretch()
{
	UNIT_TEST_BEGIN("a stretch of missing buffers is filled with silence")

	// Buffers 50 to 59, 1.3 s to 1.4 s on the steady clock, never arrive
	const std::filesystem::path path= getAudioTestDirectory() / "recorder_dropped.wav";
	std::shared_ptr<AudioTestFeedState> feedState= std::make_shared<AudioTestFeedState>();
	std::unique_ptr<AudioTestCaptureStream> stream= std::make_unique<AudioTestCaptureStream>(
		makeAudioTestScript(k_audioTestCaptureStartUs, 130, 50, 60), false, feedState);

	AudioStemRecorder recorder;
	std::string error;
	success&= UNIT_TEST_CHECK(recorder.open(std::move(stream), error));
	const int segmentId= recorder.beginSegment(path, k_audioTestPlateZeroUs, error);
	success&= UNIT_TEST_CHECK(waitForAudioTestFeed(*feedState));

	const AudioStemRecorderResult result= recorder.endSegment(segmentId, k_audioTestPlateEndUs);
	success&= UNIT_TEST_CHECK(result.bSuccess);
	success&= UNIT_TEST_CHECK(result.frameCount == 48000);
	success&= UNIT_TEST_CHECK(result.silenceFramesInserted == 4800);
	success&= UNIT_TEST_CHECK(hasAudioTestAnchor(result.steadyAnchors, 19200, 1400000));

	const std::vector<int16_t> samples= readAudioTestStemSamples(path);
	success&= UNIT_TEST_CHECK(samples.size() == 48000);
	if (samples.size() != 48000)
	{
		UNIT_TEST_COMPLETE()
	}

	success&= UNIT_TEST_CHECK(samples[14399] == audioTestRampValue(k_audioTestPlateZeroSample + 14399));
	success&= UNIT_TEST_CHECK(samples[14400] == 0 && samples[19199] == 0);
	success&= UNIT_TEST_CHECK(samples[19200] == audioTestRampValue(60 * k_audioTestBufferFrames));
	success&= UNIT_TEST_CHECK(samples.back() == audioTestRampValue(k_audioTestPlateZeroSample + 47999));

	UNIT_TEST_COMPLETE()
}

static bool audio_stem_recorder_test_device_lost()
{
	UNIT_TEST_BEGIN("a lost device pads the open segment with silence to its end, and a later segment is silence")

	// The device goes away at 1.5 s, half way through the first segment
	const std::filesystem::path path= getAudioTestDirectory() / "recorder_lost.wav";
	const std::filesystem::path laterPath= getAudioTestDirectory() / "recorder_lost_later.wav";
	std::shared_ptr<AudioTestFeedState> feedState= std::make_shared<AudioTestFeedState>();
	std::unique_ptr<AudioTestCaptureStream> stream=
		std::make_unique<AudioTestCaptureStream>(makeAudioTestScript(k_audioTestCaptureStartUs, 70), true, feedState);

	AudioStemRecorder recorder;
	std::string error;
	success&= UNIT_TEST_CHECK(recorder.open(std::move(stream), error));
	const int segmentId= recorder.beginSegment(path, k_audioTestPlateZeroUs, error);
	success&= UNIT_TEST_CHECK(waitForAudioTestFeed(*feedState));
	success&= UNIT_TEST_CHECK(recorder.isDeviceLost());

	const AudioStemRecorderResult result= recorder.endSegment(segmentId, k_audioTestPlateEndUs);
	success&= UNIT_TEST_CHECK(result.bSuccess);
	success&= UNIT_TEST_CHECK(result.bDeviceLost);
	success&= UNIT_TEST_CHECK(result.frameCount == 48000);
	success&= UNIT_TEST_CHECK(result.silenceFramesInserted == 24000);

	const std::vector<int16_t> samples= readAudioTestStemSamples(path);
	success&= UNIT_TEST_CHECK(samples.size() == 48000);
	success&= UNIT_TEST_CHECK(samples.size() == 48000
							  && samples[23999] == audioTestRampValue(k_audioTestPlateZeroSample + 23999)
							  && samples[24000] == 0 && samples.back() == 0);

	// Half a second from 2 s, after the device went away
	const int laterSegmentId= recorder.beginSegment(laterPath, k_audioTestPlateEndUs, error);
	const AudioStemRecorderResult laterResult= recorder.endSegment(laterSegmentId, k_audioTestPlateEndUs + 500000);
	success&= UNIT_TEST_CHECK(laterResult.bSuccess);
	success&= UNIT_TEST_CHECK(laterResult.bDeviceLost);
	success&= UNIT_TEST_CHECK(laterResult.frameCount == 24000);
	success&= UNIT_TEST_CHECK(laterResult.silenceFramesInserted == 24000);

	UNIT_TEST_COMPLETE()
}

static bool audio_stem_recorder_test_no_file()
{
	UNIT_TEST_BEGIN("a segment not ended before close, and a closed recorder, leave no file")

	const std::filesystem::path closedPath= getAudioTestDirectory() / "recorder_closed.wav";
	std::shared_ptr<AudioTestFeedState> feedState= std::make_shared<AudioTestFeedState>();
	AudioStemRecorder recorder;
	std::string error;
	success&= UNIT_TEST_CHECK(recorder.open(
		std::make_unique<AudioTestCaptureStream>(makeAudioTestScript(k_audioTestCaptureStartUs, 130), false, feedState),
		error));
	const int segmentId= recorder.beginSegment(closedPath, k_audioTestPlateZeroUs, error);
	success&= UNIT_TEST_CHECK(segmentId != AudioStemRecorder::k_invalidSegmentId);
	success&= UNIT_TEST_CHECK(waitForAudioTestFeed(*feedState));
	recorder.close();
	success&= UNIT_TEST_CHECK(!recorder.isOpen());

	std::error_code ec;
	success&= UNIT_TEST_CHECK(!std::filesystem::exists(closedPath, ec));
	// The dropped segment's ending reports nothing written
	const AudioStemRecorderResult result= recorder.endSegment(segmentId, k_audioTestPlateEndUs);
	success&= UNIT_TEST_CHECK(!result.bSuccess);
	success&= UNIT_TEST_CHECK(result.frameCount == 0);

	// A closed recorder begins no segment
	const std::filesystem::path laterPath= getAudioTestDirectory() / "recorder_after_close.wav";
	success&= UNIT_TEST_CHECK(recorder.beginSegment(laterPath, k_audioTestPlateZeroUs, error)
							  == AudioStemRecorder::k_invalidSegmentId);
	success&= UNIT_TEST_CHECK(!error.empty());
	success&= UNIT_TEST_CHECK(!std::filesystem::exists(laterPath, ec));

	UNIT_TEST_COMPLETE()
}

static bool audio_stem_recorder_test_unopenable_path()
{
	UNIT_TEST_BEGIN("an unopenable stem path fails the segment and leaves the recorder capturing")

	const std::filesystem::path path= getAudioTestDirectory() / "no_such_folder" / "recorder.wav";
	std::shared_ptr<AudioTestFeedState> feedState= std::make_shared<AudioTestFeedState>();

	AudioStemRecorder recorder;
	std::string error;
	success&= UNIT_TEST_CHECK(recorder.open(
		std::make_unique<AudioTestCaptureStream>(makeAudioTestScript(k_audioTestCaptureStartUs, 10), false, feedState),
		error));
	success&= UNIT_TEST_CHECK(recorder.beginSegment(path, k_audioTestPlateZeroUs, error)
							  == AudioStemRecorder::k_invalidSegmentId);
	success&= UNIT_TEST_CHECK(!error.empty());
	success&= UNIT_TEST_CHECK(recorder.isOpen());
	recorder.close();

	std::error_code ec;
	success&= UNIT_TEST_CHECK(!std::filesystem::exists(path, ec));

	UNIT_TEST_COMPLETE()
}

static bool audio_stem_recorder_test_back_to_back_segments()
{
	UNIT_TEST_BEGIN("two segments of one stream split it at the second's plate zero, with every sample in one of them")

	const std::filesystem::path firstPath= getAudioTestDirectory() / "recorder_segment_1.wav";
	const std::filesystem::path secondPath= getAudioTestDirectory() / "recorder_segment_2.wav";
	auto gatedState= std::make_shared<AudioTestGatedState>();

	AudioStemRecorder recorder;
	std::string error;
	success&= UNIT_TEST_CHECK(recorder.open(std::make_unique<AudioTestGatedStream>(gatedState), error));

	// 0.8 s to 1.1 s, then the first segment from 1 s
	deliverAudioTestBuffers(*gatedState, k_audioTestCaptureStartUs, 0, 30);
	const int firstId= recorder.beginSegment(firstPath, k_audioTestPlateZeroUs, error);
	// To 2.1 s, then the second segment from 2 s, which begins before the first has ended
	deliverAudioTestBuffers(*gatedState, k_audioTestCaptureStartUs, 30, 130);
	const int secondId= recorder.beginSegment(secondPath, k_audioTestPlateEndUs, error);
	const AudioStemRecorderResult firstResult= recorder.endSegment(firstId, k_audioTestPlateEndUs);
	// To 3.1 s, and the second ends at 3 s
	deliverAudioTestBuffers(*gatedState, k_audioTestCaptureStartUs, 130, 230);
	const AudioStemRecorderResult secondResult= recorder.endSegment(secondId, k_audioTestPlateEndUs + 1000000);
	recorder.close();

	success&= UNIT_TEST_CHECK(firstResult.bSuccess && secondResult.bSuccess);
	success&= UNIT_TEST_CHECK(firstResult.frameCount == 48000 && secondResult.frameCount == 48000);
	success&= UNIT_TEST_CHECK(firstResult.silenceFramesInserted == 0 && secondResult.silenceFramesInserted == 0);
	success&= UNIT_TEST_CHECK(hasAudioTestAnchor(firstResult.steadyAnchors, 0, k_audioTestPlateZeroUs));
	success&= UNIT_TEST_CHECK(hasAudioTestAnchor(secondResult.steadyAnchors, 0, k_audioTestPlateEndUs));

	const std::vector<int16_t> firstSamples= readAudioTestStemSamples(firstPath);
	const std::vector<int16_t> secondSamples= readAudioTestStemSamples(secondPath);
	success&= UNIT_TEST_CHECK(firstSamples.size() == 48000 && secondSamples.size() == 48000);
	success&= UNIT_TEST_CHECK(isAudioTestRampFrom(firstSamples, k_audioTestPlateZeroSample));
	success&= UNIT_TEST_CHECK(isAudioTestRampFrom(secondSamples, k_audioTestPlateZeroSample + 48000));

	UNIT_TEST_COMPLETE()
}

static bool audio_stem_recorder_test_segment_in_the_past()
{
	UNIT_TEST_BEGIN("a segment whose plate zero lies inside the pre-roll is whole, and a gap before it is in no stem")

	const std::filesystem::path firstPath= getAudioTestDirectory() / "recorder_past_1.wav";
	const std::filesystem::path secondPath= getAudioTestDirectory() / "recorder_past_2.wav";
	auto gatedState= std::make_shared<AudioTestGatedState>();

	AudioStemRecorder recorder;
	std::string error;
	success&= UNIT_TEST_CHECK(recorder.open(std::make_unique<AudioTestGatedStream>(gatedState), error));

	// A first segment from 1 s to 1.5 s, then nothing until a second from 2 s
	deliverAudioTestBuffers(*gatedState, k_audioTestCaptureStartUs, 0, 30);
	const int firstId= recorder.beginSegment(firstPath, k_audioTestPlateZeroUs, error);
	deliverAudioTestBuffers(*gatedState, k_audioTestCaptureStartUs, 30, 80);
	const AudioStemRecorderResult firstResult= recorder.endSegment(firstId, k_audioTestPlateZeroUs + 500000);

	// Everything to 3.1 s arrives before the second segment begins at 2 s, a second in the past
	deliverAudioTestBuffers(*gatedState, k_audioTestCaptureStartUs, 80, 230);
	const int secondId= recorder.beginSegment(secondPath, k_audioTestPlateEndUs, error);
	const AudioStemRecorderResult secondResult= recorder.endSegment(secondId, k_audioTestPlateEndUs + 1000000);
	recorder.close();

	success&= UNIT_TEST_CHECK(firstResult.bSuccess && firstResult.frameCount == 24000);
	success&= UNIT_TEST_CHECK(secondResult.bSuccess && secondResult.frameCount == 48000);
	success&= UNIT_TEST_CHECK(secondResult.silenceFramesInserted == 0);

	const std::vector<int16_t> firstSamples= readAudioTestStemSamples(firstPath);
	const std::vector<int16_t> secondSamples= readAudioTestStemSamples(secondPath);
	success&= UNIT_TEST_CHECK(isAudioTestRampFrom(firstSamples, k_audioTestPlateZeroSample));
	success&= UNIT_TEST_CHECK(secondSamples.size() == 48000);
	success&= UNIT_TEST_CHECK(isAudioTestRampFrom(secondSamples, k_audioTestPlateZeroSample + 48000));

	UNIT_TEST_COMPLETE()
}

//-- capture tests -----
static bool audio_capture_test_list_devices()
{
	UNIT_TEST_BEGIN("device listing runs for both kinds")

	// A machine may have no sound devices at all, so any list passes
	const std::vector<AudioDeviceInfo> inputDevices= AudioCapture::listDevices(eAudioStemKind::Input);
	const std::vector<AudioDeviceInfo> loopbackDevices= AudioCapture::listDevices(eAudioStemKind::Loopback);
	fprintf(stdout, "      %zu input devices, %zu loopback devices\n", inputDevices.size(), loopbackDevices.size());

	UNIT_TEST_COMPLETE()
}

//-- label tests -----
static bool audio_stem_labels_test_kinds()
{
	UNIT_TEST_BEGIN("stem kinds spell as input and loopback and parse back")

	success&= UNIT_TEST_CHECK(std::string(audioStemKindToString(eAudioStemKind::Input)) == "input");
	success&= UNIT_TEST_CHECK(std::string(audioStemKindToString(eAudioStemKind::Loopback)) == "loopback");
	success&= UNIT_TEST_CHECK(parseAudioStemKind("input") == eAudioStemKind::Input);
	success&= UNIT_TEST_CHECK(parseAudioStemKind("loopback") == eAudioStemKind::Loopback);
	success&= UNIT_TEST_CHECK(parseAudioStemKind("output") == eAudioStemKind::INVALID);

	UNIT_TEST_COMPLETE()
}

static bool audio_stem_labels_test_labels()
{
	UNIT_TEST_BEGIN("labels are sanitized and made unique")

	success&= UNIT_TEST_CHECK(AudioStemLabels::sanitizeLabel("Mic (USB)") == "Mic__USB_");
	success&= UNIT_TEST_CHECK(AudioStemLabels::sanitizeLabel("a-b_c9") == "a-b_c9");
	success&= UNIT_TEST_CHECK(AudioStemLabels::sanitizeLabel("") == "audio");
	success&= UNIT_TEST_CHECK(AudioStemLabels::sanitizeLabel("caf\xC3\xA9") == "caf_");
	success&= UNIT_TEST_CHECK(AudioStemLabels::sanitizeLabel(std::string(40, 'a')) == std::string(32, 'a'));

	const std::vector<std::string> unique= AudioStemLabels::makeUniqueLabels({"mic", "mic", "Mic", "loop", "mic_2"});
	const std::vector<std::string> expected= {"mic", "mic_2", "Mic_3", "loop", "mic_2_2"};
	success&= UNIT_TEST_CHECK(unique == expected);

	const std::string longLabel(32, 'x');
	const std::vector<std::string> longUnique= AudioStemLabels::makeUniqueLabels({longLabel, longLabel});
	success&= UNIT_TEST_CHECK(longUnique.size() == 2 && longUnique[0] == longLabel
							  && longUnique[1] == std::string(30, 'x') + "_2");

	UNIT_TEST_COMPLETE()
}

//-- anchor conversion tests -----
static bool audio_anchor_conversion_test_interpolation()
{
	UNIT_TEST_BEGIN("anchors interpolate across a dropped plate frame and extrapolate at both ends")

	// 30 fps plate records whose take clock runs apart from the steady clock, record 5 dropped
	const int64_t captureStepUs= 33333;
	const int64_t plateStepUs= 33367;
	const int64_t captureStartUs= 1000000;
	std::vector<AudioPlateRecord> records;
	for (int64_t recordIndex= 0; recordIndex < 10; ++recordIndex)
	{
		if (recordIndex == 5)
			continue;

		AudioPlateRecord record;
		record.captureTimestampUs= captureStartUs + recordIndex * captureStepUs;
		record.timeUs= recordIndex * plateStepUs;
		records.push_back(record);
	}

	const std::vector<AudioStemAnchor> steadyAnchors= {
		{0, captureStartUs - captureStepUs},       // before the first record
		{100, captureStartUs + 2 * captureStepUs}, // on a record
		{200, captureStartUs + 5 * captureStepUs}, // in the dropped frame's gap
		{300, captureStartUs + 5 * captureStepUs + captureStepUs / 2},
		{400, captureStartUs + 12 * captureStepUs}, // past the last record
	};
	const std::vector<AudioStemAnchor> plateAnchors= convertAnchorsToPlateTime(steadyAnchors, records);
	success&= UNIT_TEST_CHECK(plateAnchors.size() == steadyAnchors.size());
	if (plateAnchors.size() != steadyAnchors.size())
	{
		UNIT_TEST_COMPLETE()
	}

	success&= UNIT_TEST_CHECK(plateAnchors[0].frameIndex == 0);
	success&= UNIT_TEST_CHECK(isAudioTestNear(plateAnchors[0].timeUs, -plateStepUs));
	success&= UNIT_TEST_CHECK(plateAnchors[1].timeUs == 2 * plateStepUs);
	success&= UNIT_TEST_CHECK(isAudioTestNear(plateAnchors[2].timeUs, 5 * plateStepUs));
	success&= UNIT_TEST_CHECK(
		isAudioTestNear(plateAnchors[3].timeUs, 5 * plateStepUs + std::llround(plateStepUs * 16666.0 / 33333.0)));
	success&= UNIT_TEST_CHECK(isAudioTestNear(plateAnchors[4].timeUs, 12 * plateStepUs));
	success&= UNIT_TEST_CHECK(plateAnchors[4].frameIndex == 400);

	// A single record maps with slope 1, and no records map nothing
	const std::vector<AudioPlateRecord> singleRecord= {{5000, 100}};
	const std::vector<AudioStemAnchor> singleAnchors= convertAnchorsToPlateTime({{0, 7000}, {1, 4000}}, singleRecord);
	success&= UNIT_TEST_CHECK(singleAnchors.size() == 2 && singleAnchors[0].timeUs == 2100
							  && singleAnchors[1].timeUs == -900);
	success&= UNIT_TEST_CHECK(convertAnchorsToPlateTime(steadyAnchors, {}).empty());

	UNIT_TEST_COMPLETE()
}

//-- public interface -----
bool run_audio_stem_writer_unit_tests()
{
	std::error_code ec;
	std::filesystem::remove_all(getAudioTestDirectory(), ec);
	std::filesystem::create_directories(getAudioTestDirectory(), ec);

	UNIT_TEST_MODULE_BEGIN("audio_stem_writer")
	UNIT_TEST_MODULE_CALL_TEST(audio_stem_writer_test_plain_pcm);
	UNIT_TEST_MODULE_CALL_TEST(audio_stem_writer_test_stereo_float);
	UNIT_TEST_MODULE_CALL_TEST(audio_stem_writer_test_extensible);
	UNIT_TEST_MODULE_CALL_TEST(audio_stem_writer_test_rf64);
	UNIT_TEST_MODULE_CALL_TEST(audio_stem_writer_test_silence);
	UNIT_TEST_MODULE_CALL_TEST(audio_stem_writer_test_unopenable_path);
	UNIT_TEST_MODULE_END()
}

bool run_audio_stem_aligner_unit_tests()
{
	UNIT_TEST_MODULE_BEGIN("audio_stem_aligner")
	UNIT_TEST_MODULE_CALL_TEST(audio_stem_aligner_test_trim);
	UNIT_TEST_MODULE_CALL_TEST(audio_stem_aligner_test_late_start);
	UNIT_TEST_MODULE_CALL_TEST(audio_stem_aligner_test_late_plate_zero);
	UNIT_TEST_MODULE_CALL_TEST(audio_stem_aligner_test_pre_roll_overflow);
	UNIT_TEST_MODULE_CALL_TEST(audio_stem_aligner_test_gap);
	UNIT_TEST_MODULE_CALL_TEST(audio_stem_aligner_test_drift);
	UNIT_TEST_MODULE_CALL_TEST(audio_stem_aligner_test_finish);
	UNIT_TEST_MODULE_CALL_TEST(audio_stem_aligner_test_early_buffer);
	UNIT_TEST_MODULE_END()
}

// The recorder, capture and label modules share the folder the writer module made, and the
// label module, which runs last of them, removes it
bool run_audio_stem_recorder_unit_tests()
{
	std::error_code ec;
	std::filesystem::create_directories(getAudioTestDirectory(), ec);

	UNIT_TEST_MODULE_BEGIN("audio_stem_recorder")
	UNIT_TEST_MODULE_CALL_TEST(audio_stem_recorder_test_aligned);
	UNIT_TEST_MODULE_CALL_TEST(audio_stem_recorder_test_dropped_stretch);
	UNIT_TEST_MODULE_CALL_TEST(audio_stem_recorder_test_device_lost);
	UNIT_TEST_MODULE_CALL_TEST(audio_stem_recorder_test_no_file);
	UNIT_TEST_MODULE_CALL_TEST(audio_stem_recorder_test_unopenable_path);
	UNIT_TEST_MODULE_CALL_TEST(audio_stem_recorder_test_back_to_back_segments);
	UNIT_TEST_MODULE_CALL_TEST(audio_stem_recorder_test_segment_in_the_past);
	UNIT_TEST_MODULE_END()
}

bool run_audio_capture_unit_tests()
{
	UNIT_TEST_MODULE_BEGIN("audio_capture")
	UNIT_TEST_MODULE_CALL_TEST(audio_capture_test_list_devices);
	UNIT_TEST_MODULE_END()
}

static bool audio_stem_labels_run_tests()
{
	UNIT_TEST_MODULE_BEGIN("audio_stem_labels")
	UNIT_TEST_MODULE_CALL_TEST(audio_stem_labels_test_kinds);
	UNIT_TEST_MODULE_CALL_TEST(audio_stem_labels_test_labels);
	UNIT_TEST_MODULE_END()
}

bool run_audio_stem_labels_unit_tests()
{
	const bool bPassed= audio_stem_labels_run_tests();

	std::error_code ec;
	std::filesystem::remove_all(getAudioTestDirectory(), ec);
	return bPassed;
}

bool run_audio_anchor_conversion_unit_tests()
{
	UNIT_TEST_MODULE_BEGIN("audio_anchor_conversion")
	UNIT_TEST_MODULE_CALL_TEST(audio_anchor_conversion_test_interpolation);
	UNIT_TEST_MODULE_END()
}
