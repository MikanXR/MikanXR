// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "RtpFrameSender.h"
#include "IMkTexture.h"
#include "Logger.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

// The smallest frame the H.264 encoders accept
static constexpr int k_minOutputWidth= 160;
static constexpr int k_minOutputHeight= 64;
static constexpr int k_maxOutputHeight= 4096;

RtpFrameSender::RtpFrameSender(IMkGraphicsContext* graphicsContext)
	: m_readback(graphicsContext, "RTP Output Frame Buffer", "Compositor RTP Output Framebuffer Scope", false)
{
	refreshStatusText();
}

RtpFrameSender::~RtpFrameSender() { stop(); }

void RtpFrameSender::computeOutputSize(int sourceWidth, int sourceHeight, int requestedHeight, int& outWidth,
									   int& outHeight)
{
	if (sourceWidth <= 0 || sourceHeight <= 0)
	{
		outWidth= 0;
		outHeight= 0;
		return;
	}

	int height= requestedHeight > 0 ? requestedHeight : sourceHeight;
	height= std::clamp(height, k_minOutputHeight, k_maxOutputHeight);

	int width= static_cast<int>(std::lround(static_cast<double>(height) * sourceWidth / sourceHeight));
	width= std::max(width, k_minOutputWidth);

	// The encoders take even dimensions only
	outWidth= width & ~1;
	outHeight= height & ~1;
}

bool RtpFrameSender::start(IRtpVideoSenderPtr sender, const Settings& settings, int sourceWidth, int sourceHeight)
{
	stop();

	m_sender= sender;
	m_settings= settings;
	m_bHasFailed= false;
	m_unavailableReason.clear();

	bool bOpened= false;
	if (m_sender)
	{
		bOpened= openSender(sourceWidth, sourceHeight);
	}
	else
	{
		m_unavailableReason= "no RTP sender";
	}

	refreshStatusText();

	return bOpened;
}

void RtpFrameSender::stop()
{
	if (m_sender)
	{
		m_sender->close();
		m_sender= nullptr;
	}
	m_bSenderWasOpen= false;

	m_readback.release();
}

bool RtpFrameSender::getIsStreaming() const { return m_sender && m_sender->getIsOpen(); }

bool RtpFrameSender::setDestinations(const std::vector<RtpDestination>& destinations)
{
	if (!getIsStreaming() || !m_sender->setDestinations(destinations))
		return false;

	// A source size change reopens the sender from these settings
	m_settings.destinations= destinations;
	refreshStatusText();

	return true;
}

void RtpFrameSender::setUnavailable(const std::string& reason)
{
	if (m_unavailableReason != reason)
	{
		m_unavailableReason= reason;
		MIKAN_LOG_WARNING("RtpFrameSender::setUnavailable") << "RTP output unavailable: " << reason;
		refreshStatusText();
	}
}

bool RtpFrameSender::openSender(int sourceWidth, int sourceHeight)
{
	m_sourceWidth= sourceWidth;
	m_sourceHeight= sourceHeight;
	computeOutputSize(sourceWidth, sourceHeight, m_settings.height, m_outputWidth, m_outputHeight);

	if (!m_readback.ensureFrameBuffer(m_outputWidth, m_outputHeight))
	{
		m_bHasFailed= true;
		m_unavailableReason= "output framebuffer failed";
		return false;
	}

	RtpVideoSenderSettings senderSettings;
	senderSettings.width= m_outputWidth;
	senderSettings.height= m_outputHeight;
	senderSettings.bitrateKbps= m_settings.bitrateKbps;
	senderSettings.destinations= m_settings.destinations;

	// The frame rate as a fraction: whole rates as N/1, the broadcast rates as N/1001
	// (29.97 is 30000/1001), which is the form the encoders' rate control expects
	const float fps= m_settings.fps > 0.f ? m_settings.fps : 30.f;
	if (std::fabs(fps - std::round(fps)) < 0.01f)
	{
		senderSettings.fpsNumerator= static_cast<int>(std::lround(fps));
		senderSettings.fpsDenominator= 1;
	}
	else
	{
		senderSettings.fpsNumerator= static_cast<int>(std::lround(fps * 1001.f));
		senderSettings.fpsDenominator= 1001;
	}
	// One second of frames between keyframes
	senderSettings.gopFrames= std::max(1, static_cast<int>(std::lround(fps)));

	if (!m_sender->open(senderSettings))
	{
		m_bHasFailed= true;
		return false;
	}

	m_bSenderWasOpen= true;
	m_fpsWindowSeconds= 0.f;
	m_fpsWindowStartPushed= m_sender->getStatus().framesPushed;
	m_measuredFps= 0.f;

	return true;
}

void RtpFrameSender::writeFrame(IMkTexturePtr compositedTexture)
{
	if (!getIsStreaming() || !compositedTexture || !m_readback.isValid())
		return;

	// The composited frame follows the video source size, so a change reopens the
	// sender with matching caps
	const int sourceWidth= compositedTexture->getTextureWidth();
	const int sourceHeight= compositedTexture->getTextureHeight();
	if (sourceWidth != m_sourceWidth || sourceHeight != m_sourceHeight)
	{
		m_sender->close();
		if (!openSender(sourceWidth, sourceHeight))
		{
			refreshStatusText();
			return;
		}
	}

	// Scale the composite into the output framebuffer
	if (!m_readback.blitTexture(compositedTexture))
		return;

	// The pixels handed back are the previous frame's, and the first call after an
	// open has none, which keeps the readback from waiting on the GPU
	if (m_readback.copyPreviousPixels())
	{
		m_sender->pushFrameRGBA(m_readback.getPixels(), m_readback.getPixelByteCount());
	}
}

void RtpFrameSender::update(float deltaSeconds)
{
	if (m_sender)
	{
		m_sender->update();

		// The sender closes itself after an encoder error, which is final until the
		// settings change
		if (m_bSenderWasOpen && !m_sender->getIsOpen())
		{
			m_bSenderWasOpen= false;
			m_bHasFailed= true;
		}

		m_fpsWindowSeconds+= deltaSeconds;
		if (m_fpsWindowSeconds >= 1.f)
		{
			const uint64_t framesPushed= m_sender->getStatus().framesPushed;
			m_measuredFps= static_cast<float>(framesPushed - m_fpsWindowStartPushed) / m_fpsWindowSeconds;
			m_fpsWindowStartPushed= framesPushed;
			m_fpsWindowSeconds= 0.f;
		}
	}

	refreshStatusText();
}

void RtpFrameSender::refreshStatusText()
{
	std::ostringstream ss;

	if (!m_sender)
	{
		ss << (m_unavailableReason.empty() ? "starting" : m_unavailableReason);
	}
	else if (m_sender->getIsOpen())
	{
		const RtpVideoSenderStatus& status= m_sender->getStatus();
		ss << rtpEncoderTierName(status.tier) << " " << m_outputWidth << "x" << m_outputHeight << " " << std::fixed
		   << std::setprecision(1) << m_measuredFps << " fps to " << m_settings.destinations.size() << " sent "
		   << status.framesPushed << " dropped " << status.framesDropped;
	}
	else
	{
		const std::string& lastError= m_sender->getStatus().lastError;
		ss << (lastError.empty() ? "stopped" : lastError);
	}

	m_statusText= ss.str();
}
