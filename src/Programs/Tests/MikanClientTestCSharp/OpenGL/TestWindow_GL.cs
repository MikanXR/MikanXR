// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

using System;
using Silk.NET.GLFW;
using Silk.NET.OpenGL;

namespace Mikan
{
	// A GLFW window with an OpenGL 4.1 core context. On Linux the context is made through EGL,
	// since the shared texture writer can only hand a texture to the editor without a copy from
	// an EGL context. On macOS it is the context GLFW makes itself, which is the one the shared
	// texture writer reads as current.
	public unsafe class TestWindow_GL : ITestWindow
	{
		private Glfw _glfw;
		private WindowHandle* _windowHandle;
		private GL _gl;
		private int _width;
		private int _height;

		// Held for the life of the window so the delegate GLFW calls is not collected
		private GlfwCallbacks.CharCallback _charCallback;

		public int Width => _width;
		public int Height => _height;
		public IntPtr NativeHandle => IntPtr.Zero;
		public GL GL => _gl;

		public event Action<char> KeyPressed;

		public TestWindow_GL(string title, int width, int height)
		{
			_width = width;
			_height = height;

			_glfw = Glfw.GetApi();
			if (!_glfw.Init())
			{
				throw new InvalidOperationException("GLFW failed to initialize");
			}

			_glfw.WindowHint(WindowHintClientApi.ClientApi, ClientApi.OpenGL);
			_glfw.WindowHint(WindowHintInt.ContextVersionMajor, 4);
			_glfw.WindowHint(WindowHintInt.ContextVersionMinor, 1);
			_glfw.WindowHint(WindowHintOpenGlProfile.OpenGlProfile, OpenGlProfile.Core);
			_glfw.WindowHint(WindowHintBool.OpenGLForwardCompat, true);
			_glfw.WindowHint(WindowHintBool.Resizable, false);
			if (TestPlatform.IsLinux)
			{
				_glfw.WindowHint(WindowHintContextApi.ContextCreationApi, ContextApi.EglContextApi);
			}

			_windowHandle = _glfw.CreateWindow(width, height, title, null, null);
			if (_windowHandle == null)
			{
				_glfw.Terminate();
				throw new InvalidOperationException("GLFW failed to create an OpenGL 4.1 window");
			}

			_glfw.MakeContextCurrent(_windowHandle);
			_glfw.SwapInterval(1);

			_charCallback = OnChar;
			_glfw.SetCharCallback(_windowHandle, _charCallback);

			_gl = GL.GetApi(symbolName => _glfw.GetProcAddress(symbolName));
		}

		public void Run(Action updateFrame)
		{
			while (!_glfw.WindowShouldClose(_windowHandle))
			{
				_glfw.PollEvents();
				updateFrame();
			}
		}

		public void SwapBuffers()
		{
			_glfw.SwapBuffers(_windowHandle);
		}

		public void Close()
		{
			_glfw.SetWindowShouldClose(_windowHandle, true);
		}

		public void Dispose()
		{
			if (_windowHandle != null)
			{
				_gl?.Dispose();
				_gl = null;

				_glfw.DestroyWindow(_windowHandle);
				_windowHandle = null;
				_glfw.Terminate();
			}
		}

		private void OnChar(WindowHandle* window, uint codepoint)
		{
			KeyPressed?.Invoke((char)codepoint);
		}
	}
}
