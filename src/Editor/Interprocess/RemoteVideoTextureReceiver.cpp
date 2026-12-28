// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "RemoteVideoTextureReceiver.h"
#include "ClientFrameTimingLog.h"
#include "MikanServer.h"
#include "MkGL.h"

#include <utility>

namespace
{
// Holds the unpack state and the 2D texture binding a copy changes, and puts them back on
// destruction. The pixels come from client memory, so no unpack buffer may be bound, and the
// rows are packed with no padding.
class ScopedTextureUploadState
{
public:
	ScopedTextureUploadState()
	{
		glGetIntegerv(GL_TEXTURE_BINDING_2D, &m_texture2d);
		glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &m_pixelUnpackBuffer);
		glGetIntegerv(GL_UNPACK_ALIGNMENT, &m_unpackAlignment);
		glGetIntegerv(GL_UNPACK_ROW_LENGTH, &m_unpackRowLength);

		glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
		glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
		glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
	}

	~ScopedTextureUploadState()
	{
		glBindTexture(GL_TEXTURE_2D, (GLuint)m_texture2d);
		glBindBuffer(GL_PIXEL_UNPACK_BUFFER, (GLuint)m_pixelUnpackBuffer);
		glPixelStorei(GL_UNPACK_ALIGNMENT, m_unpackAlignment);
		glPixelStorei(GL_UNPACK_ROW_LENGTH, m_unpackRowLength);
	}

	ScopedTextureUploadState(const ScopedTextureUploadState&)= delete;
	ScopedTextureUploadState& operator=(const ScopedTextureUploadState&)= delete;

private:
	GLint m_texture2d= 0;
	GLint m_pixelUnpackBuffer= 0;
	GLint m_unpackAlignment= 4;
	GLint m_unpackRowLength= 0;
};

bool isWholePlane(const std::vector<uint8_t>& pixels, uint32_t width, uint32_t height)
{
	return width > 0 && height > 0 && pixels.size() >= (size_t)width * (size_t)height * 4;
}
} // namespace

//-- RemoteClientPictureFeed -----
RemoteClientPictureFeed::RemoteClientPictureFeed(RemoteClientHostHolderPtr hostHolder,
												 RemoteClientInvitationId invitationId)
	: m_hostHolder(std::move(hostHolder))
	, m_invitationId(invitationId)
{
}

int RemoteClientPictureFeed::addReader()
{
	const int readerId= m_nextReaderId++;
	m_consumedSerials[readerId]= 0;
	return readerId;
}

void RemoteClientPictureFeed::removeReader(int readerId) { m_consumedSerials.erase(readerId); }

IRemoteClientHostPtr RemoteClientPictureFeed::getOpenInvitationHost()
{
	IRemoteClientHostPtr host= m_hostHolder ? m_hostHolder->host : IRemoteClientHostPtr();

	RemoteClientStatus status;
	if (host != nullptr && host->getStatus(m_invitationId, status))
	{
		return host;
	}

	m_picture= RemoteClientPicture();
	m_bHoldsPicture= false;
	return IRemoteClientHostPtr();
}

bool RemoteClientPictureFeed::isOpen() { return getOpenInvitationHost() != nullptr; }

bool RemoteClientPictureFeed::canTakeNewerPicture() const
{
	if (!m_bHoldsPicture)
	{
		return true;
	}

	bool bAllConsumed= true;
	bool bNoneConsumed= true;
	for (const auto& consumed : m_consumedSerials)
	{
		if (consumed.second == m_pictureSerial)
		{
			bNoneConsumed= false;
		}
		else
		{
			bAllConsumed= false;
		}
	}

	// A reader that never consumes, a buffer the accessor skips for one, must not hold the
	// others to one picture for good
	const bool bHeldTooLong= std::chrono::steady_clock::now() - m_pictureTakenTime > k_longestPictureHold;

	// Read in order, a picture nobody has consumed yet is still waiting its turn
	return bAllConsumed || (bNoneConsumed && !m_bCarriesPublishedIndex) || bHeldTooLong;
}

bool RemoteClientPictureFeed::takePicture(IRemoteClientHost& host)
{
	if (!m_bCarriesPublishedIndex)
	{
		// A failed take leaves the picture untouched, so it is taken straight into it
		return host.takeNewestPicture(m_invitationId, m_bHasTakenPicture, m_lastTakenFrameIndex, m_picture);
	}

	// The newest take leaves its picture with the host, so the first take in order may give
	// the picture already here
	while (host.takeNextPicture(m_invitationId, m_picture))
	{
		if (!m_bHasTakenPicture || m_picture.frameIndex != m_lastTakenFrameIndex)
		{
			return true;
		}
	}

	return false;
}

bool RemoteClientPictureFeed::refresh()
{
	IRemoteClientHostPtr host= getOpenInvitationHost();
	if (host == nullptr)
	{
		return false;
	}

	if (canTakeNewerPicture() && takePicture(*host))
	{
		m_bCarriesPublishedIndex= m_bCarriesPublishedIndex || m_picture.bHasPublishedIndex;
		m_bHasTakenPicture= true;
		m_lastTakenFrameIndex= m_picture.frameIndex;
		m_bHoldsPicture= true;
		m_pictureTakenTime= std::chrono::steady_clock::now();
		++m_pictureSerial;

		// No server runs in a test that drives the feed alone
		MikanServer* mikanServer= MikanServer::getInstance();
		if (mikanServer != nullptr)
		{
			mikanServer->getClientFrameTimingLog()->recordPicture(m_invitationId, m_picture.frameIndex);
		}
	}

	return true;
}

bool RemoteClientPictureFeed::hasUnconsumedPicture(int readerId) const
{
	auto it= m_consumedSerials.find(readerId);
	return m_bHoldsPicture && it != m_consumedSerials.end() && it->second != m_pictureSerial;
}

void RemoteClientPictureFeed::markConsumed(int readerId)
{
	auto it= m_consumedSerials.find(readerId);
	if (it != m_consumedSerials.end() && m_bHoldsPicture)
	{
		it->second= m_pictureSerial;
	}
}

//-- RemoteVideoTextureReceiver -----
RemoteVideoTextureReceiver::RemoteVideoTextureReceiver(RemoteClientPictureFeedPtr feed, eRemoteClientPicturePlane plane)
	: m_feed(std::move(feed))
	, m_plane(plane)
{
	m_readerId= m_feed->addReader();
}

RemoteVideoTextureReceiver::~RemoteVideoTextureReceiver() { m_feed->removeReader(m_readerId); }

bool RemoteVideoTextureReceiver::getPlane(const uint8_t*& outPixels, uint32_t& outWidth, uint32_t& outHeight) const
{
	const RemoteClientPicture& picture= m_feed->getPicture();
	const std::vector<uint8_t>* pixels= &picture.pixels;
	uint32_t width= picture.width;
	uint32_t height= picture.height;

	if (m_plane == eRemoteClientPicturePlane::depth)
	{
		pixels= &picture.depthPixels;
		width= picture.auxWidth;
		height= picture.auxHeight;
	}
	else if (m_plane == eRemoteClientPicturePlane::shadow)
	{
		pixels= &picture.shadowPixels;
		width= picture.auxWidth;
		height= picture.auxHeight;
	}

	if (!isWholePlane(*pixels, width, height))
	{
		return false;
	}

	outPixels= pixels->data();
	outWidth= width;
	outHeight= height;
	return true;
}

bool RemoteVideoTextureReceiver::getFrameSize(uint32_t& outWidth, uint32_t& outHeight)
{
	if (!m_feed->isOpen())
	{
		return false;
	}

	const uint8_t* pixels= nullptr;
	uint32_t width= 0;
	uint32_t height= 0;
	if (m_feed->hasUnconsumedPicture(m_readerId) && getPlane(pixels, width, height))
	{
		m_lastWidth= width;
		m_lastHeight= height;
	}

	if (m_lastWidth == 0 || m_lastHeight == 0)
	{
		return false;
	}

	outWidth= m_lastWidth;
	outHeight= m_lastHeight;
	return true;
}

bool RemoteVideoTextureReceiver::hasFrame(int64_t frameIndex)
{
	if (!m_feed->refresh() || !m_feed->hasUnconsumedPicture(m_readerId))
	{
		return false;
	}

	const uint8_t* pixels= nullptr;
	uint32_t width= 0;
	uint32_t height= 0;
	if (!getPlane(pixels, width, height))
	{
		return false;
	}

	// A picture that says its index is that frame and no other
	if (m_feed->carriesPublishedIndex() && m_feed->getPicture().publishedIndex != frameIndex)
	{
		return false;
	}

	m_lastWidth= width;
	m_lastHeight= height;
	return true;
}

bool RemoteVideoTextureReceiver::announcesFrames() { return m_feed->carriesPublishedIndex(); }

bool RemoteVideoTextureReceiver::peekArrivedFrame(int64_t& outFrameIndex)
{
	if (!m_feed->refresh() || !m_feed->carriesPublishedIndex() || !m_feed->hasUnconsumedPicture(m_readerId))
	{
		return false;
	}

	outFrameIndex= m_feed->getPicture().publishedIndex;
	return true;
}

bool RemoteVideoTextureReceiver::receiveFrame(int64_t frameIndex, uint32_t glTextureId)
{
	const uint8_t* pixels= nullptr;
	uint32_t width= 0;
	uint32_t height= 0;
	if (!m_feed->isOpen() || !m_feed->hasUnconsumedPicture(m_readerId) || !getPlane(pixels, width, height))
	{
		return false;
	}

	{
		ScopedTextureUploadState uploadState;

		glBindTexture(GL_TEXTURE_2D, (GLuint)glTextureId);
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, (GLsizei)width, (GLsizei)height, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
	}

	m_feed->markConsumed(m_readerId);
	return true;
}

void RemoteVideoTextureReceiver::discardFrame(int64_t frameIndex) { m_feed->markConsumed(m_readerId); }
