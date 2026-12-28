// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "AudioStemAligner.h"
#include "IAudioFrameSink.h"

#include <algorithm>
#include <utility>

AudioStemAligner::AudioStemAligner(const AudioStreamFormat& format, IAudioFrameSink* sink, int64_t gapThresholdUs,
								   int64_t preRollUs, int64_t tailHoldUs)
	: m_format(format)
	, m_sink(sink)
	, m_gapThresholdUs(std::max<int64_t>(gapThresholdUs, 0))
{
	m_preRollFrames= usToFrames(preRollUs);
	m_tailHoldFrames= usToFrames(tailHoldUs);
}

void AudioStemAligner::pushBuffer(const void* frames, uint64_t frameCount, int64_t firstSampleTimeUs,
								  bool bDiscontinuity)
{
	if (m_bFinished || frameCount == 0 || frames == nullptr || !m_format.isValid())
		return;

	const uint8_t* bytes= static_cast<const uint8_t*>(frames);
	if (m_bHasPlateZero)
	{
		alignBuffer(bytes, frameCount, firstSampleTimeUs, bDiscontinuity);
		return;
	}

	HeldBuffer heldBuffer;
	heldBuffer.bytes.assign(bytes, bytes + frameCount * m_format.getBytesPerFrame());
	heldBuffer.frameCount= frameCount;
	heldBuffer.firstSampleTimeUs= firstSampleTimeUs;
	heldBuffer.bDiscontinuity= bDiscontinuity;
	m_preRoll.push_back(std::move(heldBuffer));
	m_preRollHeldFrames+= frameCount;

	trimPreRoll();
}

void AudioStemAligner::setPlateZero(int64_t plateZeroUs)
{
	if (m_bHasPlateZero || m_bFinished)
		return;

	m_bHasPlateZero= true;
	m_plateZeroUs= plateZeroUs;
	m_expectedAnchorFrame= 0;
	m_expectedAnchorTimeUs= plateZeroUs;
	m_streamEndTimeUs= plateZeroUs;

	std::deque<HeldBuffer> preRoll;
	preRoll.swap(m_preRoll);
	m_preRollHeldFrames= 0;
	for (const HeldBuffer& heldBuffer : preRoll)
	{
		alignBuffer(heldBuffer.bytes.data(), heldBuffer.frameCount, heldBuffer.firstSampleTimeUs,
					heldBuffer.bDiscontinuity);
	}
}

void AudioStemAligner::finish(int64_t endTimeUs)
{
	if (m_bFinished)
		return;

	m_bFinished= true;
	m_preRoll.clear();
	m_preRollHeldFrames= 0;

	// With no plate zero there is no frame 0 to align to
	if (!m_bHasPlateZero)
		return;

	m_bStarted= true;
	trimTailAt(endTimeUs);

	// The stream ended early, as when its device is lost
	if (endTimeUs > m_streamEndTimeUs)
	{
		const uint64_t padFrames= usToFrames(endTimeUs - m_streamEndTimeUs);
		if (padFrames > 0)
		{
			OutputSegment silence;
			silence.firstFrame= m_framesEmitted;
			silence.frameCount= padFrames;
			silence.firstFrameTimeUs= m_streamEndTimeUs;
			silence.bSilence= true;
			m_silenceFramesInserted+= padFrames;
			emitSegment(std::move(silence));
		}
	}

	releaseHeldOutput(true);
}

void AudioStemAligner::trimPreRoll()
{
	const uint32_t bytesPerFrame= m_format.getBytesPerFrame();
	while (m_preRollHeldFrames > m_preRollFrames && !m_preRoll.empty())
	{
		HeldBuffer& oldest= m_preRoll.front();
		const uint64_t excessFrames= m_preRollHeldFrames - m_preRollFrames;
		if (excessFrames >= oldest.frameCount)
		{
			m_preRollHeldFrames-= oldest.frameCount;
			m_preRoll.pop_front();
			continue;
		}

		oldest.bytes.erase(oldest.bytes.begin(), oldest.bytes.begin() + excessFrames * bytesPerFrame);
		oldest.frameCount-= excessFrames;
		oldest.firstSampleTimeUs+= framesToUs(excessFrames);
		m_preRollHeldFrames-= excessFrames;
	}
}

void AudioStemAligner::alignBuffer(const uint8_t* bytes, uint64_t frameCount, int64_t firstSampleTimeUs,
								   bool bDiscontinuity)
{
	const uint32_t bytesPerFrame= m_format.getBytesPerFrame();

	if (!m_bStarted)
	{
		// Frames before plate zero are not part of the stem
		if (firstSampleTimeUs < m_plateZeroUs)
		{
			const uint64_t skipFrames= usToFrames(m_plateZeroUs - firstSampleTimeUs);
			if (skipFrames >= frameCount)
				return;

			bytes+= skipFrames * bytesPerFrame;
			frameCount-= skipFrames;
			firstSampleTimeUs+= framesToUs(skipFrames);
		}

		m_bStarted= true;

		// A stream that starts late is padded from plate zero
		const uint64_t padFrames= firstSampleTimeUs > m_plateZeroUs ? usToFrames(firstSampleTimeUs - m_plateZeroUs) : 0;
		if (padFrames > 0)
		{
			fillGap(padFrames, m_plateZeroUs, firstSampleTimeUs);
		}
		else
		{
			m_expectedAnchorFrame= m_framesEmitted;
			m_expectedAnchorTimeUs= firstSampleTimeUs;
		}
	}
	else
	{
		const int64_t expectedTimeUs= getExpectedNextTimeUs();
		const int64_t lateByUs= firstSampleTimeUs - expectedTimeUs;
		if (lateByUs > m_gapThresholdUs || (bDiscontinuity && lateByUs > 0))
		{
			fillGap(usToFrames(lateByUs), expectedTimeUs, firstSampleTimeUs);
		}
		else if (lateByUs < -m_gapThresholdUs)
		{
			// Kept whole, and the expected time follows it so one backward clock step marks one buffer early
			++m_earlyBufferCount;
			m_expectedAnchorFrame= m_framesEmitted;
			m_expectedAnchorTimeUs= firstSampleTimeUs;
			recordAnchor(static_cast<int64_t>(m_framesEmitted), firstSampleTimeUs);
		}
	}

	OutputSegment segment;
	segment.bytes.assign(bytes, bytes + frameCount * bytesPerFrame);
	segment.firstFrame= m_framesEmitted;
	segment.frameCount= frameCount;
	segment.firstFrameTimeUs= firstSampleTimeUs;
	emitSegment(std::move(segment));
}

void AudioStemAligner::fillGap(uint64_t frameCount, int64_t firstFrameTimeUs, int64_t resumeTimeUs)
{
	if (frameCount > 0)
	{
		OutputSegment silence;
		silence.firstFrame= m_framesEmitted;
		silence.frameCount= frameCount;
		silence.firstFrameTimeUs= firstFrameTimeUs;
		silence.bSilence= true;
		m_silenceFramesInserted+= frameCount;
		emitSegment(std::move(silence));

		recordAnchor(static_cast<int64_t>(m_framesEmitted), resumeTimeUs);
	}

	m_expectedAnchorFrame= m_framesEmitted;
	m_expectedAnchorTimeUs= resumeTimeUs;
}

void AudioStemAligner::emitSegment(OutputSegment&& segment)
{
	const uint64_t segmentEndFrame= segment.firstFrame + segment.frameCount;
	while (m_nextSecondAnchorFrame < segmentEndFrame)
	{
		recordAnchor(static_cast<int64_t>(m_nextSecondAnchorFrame),
					 segment.firstFrameTimeUs + framesToUs(m_nextSecondAnchorFrame - segment.firstFrame));
		m_nextSecondAnchorFrame+= m_format.sampleRate;
	}

	m_framesEmitted= segmentEndFrame;
	m_streamEndTimeUs= segment.firstFrameTimeUs + framesToUs(segment.frameCount);
	m_heldOutputFrames+= segment.frameCount;
	m_heldOutput.push_back(std::move(segment));

	releaseHeldOutput(false);
}

void AudioStemAligner::recordAnchor(int64_t frameIndex, int64_t timeUs)
{
	if (!m_anchors.empty() && m_anchors.back().frameIndex == frameIndex)
	{
		m_anchors.back().timeUs= timeUs;
		return;
	}

	AudioStemAnchor anchor;
	anchor.frameIndex= frameIndex;
	anchor.timeUs= timeUs;
	m_anchors.push_back(anchor);
}

void AudioStemAligner::trimTailAt(int64_t endTimeUs)
{
	// Only output still held back can be cut. What already reached the sink stays.
	bool bTrimmed= false;
	while (!m_heldOutput.empty())
	{
		OutputSegment& newest= m_heldOutput.back();
		const uint64_t keepFrames=
			endTimeUs > newest.firstFrameTimeUs ? usToFrames(endTimeUs - newest.firstFrameTimeUs) : 0;
		if (keepFrames >= newest.frameCount)
			break;

		const uint64_t cutFrames= newest.frameCount - keepFrames;
		m_framesEmitted-= cutFrames;
		m_heldOutputFrames-= cutFrames;
		if (newest.bSilence)
		{
			m_silenceFramesInserted-= cutFrames;
		}
		bTrimmed= true;

		if (keepFrames == 0)
		{
			m_heldOutput.pop_back();
			continue;
		}

		newest.frameCount= keepFrames;
		if (!newest.bSilence)
		{
			newest.bytes.resize(keepFrames * m_format.getBytesPerFrame());
		}
		break;
	}

	if (!bTrimmed)
		return;

	m_streamEndTimeUs= endTimeUs;
	m_anchors.erase(std::remove_if(m_anchors.begin(), m_anchors.end(), [this](const AudioStemAnchor& anchor)
								   { return anchor.frameIndex >= static_cast<int64_t>(m_framesEmitted); }),
					m_anchors.end());

	const uint64_t sampleRate= m_format.sampleRate;
	m_nextSecondAnchorFrame= ((m_framesEmitted + sampleRate - 1) / sampleRate) * sampleRate;
}

void AudioStemAligner::releaseHeldOutput(bool bReleaseAll)
{
	while (!m_heldOutput.empty())
	{
		OutputSegment& oldest= m_heldOutput.front();
		if (!bReleaseAll && m_heldOutputFrames - oldest.frameCount < m_tailHoldFrames)
			break;

		if (m_sink != nullptr)
		{
			if (oldest.bSilence)
			{
				m_sink->appendSilence(oldest.frameCount);
			}
			else
			{
				m_sink->appendFrames(oldest.bytes.data(), oldest.frameCount);
			}
		}

		m_heldOutputFrames-= oldest.frameCount;
		m_heldOutput.pop_front();
	}
}

int64_t AudioStemAligner::framesToUs(uint64_t frameCount) const
{
	const uint64_t sampleRate= m_format.sampleRate;
	if (sampleRate == 0)
		return 0;

	return static_cast<int64_t>((frameCount * 1000000ull + sampleRate / 2) / sampleRate);
}

uint64_t AudioStemAligner::usToFrames(int64_t durationUs) const
{
	if (durationUs <= 0)
		return 0;

	return (static_cast<uint64_t>(durationUs) * m_format.sampleRate + 500000ull) / 1000000ull;
}

int64_t AudioStemAligner::getExpectedNextTimeUs() const
{
	return m_expectedAnchorTimeUs + framesToUs(m_framesEmitted - m_expectedAnchorFrame);
}
