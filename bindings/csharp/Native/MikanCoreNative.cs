using System;
using System.Runtime.InteropServices;

namespace MikanXR
{
	// Field-for-field mirror of MikanRenderTargetDescriptor in MikanCoreTypes.h, which the core
	// C API reads and writes directly. Sequential layout means every field has to be present and
	// in the same order: a missing one shifts everything after it, and since
	// Mikan_GetCameraRenderTargetDescriptor takes this as an out parameter, a struct that is
	// short also gets written past its end. Keep this in step with that header.
	[StructLayout(LayoutKind.Sequential)]
	public struct MikanRenderTargetDescriptor_Native
	{
		public MikanColorBufferType color_buffer_type;
		public MikanDepthBufferType depth_buffer_type;
		public MikanShadowBufferType shadow_buffer_type;
		// Size of the color buffer
		public uint width;
		public uint height;
		// Size of the depth and shadow buffers. 0 means same as width/height.
		public uint aux_width;
		public uint aux_height;
		public MikanClientGraphicsApi graphicsAPI;
	};

	public class MikanCoreNative
	{
		// Named without an extension or a prefix, which each runtime adds for its platform:
		// MikanClientCore.dll on Windows, libMikanClientCore.so on Linux, and
		// libMikanClientCore.dylib on macOS
		public const string k_nativeLibrary= "MikanClientCore";

		// UnmanagedType.LPUTF8Str by value. netstandard2.0 does not declare it, and every
		// runtime the assembly loads into (.NET Framework 4.7 and later, .NET, Mono) marshals it.
		public const UnmanagedType k_utf8String= (UnmanagedType)48;

		[global::System.Runtime.InteropServices.UnmanagedFunctionPointer(global::System.Runtime.InteropServices.CallingConvention.Cdecl)]
		public delegate void NativeLogCallback(
			int log_level,
			[global::System.Runtime.InteropServices.MarshalAs(global::System.Runtime.InteropServices.UnmanagedType.LPStr)]
			string log_message);

		[global::System.Runtime.InteropServices.UnmanagedFunctionPointer(global::System.Runtime.InteropServices.CallingConvention.Cdecl)]
		public delegate void NativeTextResponseCallback(
			int request_id,
			[global::System.Runtime.InteropServices.MarshalAs(k_utf8String)]
			string utf8_response_string,
			IntPtr userdata);

		[DllImport(k_nativeLibrary, CharSet = CharSet.Ansi)]
		public static extern int Mikan_Initialize(
			string client_name,
			MikanLogLevel min_log_level,
			NativeLogCallback log_callback,
			out IntPtr out_context);

		[DllImport(k_nativeLibrary)]
		public static extern IntPtr Mikan_GetClientName(IntPtr context);
		public static string GetClientName(IntPtr context)
		{
			return Marshal.PtrToStringAnsi(Mikan_GetClientName(context));
		}

		[DllImport(k_nativeLibrary)]
		public static extern bool Mikan_GetIsInitialized(IntPtr context);

		[DllImport(k_nativeLibrary)]
		public static extern int Mikan_SetGraphicsDeviceInterface(
			IntPtr context,
			MikanClientGraphicsApi api, 
			IntPtr graphicsDeviceInterface);

		[DllImport(k_nativeLibrary)]
		public static extern int Mikan_GetGraphicsDeviceInterface(
			IntPtr context,
			MikanClientGraphicsApi api,
			out IntPtr outGraphicsDeviceInterface);

		[DllImport(k_nativeLibrary)]
		public static extern int Mikan_SetGraphicsCommandQueueInterface(
			IntPtr context,
			MikanClientGraphicsApi api,
			IntPtr graphicsCommandQueueInterface);

		[DllImport(k_nativeLibrary)]
		public static extern int Mikan_GetGraphicsCommandQueueInterface(
			IntPtr context,
			MikanClientGraphicsApi api,
			out IntPtr outGraphicsCommandQueueInterface);

		[DllImport(k_nativeLibrary)]
		public static extern int Mikan_GetCameraRenderTargetDescriptor(
			IntPtr context,
			int camera_id,
			out MikanRenderTargetDescriptor_Native out_descriptor);

		[DllImport(k_nativeLibrary)]
		public static extern int Mikan_AllocateCameraRenderTargetTextures(
			IntPtr context,
			int camera_id,
			ref MikanRenderTargetDescriptor_Native descriptor);

		[DllImport(k_nativeLibrary)]
		public static extern int Mikan_FreeCameraRenderTargetTextures(
			IntPtr context,
			int camera_id);

		[DllImport(k_nativeLibrary)]
		public static extern int Mikan_WriteCameraColorRenderTargetTexture(
			IntPtr context,
			int camera_id,
			IntPtr color_texture);

		[DllImport(k_nativeLibrary)]
		public static extern int Mikan_WriteCameraDepthRenderTargetTexture(
			IntPtr context,
			int camera_id,
			IntPtr depth_texture,
			float z_near,
			float z_far);

		[DllImport(k_nativeLibrary)]
		public static extern int Mikan_WriteCameraShadowRenderTargetTexture(
			IntPtr context,
			int camera_id,
			IntPtr shadow_texture);

		// Marks the buffers written for a camera since the last call as one frame. Called after
		// the frame's write calls and before its PublishCameraRenderTargetTextures request is sent.
		[DllImport(k_nativeLibrary)]
		public static extern int Mikan_PublishCameraRenderTargetTextures(
			IntPtr context,
			int camera_id,
			long frame_index);

		[DllImport(k_nativeLibrary)]
		public static extern IntPtr Mikan_GetCameraPackDepthTextureResourcePtr(
			IntPtr context,
			int camera_id);

		[DllImport(k_nativeLibrary, CharSet = CharSet.Ansi)]
		public static extern int Mikan_Connect(
			IntPtr context,
			string host, 
			string port);

		[DllImport(k_nativeLibrary, CharSet = CharSet.Ansi)]
		public static extern int Mikan_Disconnect(
			IntPtr context,
			UInt16 code,
			string reason);

		[DllImport(k_nativeLibrary)]
		public static extern bool Mikan_GetIsConnected(IntPtr context);

		[DllImport(k_nativeLibrary)]
		public static extern int Mikan_FetchNextEvent(
			IntPtr context,
			UIntPtr utf8_buffer_size,
			[Out] byte[] out_utf8_buffer,
			out UIntPtr out_utf8_bytes_written);

		// The same entry point with a null buffer, which reports the size of the next event in
		// out_utf8_bytes_written without popping it
		[DllImport(k_nativeLibrary)]
		public static extern int Mikan_FetchNextEvent(
			IntPtr context,
			UIntPtr utf8_buffer_size,
			IntPtr out_utf8_buffer,
			out UIntPtr out_utf8_bytes_written);

		[DllImport(k_nativeLibrary)]
		public static extern int Mikan_SendRequestJSON(
			IntPtr context,
			[MarshalAs(k_utf8String)]
			string utf8_request_json);

		[DllImport(k_nativeLibrary)]
		public static extern int Mikan_SetTextResponseCallback(
			IntPtr context,
			NativeTextResponseCallback callback, 
			IntPtr callback_userdata);

		[DllImport(k_nativeLibrary)]
		public static extern int Mikan_Shutdown(IntPtr context);
	}
}