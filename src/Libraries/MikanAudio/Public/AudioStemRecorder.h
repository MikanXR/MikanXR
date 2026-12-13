#pragma once

#include "AudioCapture.h"
#include "AudioStemAnchor.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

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
	// Buffers the writer could not take in time and replaced with silence
	uint64_t buffersDropped= 0;
	bool bDeviceLost= false;
};

// Records one audio source into a WAV stem aligned to a plate: a capture stream
// feeds a bounded queue on its own thread, and a writer thread takes the queue
// through the aligner into the file. Capture begins at open(), ahead of the
// plate, and the samples before plate zero are cut.
class AudioStemRecorder
{
public:
	AudioStemRecorder();
	~AudioStemRecorder();

	AudioStemRecorder(const AudioStemRecorder&)= delete;
	AudioStemRecorder& operator=(const AudioStemRecorder&)= delete;

	// Opens the device and the file and starts capturing. False with the reason in
	// outError when either cannot be opened.
	bool open(const AudioCaptureRequest& request, const std::filesystem::path& stemPath, std::string& outError);
	// The same over a stream the caller made
	bool open(std::unique_ptr<IAudioCaptureStream> stream, const std::filesystem::path& stemPath,
			  std::string& outError);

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

	// The steady clock time of the plate's first frame. Only the first call counts.
	void setPlateZero(int64_t timeUs);

	// Stops capturing, cuts or pads the stem to endTimeUs and closes the file.
	// Blocks until the writer thread has ended. A recorder whose plate zero was
	// never set leaves no file.
	AudioStemRecorderResult finish(int64_t endTimeUs);
	// Stops capturing and removes the file
	void cancel();

private:
	struct Impl;
	std::unique_ptr<Impl> m_impl;
};
