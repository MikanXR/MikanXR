// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

namespace MikanXR
{
	public partial class MikanAPI
	{
		// The native client over MikanClientCore.dll, with its own shared texture writer and
		// avatar data buffer
		public MikanAPI()
			: this(new MikanNativeTransport(), null)
		{
			_renderTargetAPI.Writer= new MikanNativeRenderTargetWriter((MikanNativeTransport)_transport);
			_avatarAPI.Writer= new MikanNativeAvatarDataWriter((MikanNativeTransport)_transport);
		}
	}
}
