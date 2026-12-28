// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

using System;

namespace MikanXR
{
	// The client side of the shared texture seam: whatever owns the Spout senders the editor
	// reads a camera's color, depth and shadow buffers from. MikanNativeRenderTargetWriter hands
	// the work to MikanClientCore.dll. A managed client supplies its own, writing senders named
	// "<clientId>_camera<N>_color", "_depth" and "_shadow" through whatever Spout library its
	// engine already carries. On macOS the senders are Syphon servers of the same names.
	//
	// MikanRenderTargetAPI routes the render target requests here before anything reaches the
	// wire, so a client calls MikanAPI.SendRequest with the generated request types either way.
	public interface IMikanRenderTargetWriter
	{
		// May adjust the descriptor to what was actually allocated, which is what the editor is
		// then told.
		MikanAPIResult AllocateRenderTargetTextures(int cameraId, ref MikanRenderTargetDescriptor descriptor);
		MikanAPIResult FreeRenderTargetTextures(int cameraId);

		MikanAPIResult WriteColorRenderTargetTexture(int cameraId, IntPtr apiTexturePtr);
		MikanAPIResult WriteDepthRenderTargetTexture(int cameraId, IntPtr apiTexturePtr, float zNear, float zFar);
		MikanAPIResult WriteShadowRenderTargetTexture(int cameraId, IntPtr apiTexturePtr);
	}

	// Implemented by a writer that has to be told where one frame's buffers end, as the native
	// shared texture library does: on Linux it stamps the frame index on the buffers it queues.
	// MikanRenderTargetAPI calls it ahead of sending the publish request. A managed writer whose
	// senders carry no frame boundary does not implement it.
	public interface IMikanRenderTargetPublisher
	{
		MikanAPIResult PublishRenderTargetTextures(int cameraId, long frameIndex);
	}

	// Implemented by a writer whose library wants the client's graphics device handed to it, as
	// the native shared texture library does for Direct3D and Vulkan. A managed writer that
	// borrows its engine's device has no use for these and does not implement it.
	public interface IMikanGraphicsDeviceInterfaces
	{
		MikanAPIResult SetGraphicsDeviceInterface(MikanClientGraphicsApi api, IntPtr graphicsDeviceInterface);
		MikanAPIResult GetGraphicsDeviceInterface(MikanClientGraphicsApi api, out IntPtr outGraphicsDeviceInterface);
		MikanAPIResult SetGraphicsCommandQueueInterface(MikanClientGraphicsApi api, IntPtr graphicsCommandQueueInterface);
		MikanAPIResult GetGraphicsCommandQueueInterface(MikanClientGraphicsApi api, out IntPtr outGraphicsCommandQueueInterface);
		IntPtr GetCameraPackDepthTextureResourcePtr(int cameraId);
	}
}
