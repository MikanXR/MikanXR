// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "AudioStemWriter.h"

#include <algorithm>
#include <iterator>

namespace
{
constexpr uint16_t k_waveFormatPcm= 0x0001;
constexpr uint16_t k_waveFormatIeeeFloat= 0x0003;
constexpr uint16_t k_waveFormatExtensible= 0xFFFE;

constexpr uint32_t k_riffHeaderBytes= 12;
// A ds64 chunk body with an empty table: riff size, data size, sample count, table length
constexpr uint32_t k_ds64BodyBytes= 28;
constexpr uint32_t k_chunkHeaderBytes= 8;
constexpr uint32_t k_factBodyBytes= 4;
constexpr uint32_t k_unknownSize32= 0xFFFFFFFFu;

// The tail of KSDATAFORMAT_SUBTYPE_PCM and _IEEE_FLOAT after their leading format tag
constexpr uint8_t k_subFormatGuidTail[14]= {0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x80,
											0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71};

void appendWavFourCC(std::vector<uint8_t>& bytes, const char* fourCC) { bytes.insert(bytes.end(), fourCC, fourCC + 4); }

void appendWavU16(std::vector<uint8_t>& bytes, uint16_t value)
{
	bytes.push_back(static_cast<uint8_t>(value & 0xFF));
	bytes.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
}

void appendWavU32(std::vector<uint8_t>& bytes, uint32_t value)
{
	for (int shift= 0; shift < 32; shift+= 8)
	{
		bytes.push_back(static_cast<uint8_t>((value >> shift) & 0xFF));
	}
}

void appendWavU64(std::vector<uint8_t>& bytes, uint64_t value)
{
	for (int shift= 0; shift < 64; shift+= 8)
	{
		bytes.push_back(static_cast<uint8_t>((value >> shift) & 0xFF));
	}
}
} // namespace

AudioStemWriter::AudioStemWriter(uint64_t riffSizeLimit)
	: m_riffSizeLimit(std::min(riffSizeLimit, k_defaultRiffSizeLimit))
{
}

AudioStemWriter::~AudioStemWriter()
{
	if (m_file.is_open())
	{
		close();
	}
}

bool AudioStemWriter::open(const std::filesystem::path& path, const AudioStreamFormat& format)
{
	if (m_file.is_open())
	{
		close();
	}

	m_format= format;
	m_framesWritten= 0;
	m_bFailed= false;

	if (!format.isValid())
	{
		m_bFailed= true;
		return false;
	}

	m_file.open(path, std::ios::binary | std::ios::trunc);
	if (!m_file.is_open())
	{
		m_bFailed= true;
		return false;
	}

	const std::vector<uint8_t> header= buildHeader(false);
	writeBytes(header.data(), header.size());

	return !m_bFailed;
}

void AudioStemWriter::appendFrames(const void* frames, uint64_t frameCount)
{
	if (!m_file.is_open())
	{
		m_bFailed= true;
		return;
	}

	writeBytes(frames, frameCount * m_format.getBytesPerFrame());
	if (!m_bFailed)
	{
		m_framesWritten+= frameCount;
	}
}

void AudioStemWriter::appendSilence(uint64_t frameCount)
{
	if (!m_file.is_open())
	{
		m_bFailed= true;
		return;
	}

	// Zero bits are silence in every sample kind, integer and float alike
	static const uint8_t k_zeroBlock[64 * 1024]= {};

	uint64_t remainingBytes= frameCount * m_format.getBytesPerFrame();
	while (remainingBytes > 0 && !m_bFailed)
	{
		const uint64_t chunkBytes= std::min<uint64_t>(remainingBytes, sizeof(k_zeroBlock));
		writeBytes(k_zeroBlock, chunkBytes);
		remainingBytes-= chunkBytes;
	}

	if (!m_bFailed)
	{
		m_framesWritten+= frameCount;
	}
}

bool AudioStemWriter::close()
{
	if (!m_file.is_open())
	{
		return false;
	}

	// A RIFF chunk body is padded to an even length, outside the data chunk's own size
	if ((getDataBytes() & 1) != 0)
	{
		const uint8_t padByte= 0;
		writeBytes(&padByte, 1);
	}

	const bool bRf64= getRiffSize() > m_riffSizeLimit;
	const std::vector<uint8_t> header= buildHeader(bRf64);

	m_file.seekp(0, std::ios::beg);
	if (!m_file)
	{
		m_bFailed= true;
	}
	writeBytes(header.data(), header.size());

	m_file.close();
	if (m_file.fail())
	{
		m_bFailed= true;
	}

	return !m_bFailed;
}

bool AudioStemWriter::usesExtensibleFormat() const { return m_format.channelCount > 2 || m_format.channelMask != 0; }

uint32_t AudioStemWriter::getFmtChunkSize() const
{
	if (usesExtensibleFormat())
		return 40;

	// A non-PCM tag carries the cbSize field, here 0
	return m_format.isFloat() ? 18 : 16;
}

uint64_t AudioStemWriter::getDataBytes() const { return m_framesWritten * m_format.getBytesPerFrame(); }

uint64_t AudioStemWriter::getRiffSize() const
{
	const uint64_t dataBytes= getDataBytes();
	const uint64_t paddedDataBytes= dataBytes + (dataBytes & 1);

	return 4 + (k_chunkHeaderBytes + k_ds64BodyBytes) + (k_chunkHeaderBytes + getFmtChunkSize()) + getFactChunkBytes()
		   + k_chunkHeaderBytes + paddedDataBytes;
}

uint32_t AudioStemWriter::getFactChunkBytes() const
{
	// A non-PCM format carries a fact chunk holding the frame count
	return m_format.isFloat() ? k_chunkHeaderBytes + k_factBodyBytes : 0;
}

std::vector<uint8_t> AudioStemWriter::buildHeader(bool bRf64) const
{
	const uint64_t riffSize= getRiffSize();
	const uint64_t dataBytes= getDataBytes();
	const uint32_t fmtChunkSize= getFmtChunkSize();

	std::vector<uint8_t> bytes;
	bytes.reserve(k_riffHeaderBytes + k_chunkHeaderBytes + k_ds64BodyBytes + k_chunkHeaderBytes + fmtChunkSize
				  + getFactChunkBytes() + k_chunkHeaderBytes);

	appendWavFourCC(bytes, bRf64 ? "RF64" : "RIFF");
	appendWavU32(bytes, bRf64 ? k_unknownSize32 : static_cast<uint32_t>(riffSize));
	appendWavFourCC(bytes, "WAVE");

	if (bRf64)
	{
		appendWavFourCC(bytes, "ds64");
		appendWavU32(bytes, k_ds64BodyBytes);
		appendWavU64(bytes, riffSize);
		appendWavU64(bytes, dataBytes);
		appendWavU64(bytes, m_framesWritten);
		appendWavU32(bytes, 0);
	}
	else
	{
		appendWavFourCC(bytes, "JUNK");
		appendWavU32(bytes, k_ds64BodyBytes);
		bytes.insert(bytes.end(), k_ds64BodyBytes, 0);
	}

	const uint16_t bytesPerSample= m_format.getBytesPerSample();
	const uint16_t bitsPerSample= static_cast<uint16_t>(bytesPerSample * 8);
	const uint16_t formatTag= m_format.isFloat() ? k_waveFormatIeeeFloat : k_waveFormatPcm;

	appendWavFourCC(bytes, "fmt ");
	appendWavU32(bytes, fmtChunkSize);
	appendWavU16(bytes, usesExtensibleFormat() ? k_waveFormatExtensible : formatTag);
	appendWavU16(bytes, m_format.channelCount);
	appendWavU32(bytes, m_format.sampleRate);
	appendWavU32(bytes, m_format.sampleRate * m_format.getBytesPerFrame());
	appendWavU16(bytes, static_cast<uint16_t>(m_format.getBytesPerFrame()));
	appendWavU16(bytes, bitsPerSample);
	if (usesExtensibleFormat())
	{
		appendWavU16(bytes, 22);
		appendWavU16(bytes, bitsPerSample);
		appendWavU32(bytes, m_format.channelMask);
		appendWavU16(bytes, formatTag);
		bytes.insert(bytes.end(), std::begin(k_subFormatGuidTail), std::end(k_subFormatGuidTail));
	}
	else if (fmtChunkSize == 18)
	{
		appendWavU16(bytes, 0);
	}

	if (getFactChunkBytes() > 0)
	{
		// Under RF64 the ds64 chunk carries the frame count
		appendWavFourCC(bytes, "fact");
		appendWavU32(bytes, k_factBodyBytes);
		appendWavU32(bytes, bRf64 ? k_unknownSize32 : static_cast<uint32_t>(m_framesWritten));
	}

	appendWavFourCC(bytes, "data");
	appendWavU32(bytes, bRf64 ? k_unknownSize32 : static_cast<uint32_t>(dataBytes));

	return bytes;
}

void AudioStemWriter::writeBytes(const void* bytes, uint64_t byteCount)
{
	if (m_bFailed || byteCount == 0)
		return;

	m_file.write(static_cast<const char*>(bytes), static_cast<std::streamsize>(byteCount));
	if (!m_file)
	{
		m_bFailed= true;
	}
}
