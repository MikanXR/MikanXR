// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

// A constant frame rate as an mp4 video track states it: every sample lasts
// sampleDelta ticks of a clock running at timescale ticks per second. The exact
// rate is the rational timescale / sampleDelta.
struct Mp4FrameRate
{
	uint32_t timescale= 0;
	uint32_t sampleDelta= 0;

	bool isValid() const { return timescale > 0 && sampleDelta > 0; }
	double getRate() const { return isValid() ? (double)timescale / (double)sampleDelta : 0.0; }
	// The presentation time of a frame in microseconds, rounded to the nearest
	int64_t getFrameTimeUs(int64_t frameIndex) const;

	// The representable rate nearest targetRate for a movie of frameCount frames. The
	// sample delta is as large as a 32-bit track duration allows, up to
	// k_maxSampleDelta, so the timescale is about three million at 30 fps and the
	// rate is within a fraction of a part per million of the target. Invalid when
	// targetRate is not positive or the movie is too long for a fine timescale.
	static Mp4FrameRate nearest(double targetRate, int64_t frameCount);
	static constexpr uint32_t k_maxSampleDelta= 100000;
	static constexpr uint32_t k_minSampleDelta= 1000;
};

enum class eMp4StampResult : int
{
	stamped,
	// The file keeps its own rate: nothing was written, or a write failed and the
	// original timing was written back
	refused,
	// A write failed and the original timing could not be written back, so the file's
	// timing is not to be trusted
	writeFailed,
};

// Reads and rewrites the timing of an mp4 that holds one video track of uniform
// sample durations, as the take encoder writes. A file of any other shape (another
// track, an edit list, composition offsets, samples of different durations) is
// refused with the reason, and a refused file is left as it was.
namespace Mp4FrameRateStamp
{
// The track's rate and sample count
bool read(const std::filesystem::path& path, Mp4FrameRate& outRate, int64_t& outSampleCount, std::string& outError);
// Rewrites the movie and track timescales, the sample duration, and the three
// durations in place, so every reader sees a constant rate movie at rate. No box
// changes size and no sample moves. Refuses a file whose sample count is not
// expectedSampleCount. A write that fails partway puts the original timing back
// and refuses, so only a failed restore is a write failure.
eMp4StampResult stamp(const std::filesystem::path& path, const Mp4FrameRate& rate, int64_t expectedSampleCount,
					  std::string& outError);
} // namespace Mp4FrameRateStamp
