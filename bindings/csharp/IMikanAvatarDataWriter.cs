// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

using System;

namespace MikanXR
{
	// Called once when an upload the writer accepted has ended, from the thread that finished it
	public delegate void MikanAvatarUploadCompleted(MikanAPIResult result);

	// The client side of the avatar data buffer: whatever owns the local file a client's avatar
	// poses are appended to while a shot of a take records, keeps each closed shot's file, and
	// uploads them to the editor's recording once the take stops. MikanNativeAvatarDataWriter
	// hands the work to MikanClientCore.dll.
	//
	// MikanAvatarAPI routes the avatar requests here, and none of them reaches the wire. It has
	// checked each call's counts and names before the writer sees it.
	public interface IMikanAvatarDataWriter
	{
		MikanAPIResult OpenAvatarDataBuffer(string recordingId, int shotIndex);
		MikanAPIResult CloseAvatarDataBuffer();

		// The name lists arrive joined with '\n', which no name holds. jointParents holds
		// jointCount entries and restPose seven floats per joint.
		MikanAPIResult RegisterAvatar(
			int avatarId,
			string name,
			string modelSha256,
			int jointCount,
			string jointNames,
			int[] jointParents,
			float[] restPose,
			int morphTargetCount,
			string morphTargetNames);
		MikanAPIResult UnregisterAvatar(int avatarId);

		// The arrays are the router's own, reused from pose to pose, so they can be longer than
		// their counts and are only read during the call. rootTransformRowMajor holds 16 floats.
		MikanAPIResult WriteAvatarPose(
			int avatarId,
			long clientFrameIndex,
			float[] rootTransformRowMajor,
			float[] jointPoses,
			int jointFloatCount,
			float[] morphWeights,
			int morphCount);

		// Uploads every closed buffer of the recording, one shot after another. On Success,
		// onCompleted is called once when every upload has ended, with Success only when each one
		// succeeded. On any other result it is never called.
		MikanAPIResult UploadAvatarDataBuffer(
			string httpBaseUrl,
			string recordingId,
			MikanAvatarUploadCompleted onCompleted);

		// The body is read from modelPath when it is not empty, and otherwise from modelData,
		// which is copied before the call returns. modelDataSize is never negative.
		MikanAPIResult UploadAvatarModel(
			string httpBaseUrl,
			string recordingId,
			string modelSha256,
			string modelPath,
			IntPtr modelData,
			long modelDataSize,
			MikanAvatarUploadCompleted onCompleted);
	}
}
