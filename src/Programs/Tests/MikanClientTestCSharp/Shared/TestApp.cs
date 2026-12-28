// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

using System;
using System.Diagnostics;
using System.Numerics;
using MikanXR;

namespace Mikan
{
	public enum TestRenderMode
	{
		Color,
		DepthNormalize,
        PackedDepth
    }

	public class TestApp : IDisposable
	{
        private const string CLIENT_NAME = "TestMikanClient";

		private ITestWindow _window;
		private TestGraphicsContext _graphicsContext;
		private TestMikanClient _mikanClient;
		private Stopwatch _clock;
		private long _lastUpdateTimestamp = 0;
		private float _timeSeconds = 0f;
		private bool _shutdownRequested = false;
		public ITestWindow Window => _window;

		// Application settings
		private const int WindowWidth = 1280;
		private const int WindowHeight = 720;

		// Render settings
		private TestRenderMode _renderMode = TestRenderMode.Color;
		private Vector3 _cubeOffset = new Vector3(0, 0, 10);

		public MikanAPI MikanAPI => _mikanClient?.MikanAPI;
        public TestRenderMode RenderMode => _renderMode;
		public Vector3 CubeOffset => _cubeOffset;
		public float TimeSeconds => _timeSeconds;

		// -avatar writes two synthetic avatars' poses into every take the editor records. Null
		// without it.
		private TestAvatarExercise _avatarExercise = null;
		public TestAvatarExercise AvatarExercise => _avatarExercise;

		// --managed runs the client over MikanWebSocketTransport instead of MikanClientCore.dll,
		// which exercises the managed transport against a live editor. That transport carries
		// no shared texture writer, so the run renders locally and publishes nothing. Its avatar
		// requests go to MikanManagedAvatarDataWriter.
		private bool _useManagedTransport = false;

		// -dx and -gl pick the graphics backend. Direct3D exists on Windows only, where it is the
		// default, and OpenGL is the one backend everywhere else.
#if MIKAN_TEST_DIRECTX
		private bool _useOpenGL = false;
#else
		private bool _useOpenGL = true;
#endif

		public TestApp(string[] args)
		{
			_clock = new Stopwatch();

			bool useAvatarExercise = false;
			foreach (string arg in args)
			{
				if (arg == "--managed")
				{
					_useManagedTransport = true;
				}
				else if (arg == "-gl")
				{
					_useOpenGL = true;
				}
				else if (arg == "-dx")
				{
					_useOpenGL = false;
				}
				else if (arg == "-avatar")
				{
					useAvatarExercise = true;
				}
			}

			if (useAvatarExercise)
			{
				_avatarExercise = new TestAvatarExercise(_useManagedTransport);
			}
		}

		public bool Initialize()
		{
			try
			{
				// Create the render window and the graphics context that draws into it
				if (_useOpenGL)
				{
					_window = new TestWindow_GL("Mikan Client Test OpenGL/C#", WindowWidth, WindowHeight);
					_graphicsContext = new TestGraphicsContext_GL(this);
				}
				else
				{
#if MIKAN_TEST_DIRECTX
					_window = new TestWindow_DX("Mikan Client Test D3D11/C#", WindowWidth, WindowHeight);
					_graphicsContext = new TestGraphicsContext_DX(this);
#else
					Console.WriteLine("ERROR: The Direct3D backend is only built on Windows");
					return false;
#endif
				}
				_window.KeyPressed += OnKeyPress;

				if (!_graphicsContext.Create(WindowWidth, WindowHeight))
				{
					Console.WriteLine("ERROR: Failed to create graphics context");
					return false;
				}

				// Create Mikan client
				_mikanClient = new TestMikanClient(_graphicsContext, _useManagedTransport);
				if (!_mikanClient.Initialize(CLIENT_NAME))
				{
					Console.WriteLine("ERROR: Failed to initialize Mikan client");
					return false;
				}

				return true;
			}
			catch (Exception e)
			{
				Console.WriteLine($"ERROR: Failed to initialize: {e.Message}");
				return false;
			}
		}

		public void Run()
		{
			_clock.Start();

			// Does not return until the window has closed
			_window.Run(UpdateLoop);

			_clock.Stop();
		}

		public void Dispose()
		{
			_mikanClient?.Dispose();
			_graphicsContext?.Dispose();
			_window?.Dispose();
		}

		public void RequestShutdown()
		{
			_shutdownRequested = true;
		}

		private void UpdateLoop()
		{
			if (_shutdownRequested)
			{
				_window.Close();
				return;
			}

			// Update timekeeping
			long now = _clock.ElapsedMilliseconds;
			float deltaMilliseconds = now - _lastUpdateTimestamp;
			float deltaSecondsClamped = Math.Min(deltaMilliseconds / 1000.0f, 0.1f);
			_timeSeconds += deltaSecondsClamped;
			_lastUpdateTimestamp = now;

			// Update Mikan client
			_mikanClient?.Update(deltaSecondsClamped);

			// Render the main target
			_graphicsContext?.RenderMainTarget();
		}

		private void OnKeyPress(char keyChar)
		{
			switch (keyChar)
			{
				case '1':
					_renderMode = TestRenderMode.Color;
					Console.WriteLine("Render Mode: Color");
					break;
				case '2':
					_renderMode = TestRenderMode.DepthNormalize;
					Console.WriteLine("Render Mode: Depth Normalize");
					break;
                case '3':
                    _renderMode = TestRenderMode.PackedDepth;
                    Console.WriteLine("Render Mode: Packed Depth");
                    break;
                case 'w':
					_cubeOffset.Z += 0.1f;
					break;
				case 's':
					_cubeOffset.Z -= 0.1f;
					break;
				case 'a':
					_cubeOffset.X -= 0.1f;
					break;
				case 'd':
					_cubeOffset.X += 0.1f;
					break;
				case 'q':
					_cubeOffset.Y += 0.1f;
					break;
				case 'e':
					_cubeOffset.Y -= 0.1f;
					break;
			}
		}
	}
}
