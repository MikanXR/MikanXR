// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "OutputFrameBlit.h"
#include "IMkFrameBuffer.h"
#include "IMkGraphicsContext.h"
#include "IMkState.h"
#include "IMkTexture.h"
#include "IMkTriangulatedMesh.h"
#include "MkMaterial.h"
#include "MkMaterialInstance.h"
#include "MkScopedObjectBinding.h"
#include "MkShaderConstants.h"
#include "MkStateStack.h"

OutputFrameBlit::OutputFrameBlit(IMkGraphicsContext* graphicsContext, const std::string& frameBufferName,
								 const std::string& scopeName, bool bVFlipped, bool bKeepAlpha)
	: m_graphicsContext(graphicsContext)
	, m_frameBufferName(frameBufferName)
	, m_scopeName(scopeName)
	, m_bVFlipped(bVFlipped)
	, m_bKeepAlpha(bKeepAlpha)
{
}

bool OutputFrameBlit::ensureFrameBuffer(int width, int height)
{
	if (width <= 0 || height <= 0 || m_graphicsContext == nullptr)
		return false;

	if (!m_frameBuffer)
	{
		// 8-bit RGBA, whose color texture reads back through a double pixel buffer object
		m_frameBuffer= createMkFrameBuffer(m_frameBufferName);
		m_frameBuffer->setFrameBufferType(IMkFrameBuffer::eFrameBufferType::COLOR);
		m_frameBuffer->setColorFormat(IMkFrameBuffer::eColorFormat::RGBA);
	}

	// Does nothing when the size is unchanged, otherwise invalidates the resources
	m_frameBuffer->setSize(width, height);
	if (!m_frameBuffer->isValid() && !m_frameBuffer->createResources())
	{
		return false;
	}

	if (!m_quadMesh)
	{
		m_quadMesh= createFullscreenQuadMesh(m_graphicsContext, m_bVFlipped, m_bKeepAlpha);
	}

	m_width= width;
	m_height= height;

	return true;
}

void OutputFrameBlit::release()
{
	m_frameBuffer= nullptr;
	m_quadMesh= nullptr;
	m_width= 0;
	m_height= 0;
}

bool OutputFrameBlit::blitTexture(IMkTexturePtr texture)
{
	if (!texture || !isValid())
		return false;

	MkScopedObjectBinding framebufferBinding(m_graphicsContext->getMkStateStack().getCurrentState(), m_scopeName,
											 m_frameBuffer);
	if (!framebufferBinding)
		return false;

	framebufferBinding.getMkState()->disableFlag(eMkStateFlagType::depthTest);
	if (m_bKeepAlpha)
	{
		// The texture's alpha lands as it is, not blended with what the framebuffer held
		framebufferBinding.getMkState()->disableFlag(eMkStateFlagType::blend);
	}

	MkMaterialInstancePtr materialInstance= m_quadMesh->getMaterialInstance();
	MkMaterialConstPtr material= materialInstance->getMaterial();
	if (auto materialBinding= material->bindMaterial())
	{
		materialInstance->setTextureBySemantic(
			m_bKeepAlpha ? eUniformSemantic::rgbaTexture : eUniformSemantic::rgbTexture, texture);

		if (auto materialInstanceBinding= materialInstance->bindMaterialInstance(materialBinding))
		{
			m_quadMesh->drawElements();
		}
	}

	return true;
}

IMkTexturePtr OutputFrameBlit::getColorTexture() const
{
	return m_frameBuffer ? m_frameBuffer->getColorTexture() : IMkTexturePtr();
}
