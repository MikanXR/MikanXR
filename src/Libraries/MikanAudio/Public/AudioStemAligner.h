// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "AudioStemAnchor.h"
#include "AudioStreamFormat.h"

#include <cstdint>
#include <deque>
#include <vector>

class IAudioFrameSink;

// Turns timestamped capture buffers into a stem whose frame 0 is the sample at
// plate zero. A late buffer past the gap threshold, or a discontinuity, gets
// silence for the frames it missed. An early buffer past the threshold is kept
// whole and moves the expected time back to it. A smaller difference is clock
// drift and is left alone, so no sample is ever dropped or repeated. The newest
// output is held back from the sink for the tail hold, so finish can still cut
// frames that lie past the end time.
class AudioStemAligner
{
public:
	static constexpr int64_t k_defaultGapThresholdUs= 20000;
	static constexpr int64_t k_defaultPreRollUs= 5000000;
	static constexpr int64_t k_defaultTailHoldUs= 1000000;

	// The sink is not owned and outlives the aligner
	AudioStemAligner(const AudioStreamFormat& format, IAudioFrameSink* sink,
					 int64_t gapThresholdUs= k_defaultGapThresholdUs, int64_t preRollUs= k_defaultPreRollUs,
					 int64_t tailHoldUs= k_defaultTailHoldUs);

	// Buffers arrive in capture order. Before plate zero is known they are held, up to
	// the pre-roll, dropping the oldest frames first.
	void pushBuffer(const void* frames, uint64_t frameCount, int64_t firstSampleTimeUs, bool bDiscontinuity);
	// Only the first call counts
	void setPlateZero(int64_t plateZeroUs);
	// Cuts held frames at or past the end time, pads silence up to it when the stream
	// ended early, and hands everything held to the sink. Later buffers are ignored.
	void finish(int64_t endTimeUs);

	bool hasPlateZero() const { return m_bHasPlateZero; }
	bool isFinished() const { return m_bFinished; }
	// Output frames so far, those still held back included
	uint64_t getFramesEmitted() const { return m_framesEmitted; }
	uint64_t getSilenceFramesInserted() const { return m_silenceFramesInserted; }
	// Buffers that arrived earlier than expected by more than the gap threshold. Each is kept whole and
	// re-anchors the expected time to its own timestamp.
	uint64_t getEarlyBufferCount() const { return m_earlyBufferCount; }
	// Output frame index against steady time: frame 0, every whole second of frames, after every gap fill
	// and at every early buffer
	const std::vector<AudioStemAnchor>& getAnchors() const { return m_anchors; }

private:
	struct HeldBuffer
	{
		std::vector<uint8_t> bytes;
		uint64_t frameCount= 0;
		int64_t firstSampleTimeUs= 0;
		bool bDiscontinuity= false;
	};

	struct OutputSegment
	{
		// Empty for silence
		std::vector<uint8_t> bytes;
		uint64_t firstFrame= 0;
		uint64_t frameCount= 0;
		int64_t firstFrameTimeUs= 0;
		bool bSilence= false;
	};

	void trimPreRoll();
	void alignBuffer(const uint8_t* bytes, uint64_t frameCount, int64_t firstSampleTimeUs, bool bDiscontinuity);
	void fillGap(uint64_t frameCount, int64_t firstFrameTimeUs, int64_t resumeTimeUs);
	void emitSegment(OutputSegment&& segment);
	void recordAnchor(int64_t frameIndex, int64_t timeUs);
	void trimTailAt(int64_t endTimeUs);
	void releaseHeldOutput(bool bReleaseAll);

	int64_t framesToUs(uint64_t frameCount) const;
	uint64_t usToFrames(int64_t durationUs) const;
	int64_t getExpectedNextTimeUs() const;

	AudioStreamFormat m_format;
	IAudioFrameSink* m_sink= nullptr;
	int64_t m_gapThresholdUs= k_defaultGapThresholdUs;
	uint64_t m_preRollFrames= 0;
	uint64_t m_tailHoldFrames= 0;

	std::deque<HeldBuffer> m_preRoll;
	uint64_t m_preRollHeldFrames= 0;

	std::deque<OutputSegment> m_heldOutput;
	uint64_t m_heldOutputFrames= 0;

	bool m_bHasPlateZero= false;
	bool m_bStarted= false;
	bool m_bFinished= false;
	int64_t m_plateZeroUs= 0;
	// Expected time of the next sample: this anchor advanced at the nominal rate
	uint64_t m_expectedAnchorFrame= 0;
	int64_t m_expectedAnchorTimeUs= 0;
	// Time just past the last output frame, as the buffer timestamps place it
	int64_t m_streamEndTimeUs= 0;

	uint64_t m_framesEmitted= 0;
	uint64_t m_silenceFramesInserted= 0;
	uint64_t m_earlyBufferCount= 0;
	uint64_t m_nextSecondAnchorFrame= 0;
	std::vector<AudioStemAnchor> m_anchors;
};
