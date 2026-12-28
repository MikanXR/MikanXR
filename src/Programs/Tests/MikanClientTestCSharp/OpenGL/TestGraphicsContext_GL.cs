// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

using System;
using System.Numerics;
using System.Runtime.InteropServices;
using Silk.NET.OpenGL;
using MikanXR;

namespace Mikan
{
	public unsafe class TestGraphicsContext_GL : TestGraphicsContext
	{
		private TestWindow_GL _glWindow;
		private GL _gl;

		// Cube Shader State
		private uint _cubeProgram;
		private int _cubeMvpUniform;
		private uint _cubeVertexArray;
		private uint _cubeVertexBuffer;
		private const int kCubeVertexCount = 36;

		// Quad Texture Shader State
		private uint _quadTextureProgram;
		private uint _quadVertexArray;
		private uint _quadVertexBuffer;

		// Depth Normalize Shader State
		private uint _depthNormalizeProgram;
		private int _depthNormalizeZNearUniform;
		private int _depthNormalizeZFarUniform;

		// Depth Normalize Color Target (intermediate render target for depth visualization)
		private int _depthNormalizeTargetWidth = 0;
		private int _depthNormalizeTargetHeight = 0;
		private uint _depthNormalizeFrameBuffer;
		private uint _depthNormalizeColorTexture;

		// Camera State
		private int _lastRenderedCameraId = -1;

		public TestGraphicsContext_GL(TestApp ownerApp) : base(ownerApp)
		{
			_glWindow = (TestWindow_GL)ownerApp.Window;
			_gl = _glWindow.GL;
		}

		// Graphics API Interface Implementation
		public override MikanClientGraphicsApi GetGraphicsApi()
		{
			return MikanClientGraphicsApi.OpenGL;
		}

		// The OpenGL writer works on whichever context is current on the calling thread
		public override IntPtr GetGraphicsDeviceInterface()
		{
			return IntPtr.Zero;
		}

		public override TestCameraRenderTarget AllocateCameraRenderTarget(int cameraId)
		{
			return new TestCameraRenderTarget_GL(this, _gl, cameraId);
		}

		public override bool Create(int windowWidth, int windowHeight)
		{
			try
			{
				Console.WriteLine($"INFO: OpenGL {_gl.GetStringS(StringName.Version)} on {_gl.GetStringS(StringName.Renderer)}");

				if (!InitializeCubeShader() ||
					!InitializeQuadTextureShader() ||
					!InitializeDepthNormalizeShader())
				{
					Console.WriteLine("ERROR: Failed to initialize shaders");
					return false;
				}

				InitializeCubeGeometry();
				InitializeQuadGeometry();

				return true;
			}
			catch (Exception e)
			{
				Console.WriteLine($"ERROR: Failed to create graphics context: {e.Message}");
				return false;
			}
		}

		// Shader Initialization Methods

		private const string kQuadVertexShader = @"#version 410 core
			layout(location = 0) in vec3 inPosition;
			layout(location = 1) in vec2 inTexCoord;
			out vec2 uv;
			void main()
			{
				gl_Position = vec4(inPosition, 1.0);
				uv = inTexCoord;
			}";

		private bool InitializeCubeShader()
		{
			const string vertexShader = @"#version 410 core
				layout(location = 0) in vec4 inPosition;
				layout(location = 1) in vec4 inColor;
				uniform mat4 worldViewProj;
				out vec4 color;
				void main()
				{
					gl_Position = worldViewProj * inPosition;
					color = inColor;
				}";
			const string fragmentShader = @"#version 410 core
				in vec4 color;
				out vec4 outColor;
				void main()
				{
					outColor = color;
				}";

			if (!CompileProgram("Cube", vertexShader, fragmentShader, out _cubeProgram))
			{
				return false;
			}

			_cubeMvpUniform = _gl.GetUniformLocation(_cubeProgram, "worldViewProj");
			return true;
		}

		private bool InitializeQuadTextureShader()
		{
			const string fragmentShader = @"#version 410 core
				uniform sampler2D inputTexture;
				in vec2 uv;
				out vec4 outColor;
				void main()
				{
					outColor = texture(inputTexture, uv);
				}";

			return CompileProgram("Quad texture", kQuadVertexShader, fragmentShader, out _quadTextureProgram);
		}

		private bool InitializeDepthNormalizeShader()
		{
			// Device depth runs 0 to 1 over clip space -1 to 1, so it is put back in clip space
			// before the projection is inverted
			const string fragmentShader = @"#version 410 core
				uniform sampler2D inputTexture;
				uniform float zNear;
				uniform float zFar;
				in vec2 uv;
				out vec4 outColor;
				void main()
				{
					float depth = texture(inputTexture, uv).r;
					float clipDepth = depth * 2.0 - 1.0;
					float eyeDepth = 2.0 * zFar * zNear / (zFar + zNear - clipDepth * (zFar - zNear));
					float zNorm = (eyeDepth - zNear) / (zFar - zNear);
					outColor = vec4(zNorm, zNorm, zNorm, 1.0);
				}";

			if (!CompileProgram("Depth normalize", kQuadVertexShader, fragmentShader, out _depthNormalizeProgram))
			{
				return false;
			}

			_depthNormalizeZNearUniform = _gl.GetUniformLocation(_depthNormalizeProgram, "zNear");
			_depthNormalizeZFarUniform = _gl.GetUniformLocation(_depthNormalizeProgram, "zFar");
			return true;
		}

		private bool CompileProgram(string name, string vertexSource, string fragmentSource, out uint program)
		{
			program = 0;

			if (!CompileShader(name, ShaderType.VertexShader, vertexSource, out uint vertexShader))
			{
				return false;
			}
			if (!CompileShader(name, ShaderType.FragmentShader, fragmentSource, out uint fragmentShader))
			{
				_gl.DeleteShader(vertexShader);
				return false;
			}

			program = _gl.CreateProgram();
			_gl.AttachShader(program, vertexShader);
			_gl.AttachShader(program, fragmentShader);
			_gl.LinkProgram(program);
			_gl.DeleteShader(vertexShader);
			_gl.DeleteShader(fragmentShader);

			_gl.GetProgram(program, ProgramPropertyARB.LinkStatus, out int linkStatus);
			if (linkStatus == 0)
			{
				Console.WriteLine($"ERROR: {name} program: {_gl.GetProgramInfoLog(program)}");
				_gl.DeleteProgram(program);
				program = 0;
				return false;
			}

			return true;
		}

		private bool CompileShader(string name, ShaderType type, string source, out uint shader)
		{
			shader = _gl.CreateShader(type);
			_gl.ShaderSource(shader, source);
			_gl.CompileShader(shader);

			_gl.GetShader(shader, ShaderParameterName.CompileStatus, out int compileStatus);
			if (compileStatus == 0)
			{
				Console.WriteLine($"ERROR: {name} {type}: {_gl.GetShaderInfoLog(shader)}");
				_gl.DeleteShader(shader);
				shader = 0;
				return false;
			}

			return true;
		}

		// Geometry Initialization Methods

		private void InitializeCubeGeometry()
		{
			// position (vec4) + color (vec4) per vertex
			float[] vertices =
			{
				// Front (Red), Back (Green), Top (Blue), Bottom (Yellow), Left (Magenta), Right (Cyan)
				-1,-1,-1,1, 1,0,0,1,  -1,1,-1,1, 1,0,0,1,  1,1,-1,1, 1,0,0,1,
				-1,-1,-1,1, 1,0,0,1,  1,1,-1,1, 1,0,0,1,  1,-1,-1,1, 1,0,0,1,

				-1,-1,1,1, 0,1,0,1,  1,1,1,1, 0,1,0,1,  -1,1,1,1, 0,1,0,1,
				-1,-1,1,1, 0,1,0,1,  1,-1,1,1, 0,1,0,1,  1,1,1,1, 0,1,0,1,

				-1,1,-1,1, 0,0,1,1,  -1,1,1,1, 0,0,1,1,  1,1,1,1, 0,0,1,1,
				-1,1,-1,1, 0,0,1,1,  1,1,1,1, 0,0,1,1,  1,1,-1,1, 0,0,1,1,

				-1,-1,-1,1, 1,1,0,1,  1,-1,1,1, 1,1,0,1,  -1,-1,1,1, 1,1,0,1,
				-1,-1,-1,1, 1,1,0,1,  1,-1,-1,1, 1,1,0,1,  1,-1,1,1, 1,1,0,1,

				-1,-1,-1,1, 1,0,1,1,  -1,-1,1,1, 1,0,1,1,  -1,1,1,1, 1,0,1,1,
				-1,-1,-1,1, 1,0,1,1,  -1,1,1,1, 1,0,1,1,  -1,1,-1,1, 1,0,1,1,

				1,-1,-1,1, 0,1,1,1,  1,1,1,1, 0,1,1,1,  1,-1,1,1, 0,1,1,1,
				1,-1,-1,1, 0,1,1,1,  1,1,-1,1, 0,1,1,1,  1,1,1,1, 0,1,1,1,
			};

			const uint stride = 8 * sizeof(float);
			CreateVertexArray(vertices, out _cubeVertexArray, out _cubeVertexBuffer);
			_gl.EnableVertexAttribArray(0);
			_gl.VertexAttribPointer(0, 4, VertexAttribPointerType.Float, false, stride, (void*)0);
			_gl.EnableVertexAttribArray(1);
			_gl.VertexAttribPointer(1, 4, VertexAttribPointerType.Float, false, stride, (void*)(4 * sizeof(float)));
			_gl.BindVertexArray(0);
		}

		private void InitializeQuadGeometry()
		{
			// position (vec3) + texture coordinate (vec2) per vertex. A frame buffer texture has
			// its first row at the bottom, so the bottom of the quad takes v = 0.
			float[] vertices =
			{
				 1.0f, -1.0f, 0.0f, 1.0f, 0.0f,
				-1.0f,  1.0f, 0.0f, 0.0f, 1.0f,
				-1.0f, -1.0f, 0.0f, 0.0f, 0.0f,

				 1.0f,  1.0f, 0.0f, 1.0f, 1.0f,
				-1.0f,  1.0f, 0.0f, 0.0f, 1.0f,
				 1.0f, -1.0f, 0.0f, 1.0f, 0.0f,
			};

			const uint stride = 5 * sizeof(float);
			CreateVertexArray(vertices, out _quadVertexArray, out _quadVertexBuffer);
			_gl.EnableVertexAttribArray(0);
			_gl.VertexAttribPointer(0, 3, VertexAttribPointerType.Float, false, stride, (void*)0);
			_gl.EnableVertexAttribArray(1);
			_gl.VertexAttribPointer(1, 2, VertexAttribPointerType.Float, false, stride, (void*)(3 * sizeof(float)));
			_gl.BindVertexArray(0);
		}

		// Leaves the new vertex array bound for the caller to describe its attributes
		private void CreateVertexArray(float[] vertices, out uint vertexArray, out uint vertexBuffer)
		{
			vertexArray = _gl.GenVertexArray();
			_gl.BindVertexArray(vertexArray);

			vertexBuffer = _gl.GenBuffer();
			_gl.BindBuffer(BufferTargetARB.ArrayBuffer, vertexBuffer);
			fixed (float* vertexData = vertices)
			{
				_gl.BufferData(BufferTargetARB.ArrayBuffer, (nuint)(vertices.Length * sizeof(float)), vertexData,
					BufferUsageARB.StaticDraw);
			}
		}

		// Rendering Methods

		private void RenderCube(TestCameraRenderTarget_GL glRenderTarget)
		{
			float time = _ownerApp.TimeSeconds;
			Vector3 cubeOffset = _ownerApp.CubeOffset;

			Vector3 position =
				glRenderTarget.CameraPosition +
				glRenderTarget.CameraForward * cubeOffset.Z +
				glRenderTarget.CameraUp * cubeOffset.Y +
				glRenderTarget.CameraRight * cubeOffset.X;

			Matrix4x4 cubeXform =
				Matrix4x4.CreateScale(0.1f) *
				Matrix4x4.CreateRotationX(time) *
				Matrix4x4.CreateRotationY(time * 2.0f) *
				Matrix4x4.CreateRotationZ(time * 0.7f) *
				Matrix4x4.CreateTranslation(position);
			Matrix4x4 mvp = cubeXform * glRenderTarget.ViewProjectionMatrix;

			_gl.UseProgram(_cubeProgram);
			_gl.UniformMatrix4(_cubeMvpUniform, 1, false, (float*)&mvp);
			_gl.BindVertexArray(_cubeVertexArray);
			_gl.DrawArrays(PrimitiveType.Triangles, 0, kCubeVertexCount);
			_gl.BindVertexArray(0);
			_gl.UseProgram(0);
		}

		private void RenderTextureQuad(uint program, uint texture)
		{
			_gl.Disable(EnableCap.DepthTest);
			_gl.UseProgram(program);
			_gl.ActiveTexture(TextureUnit.Texture0);
			_gl.BindTexture(TextureTarget.Texture2D, texture);
			_gl.Uniform1(_gl.GetUniformLocation(program, "inputTexture"), 0);
			_gl.BindVertexArray(_quadVertexArray);
			_gl.DrawArrays(PrimitiveType.Triangles, 0, 6);
			_gl.BindVertexArray(0);
			_gl.BindTexture(TextureTarget.Texture2D, 0);
			_gl.UseProgram(0);
		}

		private void RenderPackedDepthTexture(TestCameraRenderTarget_GL glRenderTarget, MikanAPI mikanApi)
		{
			// As with the textures handed to the writer, the pointer is to the texture's name
			IntPtr packedDepthTextureNamePtr = mikanApi.GetCameraPackDepthTextureResourcePtr(glRenderTarget.CameraId);

			if (packedDepthTextureNamePtr != IntPtr.Zero)
			{
				RenderTextureQuad(_quadTextureProgram, (uint)Marshal.ReadInt32(packedDepthTextureNamePtr));
			}
		}

		private void RenderNormalizedDepthTexture(TestCameraRenderTarget_GL glRenderTarget)
		{
			if (_depthNormalizeTargetWidth != glRenderTarget.Width || _depthNormalizeTargetHeight != glRenderTarget.Height)
			{
				FreeDepthNormalizeTarget();

				_depthNormalizeColorTexture = _gl.GenTexture();
				_gl.BindTexture(TextureTarget.Texture2D, _depthNormalizeColorTexture);
				_gl.TexImage2D(TextureTarget.Texture2D, 0, InternalFormat.Rgba8, (uint)glRenderTarget.Width,
					(uint)glRenderTarget.Height, 0, PixelFormat.Rgba, PixelType.UnsignedByte, null);
				_gl.TexParameter(TextureTarget.Texture2D, TextureParameterName.TextureMinFilter, (int)GLEnum.Linear);
				_gl.TexParameter(TextureTarget.Texture2D, TextureParameterName.TextureMagFilter, (int)GLEnum.Linear);
				_gl.BindTexture(TextureTarget.Texture2D, 0);

				_depthNormalizeFrameBuffer = _gl.GenFramebuffer();
				_gl.BindFramebuffer(FramebufferTarget.Framebuffer, _depthNormalizeFrameBuffer);
				_gl.FramebufferTexture2D(FramebufferTarget.Framebuffer, FramebufferAttachment.ColorAttachment0,
					TextureTarget.Texture2D, _depthNormalizeColorTexture, 0);

				_depthNormalizeTargetWidth = glRenderTarget.Width;
				_depthNormalizeTargetHeight = glRenderTarget.Height;
			}

			_gl.BindFramebuffer(FramebufferTarget.Framebuffer, _depthNormalizeFrameBuffer);
			_gl.Viewport(0, 0, (uint)_depthNormalizeTargetWidth, (uint)_depthNormalizeTargetHeight);

			_gl.UseProgram(_depthNormalizeProgram);
			_gl.Uniform1(_depthNormalizeZNearUniform, glRenderTarget.ZNear);
			_gl.Uniform1(_depthNormalizeZFarUniform, glRenderTarget.ZFar);
			RenderTextureQuad(_depthNormalizeProgram, glRenderTarget.DepthTexture);
		}

		private void FreeDepthNormalizeTarget()
		{
			if (_depthNormalizeFrameBuffer != 0)
			{
				_gl.DeleteFramebuffer(_depthNormalizeFrameBuffer);
				_depthNormalizeFrameBuffer = 0;
			}
			if (_depthNormalizeColorTexture != 0)
			{
				_gl.DeleteTexture(_depthNormalizeColorTexture);
				_depthNormalizeColorTexture = 0;
			}
			_depthNormalizeTargetWidth = 0;
			_depthNormalizeTargetHeight = 0;
		}

		public override void RenderMainTarget()
		{
			_gl.BindFramebuffer(FramebufferTarget.Framebuffer, 0);
			_gl.Viewport(0, 0, (uint)_window.Width, (uint)_window.Height);
			_gl.ClearColor(0.0f, 0.0f, 1.0f, 1.0f);
			_gl.Clear(ClearBufferMask.ColorBufferBit | ClearBufferMask.DepthBufferBit);

			TestCameraRenderTarget renderTarget = GetCameraRenderTarget(_lastRenderedCameraId);

			if (renderTarget != null)
			{
				var glRenderTarget = (TestCameraRenderTarget_GL)renderTarget;

				switch (_ownerApp.RenderMode)
				{
					case TestRenderMode.Color:
						RenderTextureQuad(_quadTextureProgram, glRenderTarget.ColorTexture);
						break;
					case TestRenderMode.DepthNormalize:
						RenderTextureQuad(_quadTextureProgram, _depthNormalizeColorTexture);
						break;
					case TestRenderMode.PackedDepth:
						RenderPackedDepthTexture(glRenderTarget, _ownerApp.MikanAPI);
						break;
				}
			}

			_glWindow.SwapBuffers();
		}

		public override bool RenderToCameraTarget(TestCameraRenderTarget cameraRenderTarget)
		{
			var glRenderTarget = (TestCameraRenderTarget_GL)cameraRenderTarget;

			RenderCube(glRenderTarget);

			// If we're in depth normalize mode, also render the normalized depth texture for this camera.
			if (_ownerApp.RenderMode == TestRenderMode.DepthNormalize)
			{
				RenderNormalizedDepthTexture(glRenderTarget);
			}

			// Remember the last rendered camera ID
			// We will render this camera in renderMainTarget
			_lastRenderedCameraId = cameraRenderTarget.CameraId;

			return true;
		}

		public override void Dispose()
		{
			RemoveAllCameraRenderTargets(null);

			FreeDepthNormalizeTarget();

			_gl.DeleteProgram(_cubeProgram);
			_gl.DeleteProgram(_quadTextureProgram);
			_gl.DeleteProgram(_depthNormalizeProgram);

			_gl.DeleteVertexArray(_cubeVertexArray);
			_gl.DeleteBuffer(_cubeVertexBuffer);
			_gl.DeleteVertexArray(_quadVertexArray);
			_gl.DeleteBuffer(_quadVertexBuffer);
		}
	}
}
