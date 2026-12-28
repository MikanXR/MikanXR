// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;

namespace MikanXR
{
	// The avatar data buffer inside MikanClientCore.dll, reached through the native transport's
	// context. The native library owns the buffer's file and the worker that uploads it.
	// Unity 6.5 and later ask a type with statics to say whether they reset when play mode
	// starts. The callback delegate is kept. Outside Unity the symbol is never defined.
#if UNITY_6000_5_OR_NEWER
	[global::Unity.Scripting.LifecycleManagement.NoAutoStaticsCleanup]
#endif
	public class MikanNativeAvatarDataWriter : IMikanAvatarDataWriter
	{
		// One delegate serves every upload and lives as long as the process, since the native
		// worker calls it after the call that handed it over has returned. Each upload's own
		// completion travels in the userdata as a GCHandle, freed when the callback fires.
		private static readonly MikanCoreNative.NativeUploadCallback s_uploadCallback= OnUploadCompleted;

		private readonly MikanNativeTransport _transport;

		public MikanNativeAvatarDataWriter(MikanNativeTransport transport)
		{
			_transport= transport;
		}

		private IntPtr Context => _transport.Context;

		public MikanAPIResult OpenAvatarDataBuffer(string recordingId, int shotIndex)
		{
			return (MikanAPIResult)MikanCoreNative.Mikan_OpenAvatarDataBuffer(Context, recordingId, shotIndex);
		}

		public MikanAPIResult CloseAvatarDataBuffer()
		{
			return (MikanAPIResult)MikanCoreNative.Mikan_CloseAvatarDataBuffer(Context);
		}

		public MikanAPIResult RegisterAvatar(
			int avatarId,
			string name,
			string modelSha256,
			int jointCount,
			string jointNames,
			int[] jointParents,
			float[] restPose,
			int morphTargetCount,
			string morphTargetNames)
		{
			// Everything the descriptor points at stays pinned until the call returns
			var pins= new List<GCHandle>(6);
			try
			{
				var descriptor= new MikanAvatarDescriptor_Native()
				{
					avatar_id= avatarId,
					name= Pin(pins, ToNullTerminatedUtf8(name)),
					model_sha256= Pin(pins, ToNullTerminatedUtf8(modelSha256)),
					joint_count= (uint)jointCount,
					joint_names= Pin(pins, ToNullTerminatedUtf8(jointNames)),
					joint_parents= jointCount > 0 ? Pin(pins, jointParents) : IntPtr.Zero,
					rest_pose= jointCount > 0 ? Pin(pins, restPose) : IntPtr.Zero,
					morph_target_count= (uint)morphTargetCount,
					morph_target_names= Pin(pins, ToNullTerminatedUtf8(morphTargetNames))
				};

				return (MikanAPIResult)MikanCoreNative.Mikan_RegisterAvatar(Context, ref descriptor);
			}
			finally
			{
				foreach (GCHandle pin in pins)
				{
					pin.Free();
				}
			}
		}

		public MikanAPIResult UnregisterAvatar(int avatarId)
		{
			return (MikanAPIResult)MikanCoreNative.Mikan_UnregisterAvatar(Context, avatarId);
		}

		public MikanAPIResult WriteAvatarPose(
			int avatarId,
			long clientFrameIndex,
			float[] rootTransformRowMajor,
			float[] jointPoses,
			int jointFloatCount,
			float[] morphWeights,
			int morphCount)
		{
			return (MikanAPIResult)MikanCoreNative.Mikan_WriteAvatarPose(
				Context, avatarId, clientFrameIndex, rootTransformRowMajor,
				jointPoses, (uint)jointFloatCount, morphWeights, (uint)morphCount);
		}

		public MikanAPIResult UploadAvatarDataBuffer(
			string httpBaseUrl,
			string recordingId,
			MikanAvatarUploadCompleted onCompleted)
		{
			IntPtr userdata= GCHandle.ToIntPtr(GCHandle.Alloc(onCompleted));

			var result= (MikanAPIResult)MikanCoreNative.Mikan_UploadAvatarDataBuffer(
				Context, httpBaseUrl, recordingId, s_uploadCallback, userdata);
			if (result != MikanAPIResult.Success)
			{
				// The callback is never called for an upload that did not start
				GCHandle.FromIntPtr(userdata).Free();
			}

			return result;
		}

		public MikanAPIResult UploadAvatarModel(
			string httpBaseUrl,
			string recordingId,
			string modelSha256,
			string modelPath,
			IntPtr modelData,
			long modelDataSize,
			MikanAvatarUploadCompleted onCompleted)
		{
			IntPtr userdata= GCHandle.ToIntPtr(GCHandle.Alloc(onCompleted));

			var result= (MikanAPIResult)MikanCoreNative.Mikan_UploadAvatarModel(
				Context, httpBaseUrl, recordingId, modelSha256, modelPath,
				modelData, (ulong)modelDataSize, s_uploadCallback, userdata);
			if (result != MikanAPIResult.Success)
			{
				GCHandle.FromIntPtr(userdata).Free();
			}

			return result;
		}

		// Runs on the native upload worker thread
		private static void OnUploadCompleted(int result, IntPtr userdata)
		{
			GCHandle handle= GCHandle.FromIntPtr(userdata);
			var onCompleted= handle.Target as MikanAvatarUploadCompleted;
			handle.Free();

			onCompleted?.Invoke((MikanAPIResult)result);
		}

		private static IntPtr Pin(List<GCHandle> pins, object blittableArray)
		{
			GCHandle pin= GCHandle.Alloc(blittableArray, GCHandleType.Pinned);
			pins.Add(pin);

			return pin.AddrOfPinnedObject();
		}

		private static byte[] ToNullTerminatedUtf8(string text)
		{
			string value= text ?? "";
			byte[] bytes= new byte[Encoding.UTF8.GetByteCount(value) + 1];
			Encoding.UTF8.GetBytes(value, 0, value.Length, bytes, 0);

			return bytes;
		}
	}
}
