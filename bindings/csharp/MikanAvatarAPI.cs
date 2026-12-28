// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

using System;
using System.Collections.Generic;
using System.Text;

namespace MikanXR
{
	// Answers the avatar requests in the client through the installed IMikanAvatarDataWriter.
	// None of them reaches the wire, and UploadAvatarModel could not be serialized in any case,
	// since its pointer field throws. The two uploads answer with a future that completes when
	// the upload ends, from the thread that finished it, as a wire response completes from the
	// transport's receive thread.
	public class MikanAvatarAPI
	{
		private readonly MikanRequestManager _requestManager;
		private readonly Func<string> _getHttpBaseUrl;
		private IMikanAvatarDataWriter _writer;

		// Reused from pose to pose, so a pose written every frame allocates nothing once these
		// have grown to the largest avatar
		private readonly float[] _rootTransformRowMajor= new float[16];
		private float[] _jointPoses= new float[0];
		private float[] _morphWeights= new float[0];

		public MikanAvatarAPI(
			MikanRequestManager requestManager,
			Func<string> getHttpBaseUrl,
			IMikanAvatarDataWriter writer)
		{
			_requestManager= requestManager;
			_getHttpBaseUrl= getHttpBaseUrl;
			_writer= writer;
		}

		public IMikanAvatarDataWriter Writer
		{
			get { return _writer; }
			set { _writer= value; }
		}

		// Returns an invalid future for a request that is not an avatar request, which the
		// caller then sends over the wire as it would any other
		public MikanResponseFuture TryProcessRequest(MikanRequest request)
		{
			if (request is OpenAvatarDataBuffer openRequest)
			{
				return OpenAvatarDataBuffer(openRequest);
			}
			else if (request is CloseAvatarDataBuffer)
			{
				return CloseAvatarDataBuffer();
			}
			else if (request is RegisterAvatar registerRequest)
			{
				return RegisterAvatar(registerRequest);
			}
			else if (request is UnregisterAvatar unregisterRequest)
			{
				return UnregisterAvatar(unregisterRequest);
			}
			else if (request is WriteAvatarPose writeRequest)
			{
				return WriteAvatarPose(writeRequest);
			}
			else if (request is UploadAvatarDataBuffer uploadBufferRequest)
			{
				return UploadAvatarDataBuffer(uploadBufferRequest);
			}
			else if (request is UploadAvatarModel uploadModelRequest)
			{
				return UploadAvatarModel(uploadModelRequest);
			}

			return new MikanResponseFuture();
		}

		private MikanResponseFuture OpenAvatarDataBuffer(OpenAvatarDataBuffer request)
		{
			if (_writer == null)
			{
				return new MikanResponseFuture(MikanAPIResult.RequestFailed);
			}

			return new MikanResponseFuture(_writer.OpenAvatarDataBuffer(request.recording_id ?? "", request.shot_index));
		}

		private MikanResponseFuture CloseAvatarDataBuffer()
		{
			if (_writer == null)
			{
				return new MikanResponseFuture(MikanAPIResult.RequestFailed);
			}

			return new MikanResponseFuture(_writer.CloseAvatarDataBuffer());
		}

		private MikanResponseFuture RegisterAvatar(RegisterAvatar request)
		{
			if (_writer == null)
			{
				return new MikanResponseFuture(MikanAPIResult.RequestFailed);
			}

			if (request.joint_names == null || request.joint_parents == null ||
				request.rest_pose == null || request.morph_target_names == null)
			{
				return new MikanResponseFuture(MikanAPIResult.MalformedParameters);
			}

			int jointCount= request.joint_names.Count;
			if (request.joint_parents.Count != jointCount ||
				request.rest_pose.Count != 7 * jointCount ||
				!TryJoinNames(request.joint_names, out string jointNames) ||
				!TryJoinNames(request.morph_target_names, out string morphTargetNames))
			{
				return new MikanResponseFuture(MikanAPIResult.MalformedParameters);
			}

			MikanAPIResult result= _writer.RegisterAvatar(
				request.avatar_id,
				request.name ?? "",
				request.model_sha256 ?? "",
				jointCount,
				jointNames,
				request.joint_parents.ToArray(),
				request.rest_pose.ToArray(),
				request.morph_target_names.Count,
				morphTargetNames);

			return new MikanResponseFuture(result);
		}

		private MikanResponseFuture UnregisterAvatar(UnregisterAvatar request)
		{
			if (_writer == null)
			{
				return new MikanResponseFuture(MikanAPIResult.RequestFailed);
			}

			return new MikanResponseFuture(_writer.UnregisterAvatar(request.avatar_id));
		}

		private MikanResponseFuture WriteAvatarPose(WriteAvatarPose request)
		{
			if (_writer == null)
			{
				return new MikanResponseFuture(MikanAPIResult.RequestFailed);
			}

			MikanMatrix4f m= request.root_transform;
			if (m == null || request.joint_poses == null || request.morph_weights == null)
			{
				return new MikanResponseFuture(MikanAPIResult.MalformedParameters);
			}

			// MikanMatrix4f is stored column major, x0..x3 being the first column, and the core
			// takes rows
			_rootTransformRowMajor[0]= m.x0;
			_rootTransformRowMajor[1]= m.y0;
			_rootTransformRowMajor[2]= m.z0;
			_rootTransformRowMajor[3]= m.w0;
			_rootTransformRowMajor[4]= m.x1;
			_rootTransformRowMajor[5]= m.y1;
			_rootTransformRowMajor[6]= m.z1;
			_rootTransformRowMajor[7]= m.w1;
			_rootTransformRowMajor[8]= m.x2;
			_rootTransformRowMajor[9]= m.y2;
			_rootTransformRowMajor[10]= m.z2;
			_rootTransformRowMajor[11]= m.w2;
			_rootTransformRowMajor[12]= m.x3;
			_rootTransformRowMajor[13]= m.y3;
			_rootTransformRowMajor[14]= m.z3;
			_rootTransformRowMajor[15]= m.w3;

			int jointFloatCount= CopyToReusedBuffer(request.joint_poses, ref _jointPoses);
			int morphCount= CopyToReusedBuffer(request.morph_weights, ref _morphWeights);

			MikanAPIResult result= _writer.WriteAvatarPose(
				request.avatar_id,
				request.client_frame_index,
				_rootTransformRowMajor,
				_jointPoses,
				jointFloatCount,
				_morphWeights,
				morphCount);

			return new MikanResponseFuture(result);
		}

		private MikanResponseFuture UploadAvatarDataBuffer(UploadAvatarDataBuffer request)
		{
			if (_writer == null)
			{
				return new MikanResponseFuture(MikanAPIResult.RequestFailed);
			}

			string httpBaseUrl= _getHttpBaseUrl != null ? _getHttpBaseUrl() : "";
			if (string.IsNullOrEmpty(httpBaseUrl))
			{
				return new MikanResponseFuture(MikanAPIResult.NotConnected);
			}

			// The future exists before the upload starts, since the writer can finish it at once
			MikanResponseFuture future= _requestManager.AddLocalRequest(request);
			int requestId= request.requestId;

			MikanAPIResult result= _writer.UploadAvatarDataBuffer(
				httpBaseUrl,
				request.recording_id ?? "",
				uploadResult => _requestManager.CompleteLocalRequest(requestId, uploadResult));
			if (result != MikanAPIResult.Success)
			{
				// The callback is never called for an upload that did not start
				_requestManager.CompleteLocalRequest(requestId, result);
			}

			return future;
		}

		private MikanResponseFuture UploadAvatarModel(UploadAvatarModel request)
		{
			if (_writer == null)
			{
				return new MikanResponseFuture(MikanAPIResult.RequestFailed);
			}

			if (request.model_data_size < 0)
			{
				return new MikanResponseFuture(MikanAPIResult.MalformedParameters);
			}

			string httpBaseUrl= _getHttpBaseUrl != null ? _getHttpBaseUrl() : "";
			if (string.IsNullOrEmpty(httpBaseUrl))
			{
				return new MikanResponseFuture(MikanAPIResult.NotConnected);
			}

			MikanResponseFuture future= _requestManager.AddLocalRequest(request);
			int requestId= request.requestId;

			MikanAPIResult result= _writer.UploadAvatarModel(
				httpBaseUrl,
				request.recording_id ?? "",
				request.model_sha256 ?? "",
				request.model_path ?? "",
				request.model_data,
				request.model_data_size,
				uploadResult => _requestManager.CompleteLocalRequest(requestId, uploadResult));
			if (result != MikanAPIResult.Success)
			{
				_requestManager.CompleteLocalRequest(requestId, result);
			}

			return future;
		}

		// Joins a name list into the '\n' separated form the core takes. False when a name holds
		// a '\n' itself, which would split it in two.
		private static bool TryJoinNames(List<string> names, out string joined)
		{
			var builder= new StringBuilder();
			for (int index= 0; index < names.Count; ++index)
			{
				string name= names[index] ?? "";
				if (name.IndexOf('\n') >= 0)
				{
					joined= null;
					return false;
				}

				if (index > 0)
				{
					builder.Append('\n');
				}
				builder.Append(name);
			}

			joined= builder.ToString();
			return true;
		}

		// Grows the buffer only when the list outgrows it, and returns the count copied
		private static int CopyToReusedBuffer(List<float> values, ref float[] buffer)
		{
			if (buffer.Length < values.Count)
			{
				buffer= new float[values.Count];
			}

			values.CopyTo(buffer);
			return values.Count;
		}
	}
}
