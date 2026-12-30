// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#include "RemoteSharedTextureSourceComponent.h"
#include "IMkTexture.h"
#include "RemoteClientInvitation.h"
#include "RemoteClientService.h"

#include "MikanProfiler.h"

namespace
{
bool isUsablePicture(const RemoteClientPicture& picture)
{
	return picture.width > 0 && picture.height > 0
		   && picture.pixels.size() >= (size_t)picture.width * (size_t)picture.height * 4;
}
} // namespace

// -- RemoteSharedTextureSourceDefinition ------
RemoteSharedTextureSourceDefinition::RemoteSharedTextureSourceDefinition()
	: RemoteInvitationTextureSourceDefinition()
{
}

RemoteSharedTextureSourceDefinition::RemoteSharedTextureSourceDefinition(MikanTextureSourceID textureSourceId)
	: RemoteInvitationTextureSourceDefinition(textureSourceId)
{
}

// -- RemoteSharedTextureSourceComponent -----
RemoteSharedTextureSourceComponent::RemoteSharedTextureSourceComponent(MikanObjectWeakPtr owner)
	: RemoteInvitationTextureSourceComponent(owner)
{
}

RemoteSharedTextureSourceComponent::~RemoteSharedTextureSourceComponent()= default;

eRemoteClientInvitationKind RemoteSharedTextureSourceComponent::getInvitationKind() const
{
	return eRemoteClientInvitationKind::picture;
}

void RemoteSharedTextureSourceComponent::update(float deltaSeconds)
{
	RemoteInvitationTextureSourceComponent::update(deltaSeconds);

	// Only a connected client has a picture worth showing. Before that there is none, and
	// after it the last one would stand for a client that has gone.
	if (!hasInvitation() || getInvitationStatus().state != eRemoteClientState::connected)
	{
		freeColorTexture();
		return;
	}

	if (!getInvitation().takeNewestPicture(m_stagingPicture) || !isUsablePicture(m_stagingPicture))
	{
		return;
	}

	MIKAN_PROFILE_SCOPE("RemoteSharedTextureSource: upload color texture");

	const int textureWidth= m_colorTexture ? m_colorTexture->getTextureWidth() : 0;
	const int textureHeight= m_colorTexture ? m_colorTexture->getTextureHeight() : 0;

	if ((int)m_stagingPicture.width != textureWidth || (int)m_stagingPicture.height != textureHeight)
	{
		freeColorTexture();

		m_colorTexture= CreateMkTexture();
		m_colorTexture->setSize((uint16_t)m_stagingPicture.width, (uint16_t)m_stagingPicture.height);
		m_colorTexture->setTextureFormat(MK_RGBA);
		m_colorTexture->setBufferFormat(MK_RGBA);
		// Pictures arrive at video rate, and mipmaps would be rebuilt for each one
		m_colorTexture->setGenerateMipMap(false);
		// A picture is shown the tick it arrives. A pixel buffer object would show the one before it.
		m_colorTexture->setPixelBufferObjectMode(IMkTexture::PixelBufferObjectMode::NoPBO);
		m_colorTexture->createTexture();
	}

	// The picture's first row is its top row, which is the row order every source texture has
	m_colorTexture->copyBufferIntoTexture(m_stagingPicture.pixels.data(),
										  (size_t)m_stagingPicture.width * (size_t)m_stagingPicture.height * 4);
}

void RemoteSharedTextureSourceComponent::onInvitationReleased() { freeColorTexture(); }

void RemoteSharedTextureSourceComponent::freeColorTexture()
{
	if (m_colorTexture)
	{
		m_colorTexture->disposeTexture();
		m_colorTexture= nullptr;
	}
}

// -- Texture Source Interface ---
IMkTexturePtr RemoteSharedTextureSourceComponent::getClientColorSourceTexture(
	MikanCameraID cameraId, eTextureSourceColorType textureSourceColorType, int64_t frameIndex) const
{
	return m_colorTexture;
}
