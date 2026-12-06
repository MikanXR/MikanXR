#include "RemoteVideoTextureReceiver.h"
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

bool isWholePicture(const RemoteClientPicture& picture)
{
	return picture.width > 0 && picture.height > 0
		   && picture.pixels.size() >= (size_t)picture.width * (size_t)picture.height * 4;
}
} // namespace

RemoteVideoTextureReceiver::RemoteVideoTextureReceiver(RemoteClientHostHolderPtr hostHolder,
													   RemoteClientInvitationId invitationId)
	: m_hostHolder(std::move(hostHolder))
	, m_invitationId(invitationId)
{
}

IRemoteClientHostPtr RemoteVideoTextureReceiver::getOpenInvitationHost()
{
	IRemoteClientHostPtr host= m_hostHolder ? m_hostHolder->host : IRemoteClientHostPtr();

	RemoteClientStatus status;
	if (host != nullptr && host->getStatus(m_invitationId, status))
	{
		return host;
	}

	m_heldPicture= RemoteClientPicture();
	m_bHoldsPicture= false;
	return IRemoteClientHostPtr();
}

bool RemoteVideoTextureReceiver::getFrameSize(uint32_t& outWidth, uint32_t& outHeight)
{
	if (getOpenInvitationHost() == nullptr || m_lastWidth == 0 || m_lastHeight == 0)
	{
		return false;
	}

	outWidth= m_bHoldsPicture ? m_heldPicture.width : m_lastWidth;
	outHeight= m_bHoldsPicture ? m_heldPicture.height : m_lastHeight;
	return true;
}

bool RemoteVideoTextureReceiver::hasFrame(int64_t frameIndex)
{
	IRemoteClientHostPtr host= getOpenInvitationHost();
	if (host == nullptr)
	{
		return false;
	}

	// A failed take leaves the held picture untouched, so it is taken straight into it
	if (host->takeNewestPicture(m_invitationId, m_bHasTakenPicture, m_lastTakenFrameIndex, m_heldPicture))
	{
		m_bHasTakenPicture= true;
		m_lastTakenFrameIndex= m_heldPicture.frameIndex;
		m_bHoldsPicture= isWholePicture(m_heldPicture);

		if (m_bHoldsPicture)
		{
			m_lastWidth= m_heldPicture.width;
			m_lastHeight= m_heldPicture.height;
		}
	}

	return m_bHoldsPicture;
}

bool RemoteVideoTextureReceiver::receiveFrame(int64_t frameIndex, uint32_t glTextureId)
{
	if (getOpenInvitationHost() == nullptr || !m_bHoldsPicture)
	{
		return false;
	}

	{
		ScopedTextureUploadState uploadState;

		glBindTexture(GL_TEXTURE_2D, (GLuint)glTextureId);
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, (GLsizei)m_heldPicture.width, (GLsizei)m_heldPicture.height, GL_RGBA,
						GL_UNSIGNED_BYTE, m_heldPicture.pixels.data());
	}

	m_bHoldsPicture= false;
	return true;
}

void RemoteVideoTextureReceiver::discardFrame(int64_t frameIndex) { m_bHoldsPicture= false; }
