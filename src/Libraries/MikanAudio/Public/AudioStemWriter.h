// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "AudioStreamFormat.h"
#include "IAudioFrameSink.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <vector>

// Writes interleaved frames to a WAV file. The header reserves a JUNK chunk the
// size of a ds64 chunk, so a file that outgrows the RIFF size limit is rewritten
// as RF64 in place at close. A float format also carries a fact chunk with the
// frame count. A failed write latches and close reports it.
class AudioStemWriter : public IAudioFrameSink
{
public:
	static constexpr uint64_t k_defaultRiffSizeLimit= 0xFFFFFFFFull;

	// A limit above the default is held to the default, since a RIFF size field is 32 bits
	explicit AudioStemWriter(uint64_t riffSizeLimit= k_defaultRiffSizeLimit);
	~AudioStemWriter() override;

	AudioStemWriter(const AudioStemWriter&)= delete;
	AudioStemWriter& operator=(const AudioStemWriter&)= delete;

	bool open(const std::filesystem::path& path, const AudioStreamFormat& format);
	void appendFrames(const void* frames, uint64_t frameCount) override;
	void appendSilence(uint64_t frameCount) override;
	// Patches the header sizes and closes the file. False when anything since open failed.
	bool close();

	bool isOpen() const { return m_file.is_open(); }
	bool hasFailed() const { return m_bFailed; }
	uint64_t getFramesWritten() const { return m_framesWritten; }
	const AudioStreamFormat& getFormat() const { return m_format; }

private:
	bool usesExtensibleFormat() const;
	uint32_t getFmtChunkSize() const;
	uint32_t getFactChunkBytes() const;
	uint64_t getDataBytes() const;
	uint64_t getRiffSize() const;
	std::vector<uint8_t> buildHeader(bool bRf64) const;
	void writeBytes(const void* bytes, uint64_t byteCount);

	uint64_t m_riffSizeLimit= k_defaultRiffSizeLimit;
	std::ofstream m_file;
	AudioStreamFormat m_format;
	uint64_t m_framesWritten= 0;
	bool m_bFailed= false;
};
