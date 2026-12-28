// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "AudioCapture.h"
#include "AudioStemAnchor.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

// What one segment wrote
struct AudioStemRecorderResult
{
	// False when the stem file could not be written whole
	bool bSuccess= false;
	std::string deviceName;
	AudioStreamFormat format;
	uint64_t frameCount= 0;
	// Frame index against the steady clock, in microseconds since its epoch
	std::vector<AudioStemAnchor> steadyAnchors;
	uint64_t silenceFramesInserted= 0;
	// Buffers the writer could not take in time and replaced with silence, while the segment was open
	uint64_t buffersDropped= 0;
	bool bDeviceLost= false;
};

// Records one audio source into WAV stems aligned to plates: a capture stream feeds a
// bounded queue on its own thread, and a writer thread takes the queue through each open
// segment's aligner into that segment's file. Capture runs from open() to close(), and
// each segment is one stem whose frame 0 is the sample at its plate zero.
//
// The writer thread keeps the last AudioStemAligner::k_defaultPreRollUs of samples, so a
// segment may begin at a plate zero a little in the past. A segment ends once the stream
// has delivered the samples up to its end, so it may end a little in the future. Each
// open segment takes the same samples, so two may overlap in time.
class AudioStemRecorder
{
public:
	static constexpr int k_invalidSegmentId= -1;
	// How long past a segment's end an ending waits for samples that have not arrived,
	// before it pads the rest with silence
	static constexpr int64_t k_segmentEndWaitUs= 500000;

	AudioStemRecorder();
	~AudioStemRecorder();

	AudioStemRecorder(const AudioStemRecorder&)= delete;
	AudioStemRecorder& operator=(const AudioStemRecorder&)= delete;

	// Opens the device and starts capturing. False with the reason in outError when it
	// cannot be opened.
	bool open(const AudioCaptureRequest& request, std::string& outError);
	// The same over a stream the caller made
	bool open(std::unique_ptr<IAudioCaptureStream> stream, std::string& outError);

	bool isOpen() const;
	// Valid while open
	const AudioStreamFormat& getFormat() const;
	const std::string& getDeviceName() const;
	bool isDeviceLost() const;
	// The steady clock time of the first sample the device delivered, in microseconds
	// since the clock's epoch, or k_noSampleTimeUs until its first buffer arrives. A
	// device takes some tens of milliseconds after starting to deliver one.
	int64_t getFirstSampleTimeUs() const;
	static constexpr int64_t k_noSampleTimeUs= INT64_MIN;

	// Creates the stem file of a segment whose frame 0 is the sample at plateZeroUs on the
	// steady clock. k_invalidSegmentId with the reason in outError when the recorder is not
	// open or the file cannot be created.
	int beginSegment(const std::filesystem::path& stemPath, int64_t plateZeroUs, std::string& outError);
	// Cuts or pads the segment's stem to endTimeUs and closes its file. Blocks until the
	// stream has delivered the samples up to endTimeUs, the device is lost, or
	// k_segmentEndWaitUs past endTimeUs has passed on the steady clock.
	AudioStemRecorderResult endSegment(int segmentId, int64_t endTimeUs);
	// Stops capturing. A segment not yet ended is dropped and its file removed.
	void close();

	// The largest linear peak the stream delivered since the last call, 0 when nothing
	// arrived. Measured on the writer thread, whether or not a segment is open.
	float takePeak();

private:
	struct Impl;
	std::unique_ptr<Impl> m_impl;
};
