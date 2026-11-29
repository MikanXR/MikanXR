#include "SharedTextureWriterBackend.h"

// The writer backends of a platform with no shared texture transport. Each factory hands back
// no backend, which the accessor reports as a failed initialize, so a client's render target
// allocation fails the way it does when a backend cannot open its senders.

ISharedTextureWriterBackendPtr createOpenGLTextureWriter(const SharedTextureWriterContext& /*context*/)
{
	return nullptr;
}

ISharedTextureWriterBackendPtr createDX11TextureWriter(const SharedTextureWriterContext& /*context*/)
{
	return nullptr;
}

ISharedTextureWriterBackendPtr createDX12TextureWriter(const SharedTextureWriterContext& /*context*/)
{
	return nullptr;
}

ISharedTextureWriterBackendPtr createVulkanTextureWriter(const SharedTextureWriterContext& /*context*/)
{
	return nullptr;
}
