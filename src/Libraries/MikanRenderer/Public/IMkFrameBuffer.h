// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include "MkRendererFwd.h"
#include "MkRendererExport.h"
#include "IMkBindableObject.h"

#include <glm/ext/vector_float4.hpp>

#include <string>
#include <vector>
#include <stdint.h>

class IMkFrameBuffer : public IMkBindableObject
{
public:
	enum class eFrameBufferType
	{
		COLOR,
		DEPTH,
		COLOR_AND_DEPTH,
		// A sampleable depth and stencil texture in the format of a COLOR frame buffer's depth
		// renderbuffer, so copyDepthFromBoundFrameBuffer can copy that depth into it for a shader to read
		DEPTH_STENCIL,
	};

	enum class eColorFormat
	{
		RGB,
		RGBA,
		RGB16,
		RGBA16,
		// Half-float, the only format here that holds values outside [0,1]. A client
		// publishing an HDR color buffer needs this to survive an intermediate pass.
		RGBA16F,
		// Single channel 8-bit, for masks
		R8,
	};

	virtual ~IMkFrameBuffer() {}

	virtual bool isValid() const= 0;

	virtual bool createResources()= 0;
	virtual void disposeResources()= 0;

	virtual void setName(const std::string& name)= 0;
	virtual void setFrameBufferType(eFrameBufferType frameBufferType)= 0;
	virtual void setSize(int width, int height)= 0;
	virtual void setColorFormat(eColorFormat colorFormat)= 0;
	virtual void setClearColor(const glm::vec4& clearColor)= 0;

	// Attach an externally-owned texture as the color render target.
	// If the FBO is already created this does a cheap re-attach via glFramebufferTexture2D;
	// otherwise the texture is stored and used when createResources() is next called.
	// The texture will NOT be deleted by disposeResources().
	virtual void attachColorTexture(IMkTexturePtr texture)= 0;

	// Copy a framebuffer-sized block of depth, starting at (srcX, srcY), from the currently
	// bound framebuffer into this one's depth attachment. Both depth formats must match, so
	// this needs the COLOR type, whose depth/stencil matches the default framebuffer's, or the
	// DEPTH_STENCIL type, whose texture has the same format.
	// Returns false if the copy raised a GL error, which is logged. The block is given in
	// the bound framebuffer's own units: when that is a window's back buffer they are window
	// units, and windowPixelScale is how many pixels each covers.
	virtual bool copyDepthFromBoundFrameBuffer(int srcX, int srcY, float windowPixelScale)= 0;

	virtual std::string getName() const= 0;
	virtual uint32_t getMkFrameBufferId() const= 0;
	virtual int getWidth() const= 0;
	virtual int getHeight() const= 0;
	virtual eColorFormat getColorFormat() const= 0;
	virtual IMkTexturePtr getColorTexture() const= 0;
	virtual IMkTexturePtr getDepthTexture() const= 0;
};

MIKAN_RENDERER_FUNC(IMkFrameBufferPtr) createMkFrameBuffer();
MIKAN_RENDERER_FUNC(IMkFrameBufferPtr) createMkFrameBuffer(const std::string& name);
