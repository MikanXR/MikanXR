// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "SharedTextureWriterBackend.h"

// The writer backends a platform has no shared texture transport for. Each factory hands back
// no backend, which the accessor reports as a failed initialize, so a client's render target
// allocation fails the way it does when a backend cannot open its senders.

// Windows builds the OpenGL, Direct3D and Vulkan writers on Spout. Where PipeWire is found the
// OpenGL and Vulkan writers are built on it, and where Syphon is the OpenGL and Metal writers
// are, each in its own file.
#if !defined(_WIN32) && !defined(MIKAN_SHARED_TEXTURE_PIPEWIRE) && !defined(MIKAN_SHARED_TEXTURE_SYPHON)
ISharedTextureWriterBackendPtr createOpenGLTextureWriter(const SharedTextureWriterContext& /*context*/)
{
	return nullptr;
}
#endif

#if !defined(_WIN32)
ISharedTextureWriterBackendPtr createDX11TextureWriter(const SharedTextureWriterContext& /*context*/)
{
	return nullptr;
}

ISharedTextureWriterBackendPtr createDX12TextureWriter(const SharedTextureWriterContext& /*context*/)
{
	return nullptr;
}
#endif

#if !defined(_WIN32) && !defined(MIKAN_SHARED_TEXTURE_PIPEWIRE)
ISharedTextureWriterBackendPtr createVulkanTextureWriter(const SharedTextureWriterContext& /*context*/)
{
	return nullptr;
}
#endif

#if !defined(MIKAN_SHARED_TEXTURE_SYPHON)
ISharedTextureWriterBackendPtr createMetalTextureWriter(const SharedTextureWriterContext& /*context*/)
{
	return nullptr;
}
#endif
