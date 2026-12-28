// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

using System;
using System.Numerics;
using System.Runtime.InteropServices;
using Silk.NET.OpenGL;
using MikanXR;

namespace Mikan
{
	public unsafe class TestCameraRenderTarget_GL : TestCameraRenderTarget
	{
		private GL _gl;

		private uint _frameBuffer;
		private uint _colorTexture;
		private uint _depthTexture;

		// The shared texture writer takes an OpenGL texture as a pointer to its name, so each
		// name is kept in unmanaged memory that stays put for as long as the texture exists
		private IntPtr _colorTextureNamePtr = Marshal.AllocHGlobal(sizeof(uint));
		private IntPtr _depthTextureNamePtr = Marshal.AllocHGlobal(sizeof(uint));

		private Matrix4x4 _projMatrix = Matrix4x4.Identity;
		private Matrix4x4 _viewMatrix = Matrix4x4.Identity;
		private Vector3 _cameraPosition = Vector3.Zero;
		private Vector3 _cameraForward = -Vector3.UnitZ;
		private Vector3 _cameraUp = Vector3.UnitY;
		private Vector3 _cameraRight = Vector3.UnitX;

		public uint ColorTexture => _colorTexture;
		public uint DepthTexture => _depthTexture;

		public Matrix4x4 ViewProjectionMatrix => _viewMatrix * _projMatrix;

		public Vector3 CameraPosition => _cameraPosition;
		public Vector3 CameraForward => _cameraForward;
		public Vector3 CameraUp => _cameraUp;
		public Vector3 CameraRight => _cameraRight;

		public TestCameraRenderTarget_GL(TestGraphicsContext ownerContext, GL gl, int cameraId)
			: base(ownerContext, cameraId)
		{
			_gl = gl;
		}

		// Not freed in Dispose, which a reallocation calls on a target that goes on being used
		~TestCameraRenderTarget_GL()
		{
			Marshal.FreeHGlobal(_colorTextureNamePtr);
			Marshal.FreeHGlobal(_depthTextureNamePtr);
		}

		protected override bool CreateGraphicsAPIResources(int textureWidth, int textureHeight)
		{
			_colorTexture = _gl.GenTexture();
			_gl.BindTexture(TextureTarget.Texture2D, _colorTexture);
			_gl.TexImage2D(TextureTarget.Texture2D, 0, InternalFormat.Rgba8, (uint)textureWidth, (uint)textureHeight, 0,
				PixelFormat.Rgba, PixelType.UnsignedByte, null);
			SetTextureSampling(GLEnum.Linear);

			_depthTexture = _gl.GenTexture();
			_gl.BindTexture(TextureTarget.Texture2D, _depthTexture);
			_gl.TexImage2D(TextureTarget.Texture2D, 0, InternalFormat.DepthComponent32f, (uint)textureWidth, (uint)textureHeight, 0,
				PixelFormat.DepthComponent, PixelType.Float, null);
			SetTextureSampling(GLEnum.Nearest);
			_gl.BindTexture(TextureTarget.Texture2D, 0);

			_frameBuffer = _gl.GenFramebuffer();
			_gl.BindFramebuffer(FramebufferTarget.Framebuffer, _frameBuffer);
			_gl.FramebufferTexture2D(FramebufferTarget.Framebuffer, FramebufferAttachment.ColorAttachment0,
				TextureTarget.Texture2D, _colorTexture, 0);
			_gl.FramebufferTexture2D(FramebufferTarget.Framebuffer, FramebufferAttachment.DepthAttachment,
				TextureTarget.Texture2D, _depthTexture, 0);
			bool isComplete = _gl.CheckFramebufferStatus(FramebufferTarget.Framebuffer) == GLEnum.FramebufferComplete;
			_gl.BindFramebuffer(FramebufferTarget.Framebuffer, 0);

			if (!isComplete)
			{
				Console.WriteLine("ERROR: Camera render target frame buffer is incomplete");
				FreeGraphicsAPIResources();
				return false;
			}

			Marshal.WriteInt32(_colorTextureNamePtr, (int)_colorTexture);
			Marshal.WriteInt32(_depthTextureNamePtr, (int)_depthTexture);

			// Remember the size of the render target once created
			_width = textureWidth;
			_height = textureHeight;

			return true;
		}

		private void SetTextureSampling(GLEnum filter)
		{
			_gl.TexParameter(TextureTarget.Texture2D, TextureParameterName.TextureMinFilter, (int)filter);
			_gl.TexParameter(TextureTarget.Texture2D, TextureParameterName.TextureMagFilter, (int)filter);
			_gl.TexParameter(TextureTarget.Texture2D, TextureParameterName.TextureWrapS, (int)GLEnum.ClampToEdge);
			_gl.TexParameter(TextureTarget.Texture2D, TextureParameterName.TextureWrapT, (int)GLEnum.ClampToEdge);
		}

		protected override void BindGraphicsAPIResource()
		{
			_gl.BindFramebuffer(FramebufferTarget.Framebuffer, _frameBuffer);
			_gl.Viewport(0, 0, (uint)_width, (uint)_height);

			_gl.Enable(EnableCap.DepthTest);
			_gl.DepthFunc(DepthFunction.Less);
			_gl.DepthMask(true);

			// Clear the screen
			_gl.ClearColor(0.0f, 0.0f, 0.0f, 0.0f);
			_gl.ClearDepth(1.0);
			_gl.Clear(ClearBufferMask.ColorBufferBit | ClearBufferMask.DepthBufferBit);
		}

		protected override void UnbindGraphicsAPIResource()
		{
			_gl.BindFramebuffer(FramebufferTarget.Framebuffer, 0);
		}

		protected override void FreeGraphicsAPIResources()
		{
			_width = 0;
			_height = 0;

			if (_frameBuffer != 0)
			{
				_gl.DeleteFramebuffer(_frameBuffer);
				_frameBuffer = 0;
			}
			if (_colorTexture != 0)
			{
				_gl.DeleteTexture(_colorTexture);
				_colorTexture = 0;
			}
			if (_depthTexture != 0)
			{
				_gl.DeleteTexture(_depthTexture);
				_depthTexture = 0;
			}
		}

		protected override IntPtr GetGraphicsApiColorTexturePtr()
		{
			return _colorTexture != 0 ? _colorTextureNamePtr : IntPtr.Zero;
		}

		protected override IntPtr GetGraphicsApiDepthTexturePtr()
		{
			return _depthTexture != 0 ? _depthTextureNamePtr : IntPtr.Zero;
		}

		protected override void UpdateCameraViewMatrix(MikanCameraNewFrameEvent newFrameEvent)
		{
			// Mikan's camera pose is right-handed with -Z forward, which is OpenGL's own convention
			_cameraPosition = TestOpenGLMath.ToVector3(newFrameEvent.camera_position);
			_cameraForward = TestOpenGLMath.ToVector3(newFrameEvent.camera_forward);
			_cameraUp = TestOpenGLMath.ToVector3(newFrameEvent.camera_up);
			_cameraRight = Vector3.Normalize(Vector3.Cross(_cameraForward, _cameraUp));

			_viewMatrix = Matrix4x4.CreateLookAt(_cameraPosition, _cameraPosition + _cameraForward, _cameraUp);
			_hasValidViewMatrix = true;
		}

		protected override void UpdateCameraProjectionMatrix(MikanCameraNewFrameEvent newFrameEvent)
		{
			_projMatrix = TestOpenGLMath.CameraIntrinsicsToProjection(
				(float)newFrameEvent.focal_length.x, (float)newFrameEvent.focal_length.y,
				(float)newFrameEvent.principal_point.x, (float)newFrameEvent.principal_point.y,
				newFrameEvent.pixel_size.x, newFrameEvent.pixel_size.y,
				(float)newFrameEvent.z_bounds.x, (float)newFrameEvent.z_bounds.y);
			_hasValidProjMatrix = true;
		}
	}
}
