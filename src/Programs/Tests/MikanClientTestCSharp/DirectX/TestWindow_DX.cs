// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

using System;
using SharpDX.Windows;

namespace Mikan
{
	public class TestWindow_DX : ITestWindow
	{
		private RenderForm _renderForm;

		public int Width => _renderForm.ClientSize.Width;
		public int Height => _renderForm.ClientSize.Height;
		public IntPtr NativeHandle => _renderForm.Handle;

		public event Action<char> KeyPressed;

		public TestWindow_DX(string title, int width, int height)
		{
			_renderForm = new RenderForm(title);
			_renderForm.ClientSize = new System.Drawing.Size(width, height);
			_renderForm.AllowUserResizing = false;
			_renderForm.KeyPress += (sender, e) => KeyPressed?.Invoke(e.KeyChar);
		}

		public void Run(Action updateFrame)
		{
			// Does not return until close event is received
			RenderLoop.Run(_renderForm, () => updateFrame());
		}

		public void Close()
		{
			_renderForm.Close();
		}

		public void Dispose()
		{
			_renderForm?.Dispose();
			_renderForm = null;
		}
	}
}
