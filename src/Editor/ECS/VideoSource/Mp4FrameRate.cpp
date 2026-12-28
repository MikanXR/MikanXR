// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "Mp4FrameRate.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <string>
#include <system_error>
#include <vector>

namespace
{
uint32_t readU32(const uint8_t* bytes)
{
	return ((uint32_t)bytes[0] << 24) | ((uint32_t)bytes[1] << 16) | ((uint32_t)bytes[2] << 8) | (uint32_t)bytes[3];
}

uint64_t readU64(const uint8_t* bytes) { return ((uint64_t)readU32(bytes) << 32) | (uint64_t)readU32(bytes + 4); }

void writeU32(uint8_t* bytes, uint32_t value)
{
	bytes[0]= (uint8_t)(value >> 24);
	bytes[1]= (uint8_t)(value >> 16);
	bytes[2]= (uint8_t)(value >> 8);
	bytes[3]= (uint8_t)value;
}

void writeU64(uint8_t* bytes, uint64_t value)
{
	writeU32(bytes, (uint32_t)(value >> 32));
	writeU32(bytes + 4, (uint32_t)value);
}

// One box: where its header starts in the file, where its body starts, and where it ends
struct Mp4Box
{
	char type[5]= {0, 0, 0, 0, 0};
	uint64_t start= 0;
	uint64_t bodyStart= 0;
	uint64_t end= 0;
};

// The boxes between begin and end of the file, one level deep
bool listBoxes(std::fstream& file, uint64_t begin, uint64_t end, std::vector<Mp4Box>& outBoxes, std::string& outError)
{
	outBoxes.clear();
	uint64_t position= begin;
	while (position < end && end - position >= 8)
	{
		uint8_t header[16];
		file.seekg((std::streamoff)position);
		file.read(reinterpret_cast<char*>(header), 8);
		if (!file)
		{
			outError= "The file ends inside a box header";
			return false;
		}

		Mp4Box box;
		uint64_t size= readU32(header);
		for (int index= 0; index < 4; ++index)
			box.type[index]= (char)header[4 + index];
		box.start= position;
		box.bodyStart= position + 8;
		if (size == 1)
		{
			file.read(reinterpret_cast<char*>(header + 8), 8);
			if (!file)
			{
				outError= "The file ends inside a box header";
				return false;
			}
			size= readU64(header + 8);
			box.bodyStart= position + 16;
		}
		else if (size == 0)
		{
			size= end - position;
		}

		// The size is compared against the room left, so a hostile size cannot wrap the end
		// past the parent or behind the box's own header
		const uint64_t headerSize= box.bodyStart - position;
		if (size < headerSize || size > end - position)
		{
			outError= std::string("The box ") + box.type + " runs past its parent";
			return false;
		}
		box.end= position + size;
		outBoxes.push_back(box);
		position= box.end;
	}
	return true;
}

const Mp4Box* findBox(const std::vector<Mp4Box>& boxes, const char* type, int* outCount= nullptr)
{
	const Mp4Box* found= nullptr;
	int count= 0;
	for (const Mp4Box& box : boxes)
	{
		if (std::string(box.type) == type)
		{
			if (found == nullptr)
				found= &box;
			++count;
		}
	}
	if (outCount != nullptr)
		*outCount= count;
	return found;
}

bool readBody(std::fstream& file, const Mp4Box& box, std::vector<uint8_t>& outBody)
{
	outBody.resize((size_t)(box.end - box.bodyStart));
	file.seekg((std::streamoff)box.bodyStart);
	file.read(reinterpret_cast<char*>(outBody.data()), (std::streamsize)outBody.size());
	return (bool)file;
}

bool writeBody(std::fstream& file, const Mp4Box& box, const std::vector<uint8_t>& body)
{
	file.seekp((std::streamoff)box.bodyStart);
	file.write(reinterpret_cast<const char*>(body.data()), (std::streamsize)body.size());
	return (bool)file;
}

// The boxes whose fields carry the track's timing
struct Mp4Timing
{
	Mp4Box mvhd;
	Mp4Box tkhd;
	Mp4Box mdhd;
	Mp4Box stts;
};

bool findTiming(std::fstream& file, uint64_t fileSize, Mp4Timing& outTiming, std::string& outError)
{
	std::vector<Mp4Box> topBoxes;
	if (!listBoxes(file, 0, fileSize, topBoxes, outError))
		return false;

	const Mp4Box* moov= findBox(topBoxes, "moov");
	if (moov == nullptr)
	{
		outError= "The file has no moov box";
		return false;
	}
	if (findBox(topBoxes, "moof") != nullptr)
	{
		outError= "The file is fragmented";
		return false;
	}

	std::vector<Mp4Box> moovBoxes;
	if (!listBoxes(file, moov->bodyStart, moov->end, moovBoxes, outError))
		return false;
	int trackCount= 0;
	const Mp4Box* mvhd= findBox(moovBoxes, "mvhd");
	const Mp4Box* trak= findBox(moovBoxes, "trak", &trackCount);
	if (mvhd == nullptr || trak == nullptr || trackCount != 1)
	{
		outError= "The file does not hold exactly one track";
		return false;
	}

	std::vector<Mp4Box> trakBoxes;
	if (!listBoxes(file, trak->bodyStart, trak->end, trakBoxes, outError))
		return false;
	const Mp4Box* tkhd= findBox(trakBoxes, "tkhd");
	const Mp4Box* mdia= findBox(trakBoxes, "mdia");
	if (findBox(trakBoxes, "edts") != nullptr)
	{
		outError= "The track has an edit list";
		return false;
	}
	if (tkhd == nullptr || mdia == nullptr)
	{
		outError= "The track has no tkhd or mdia box";
		return false;
	}

	std::vector<Mp4Box> mdiaBoxes;
	if (!listBoxes(file, mdia->bodyStart, mdia->end, mdiaBoxes, outError))
		return false;
	const Mp4Box* mdhd= findBox(mdiaBoxes, "mdhd");
	const Mp4Box* hdlr= findBox(mdiaBoxes, "hdlr");
	const Mp4Box* minf= findBox(mdiaBoxes, "minf");
	std::vector<uint8_t> hdlrBody;
	if (mdhd == nullptr || hdlr == nullptr || minf == nullptr || !readBody(file, *hdlr, hdlrBody)
		|| hdlrBody.size() < 12 || std::string(hdlrBody.begin() + 8, hdlrBody.begin() + 12) != "vide")
	{
		outError= "The track is not a video track";
		return false;
	}

	std::vector<Mp4Box> minfBoxes;
	if (!listBoxes(file, minf->bodyStart, minf->end, minfBoxes, outError))
		return false;
	const Mp4Box* stbl= findBox(minfBoxes, "stbl");
	if (stbl == nullptr)
	{
		outError= "The track has no sample table";
		return false;
	}

	std::vector<Mp4Box> stblBoxes;
	if (!listBoxes(file, stbl->bodyStart, stbl->end, stblBoxes, outError))
		return false;
	const Mp4Box* stts= findBox(stblBoxes, "stts");
	if (stts == nullptr)
	{
		outError= "The track has no sample durations";
		return false;
	}
	if (findBox(stblBoxes, "ctts") != nullptr)
	{
		outError= "The track has composition offsets";
		return false;
	}

	outTiming.mvhd= *mvhd;
	outTiming.tkhd= *tkhd;
	outTiming.mdhd= *mdhd;
	outTiming.stts= *stts;
	return true;
}

// The offsets of the timescale and duration fields in an mvhd or mdhd body
bool getHeaderFieldOffsets(const std::vector<uint8_t>& body, size_t& outTimescale, size_t& outDuration, bool& outIs64)
{
	if (body.empty())
		return false;
	outIs64= body[0] == 1;
	outTimescale= outIs64 ? 20 : 12;
	outDuration= outTimescale + 4;
	return body.size() >= outDuration + (outIs64 ? 8 : 4);
}

// The offset of the duration field in a tkhd body
bool getTrackDurationOffset(const std::vector<uint8_t>& body, size_t& outDuration, bool& outIs64)
{
	if (body.empty())
		return false;
	outIs64= body[0] == 1;
	outDuration= outIs64 ? 28 : 20;
	return body.size() >= outDuration + (outIs64 ? 8 : 4);
}

// The uniform sample duration and the sample count of an stts body
bool readSampleDurations(const std::vector<uint8_t>& body, uint32_t& outDelta, int64_t& outCount, std::string& outError)
{
	if (body.size() < 8)
	{
		outError= "The sample duration table is truncated";
		return false;
	}
	const uint32_t entryCount= readU32(body.data() + 4);
	if (entryCount == 0 || body.size() < 8 + (size_t)entryCount * 8)
	{
		outError= "The sample duration table is empty or truncated";
		return false;
	}

	outCount= 0;
	outDelta= readU32(body.data() + 12);
	for (uint32_t entry= 0; entry < entryCount; ++entry)
	{
		const uint8_t* fields= body.data() + 8 + (size_t)entry * 8;
		if (readU32(fields + 4) != outDelta)
		{
			outError= "The samples have different durations";
			return false;
		}
		outCount+= readU32(fields);
	}
	return true;
}

bool openFile(const std::filesystem::path& path, bool bWrite, std::fstream& outFile, uint64_t& outSize,
			  std::string& outError)
{
	std::error_code ec;
	outSize= (uint64_t)std::filesystem::file_size(path, ec);
	if (ec)
	{
		outError= "Could not read the size of " + path.string();
		return false;
	}
	outFile.open(path, std::ios::binary | std::ios::in | (bWrite ? std::ios::out : std::ios::openmode(0)));
	if (!outFile.is_open())
	{
		outError= "Could not open " + path.string();
		return false;
	}
	return true;
}
} // namespace

int64_t Mp4FrameRate::getFrameTimeUs(int64_t frameIndex) const
{
	if (!isValid())
		return 0;
	// Exact in 64 bits for any movie a 32-bit track duration can hold
	const int64_t ticks= frameIndex * (int64_t)sampleDelta;
	return (ticks * 1000000 + (int64_t)timescale / 2) / (int64_t)timescale;
}

Mp4FrameRate Mp4FrameRate::nearest(double targetRate, int64_t frameCount)
{
	Mp4FrameRate rate;
	if (!(targetRate > 0.0) || frameCount <= 0)
		return rate;

	const uint64_t deltaForDuration= (uint64_t)std::numeric_limits<uint32_t>::max() / (uint64_t)frameCount;
	const uint64_t delta= std::min<uint64_t>(deltaForDuration, k_maxSampleDelta);
	const double timescale= std::round(targetRate * (double)delta);
	if (delta < k_minSampleDelta || timescale < 1.0 || timescale > (double)std::numeric_limits<uint32_t>::max())
		return rate;

	rate.sampleDelta= (uint32_t)delta;
	rate.timescale= (uint32_t)timescale;
	return rate;
}

bool Mp4FrameRateStamp::read(const std::filesystem::path& path, Mp4FrameRate& outRate, int64_t& outSampleCount,
							 std::string& outError)
{
	std::fstream file;
	uint64_t fileSize= 0;
	Mp4Timing timing;
	if (!openFile(path, false, file, fileSize, outError) || !findTiming(file, fileSize, timing, outError))
		return false;

	std::vector<uint8_t> mdhdBody;
	std::vector<uint8_t> sttsBody;
	size_t timescaleOffset= 0;
	size_t durationOffset= 0;
	bool bIs64= false;
	if (!readBody(file, timing.mdhd, mdhdBody) || !readBody(file, timing.stts, sttsBody)
		|| !getHeaderFieldOffsets(mdhdBody, timescaleOffset, durationOffset, bIs64))
	{
		outError= "The track header is truncated";
		return false;
	}

	uint32_t delta= 0;
	if (!readSampleDurations(sttsBody, delta, outSampleCount, outError))
		return false;

	outRate.timescale= readU32(mdhdBody.data() + timescaleOffset);
	outRate.sampleDelta= delta;
	return true;
}

eMp4StampResult Mp4FrameRateStamp::stamp(const std::filesystem::path& path, const Mp4FrameRate& rate,
										 int64_t expectedSampleCount, std::string& outError)
{
	if (!rate.isValid())
	{
		outError= "No rate to stamp";
		return eMp4StampResult::refused;
	}

	std::fstream file;
	uint64_t fileSize= 0;
	Mp4Timing timing;
	if (!openFile(path, true, file, fileSize, outError) || !findTiming(file, fileSize, timing, outError))
		return eMp4StampResult::refused;

	std::vector<uint8_t> mvhdBody;
	std::vector<uint8_t> tkhdBody;
	std::vector<uint8_t> mdhdBody;
	std::vector<uint8_t> sttsBody;
	size_t mvhdTimescale= 0, mvhdDuration= 0, mdhdTimescale= 0, mdhdDuration= 0, tkhdDuration= 0;
	bool bMvhd64= false, bMdhd64= false, bTkhd64= false;
	if (!readBody(file, timing.mvhd, mvhdBody) || !readBody(file, timing.tkhd, tkhdBody)
		|| !readBody(file, timing.mdhd, mdhdBody) || !readBody(file, timing.stts, sttsBody)
		|| !getHeaderFieldOffsets(mvhdBody, mvhdTimescale, mvhdDuration, bMvhd64)
		|| !getHeaderFieldOffsets(mdhdBody, mdhdTimescale, mdhdDuration, bMdhd64)
		|| !getTrackDurationOffset(tkhdBody, tkhdDuration, bTkhd64))
	{
		outError= "A movie or track header is truncated";
		return eMp4StampResult::refused;
	}

	uint32_t oldDelta= 0;
	int64_t sampleCount= 0;
	if (!readSampleDurations(sttsBody, oldDelta, sampleCount, outError))
		return eMp4StampResult::refused;
	if (sampleCount != expectedSampleCount)
	{
		outError=
			"The track holds " + std::to_string(sampleCount) + " samples, not " + std::to_string(expectedSampleCount);
		return eMp4StampResult::refused;
	}

	const uint64_t duration= (uint64_t)sampleCount * (uint64_t)rate.sampleDelta;
	if ((!bMvhd64 || !bMdhd64 || !bTkhd64) && duration > std::numeric_limits<uint32_t>::max())
	{
		outError= "The movie is too long for its 32-bit durations at this timescale";
		return eMp4StampResult::refused;
	}

	// The originals are kept so a failed write can put them back
	const std::vector<uint8_t> originalMvhd= mvhdBody;
	const std::vector<uint8_t> originalTkhd= tkhdBody;
	const std::vector<uint8_t> originalMdhd= mdhdBody;
	const std::vector<uint8_t> originalStts= sttsBody;

	// The movie timescale follows the track's, so the movie and track durations are one number
	writeU32(mvhdBody.data() + mvhdTimescale, rate.timescale);
	writeU32(mdhdBody.data() + mdhdTimescale, rate.timescale);
	if (bMvhd64)
		writeU64(mvhdBody.data() + mvhdDuration, duration);
	else
		writeU32(mvhdBody.data() + mvhdDuration, (uint32_t)duration);
	if (bMdhd64)
		writeU64(mdhdBody.data() + mdhdDuration, duration);
	else
		writeU32(mdhdBody.data() + mdhdDuration, (uint32_t)duration);
	if (bTkhd64)
		writeU64(tkhdBody.data() + tkhdDuration, duration);
	else
		writeU32(tkhdBody.data() + tkhdDuration, (uint32_t)duration);

	const uint32_t entryCount= readU32(sttsBody.data() + 4);
	for (uint32_t entry= 0; entry < entryCount; ++entry)
	{
		writeU32(sttsBody.data() + 8 + (size_t)entry * 8 + 4, rate.sampleDelta);
	}

	const bool bWritten= writeBody(file, timing.mvhd, mvhdBody) && writeBody(file, timing.tkhd, tkhdBody)
						 && writeBody(file, timing.mdhd, mdhdBody) && writeBody(file, timing.stts, sttsBody)
						 && (bool)file.flush();
	if (bWritten)
	{
		file.close();
		if (!file.fail())
			return eMp4StampResult::stamped;
	}

	// A partial stamp would leave the timing inconsistent, so the original bodies go back
	file.clear();
	if (!file.is_open())
	{
		file.open(path, std::ios::binary | std::ios::in | std::ios::out);
	}
	const bool bRestored= file.is_open() && writeBody(file, timing.mvhd, originalMvhd)
						  && writeBody(file, timing.tkhd, originalTkhd) && writeBody(file, timing.mdhd, originalMdhd)
						  && writeBody(file, timing.stts, originalStts) && (bool)file.flush();
	if (file.is_open())
	{
		file.close();
	}
	if (bRestored && !file.fail())
	{
		outError= "Could not write the timing to " + path.string() + ", so its own timing was put back";
		return eMp4StampResult::refused;
	}
	outError= "Could not write the timing to " + path.string() + " or put its own timing back";
	return eMp4StampResult::writeFailed;
}
