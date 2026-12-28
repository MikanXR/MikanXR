// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

using System;

namespace Mikan
{
	// The window a graphics backend draws its main view into. Each backend brings the window
	// its graphics API needs: a WinForms form for Direct3D, a GLFW window for OpenGL.
	public interface ITestWindow : IDisposable
	{
		int Width { get; }
		int Height { get; }

		// The HWND of a WinForms window. Zero for a window whose backend has no use for one.
		IntPtr NativeHandle { get; }

		event Action<char> KeyPressed;

		// Calls updateFrame once per frame and returns once the window has closed
		void Run(Action updateFrame);
		void Close();
	}
}
