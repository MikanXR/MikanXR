// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

using System;
using System.Collections.Generic;
using System.IO;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using MikanXR;

namespace Mikan
{
	// -avatar: drives the avatar requests against a take the editor records. Each shot of the
	// recording opens a buffer of its own, where two synthetic avatars register, each frame
	// published for the shot's camera writes one pose per avatar under that frame's index, and
	// the shot's stop closes the buffer. The recording's stop uploads every shot's buffer in one
	// request and both models once, one from memory and one from a file. Every pose is a pure
	// function of the frame index, so a reader of the take can recompute what was written. The
	// data is the C++ test client's, so both clients write the same take. Under --managed the
	// managed writer takes no model from memory, so both models upload from files.
	public class TestAvatarExercise
	{
		// The roots go round a circle in stage space once every CircleFrames frames. Joint 1 of
		// each avatar swings about its Z axis, and the first morph weight oscillates, on shorter
		// periods.
		private const double CircleRadiusMeters = 0.5;
		private const double CircleFrames = 600.0;
		private const double SwingAmplitudeRadians = 0.5;
		private const double SwingFrames = 120.0;
		private const double MorphFrames = 90.0;

		private class SyntheticJoint
		{
			public string Name;
			public int Parent;
			public float[] RestTranslation;
		}

		private class SyntheticAvatar
		{
			public int AvatarId;
			public string Name;
			public SyntheticJoint[] Joints;
			public string[] MorphTargetNames;
			// Where the root starts on the circle, in radians
			public double CirclePhase;
			// Uploaded from a file in the temp directory rather than from memory
			public bool ModelFromFile;
		}

		private static readonly SyntheticAvatar[] s_avatars =
		{
			new SyntheticAvatar
			{
				AvatarId = 1,
				Name = "MikanTestChain",
				Joints = new[]
				{
					new SyntheticJoint { Name = "root", Parent = -1, RestTranslation = new[] { 0f, 0f, 0f } },
					new SyntheticJoint { Name = "spine", Parent = 0, RestTranslation = new[] { 0f, 0.3f, 0f } },
					new SyntheticJoint { Name = "neck", Parent = 1, RestTranslation = new[] { 0f, 0.25f, 0f } },
					new SyntheticJoint { Name = "head", Parent = 2, RestTranslation = new[] { 0f, 0.15f, 0f } }
				},
				MorphTargetNames = new[] { "blink", "smile" },
				CirclePhase = 0.0,
				ModelFromFile = false
			},
			new SyntheticAvatar
			{
				AvatarId = 2,
				Name = "MikanTestPair",
				Joints = new[]
				{
					new SyntheticJoint { Name = "base", Parent = -1, RestTranslation = new[] { 0f, 0f, 0f } },
					new SyntheticJoint { Name = "tip", Parent = 0, RestTranslation = new[] { 0f, 0.5f, 0f } }
				},
				MorphTargetNames = new string[0],
				CirclePhase = Math.PI,
				ModelFromFile = true
			}
		};

		private class PendingUpload
		{
			public string Label;
			public MikanResponseFuture Future;
		}

		private string _recordingId = "";
		private int _recordingCameraId = -1;
		private bool _isBufferOpen = false;

		// Each avatar's model bytes and their SHA-256, made once
		private readonly byte[][] _modelPayloads;
		private readonly string[] _modelSha256s;
		// Where each model is written in the temp directory when it uploads from a file
		private readonly string[] _modelFilePaths;
		// The managed writer reads a model from its file alone
		private readonly bool _modelsFromFiles;

		private readonly List<PendingUpload> _pendingUploads = new List<PendingUpload>();

		public TestAvatarExercise(bool modelsFromFiles)
		{
			_modelsFromFiles = modelsFromFiles;
			_modelPayloads = new byte[s_avatars.Length][];
			_modelSha256s = new string[s_avatars.Length];
			using (SHA256 sha256 = SHA256.Create())
			{
				for (int avatarIndex = 0; avatarIndex < s_avatars.Length; ++avatarIndex)
				{
					// The model file's bytes, the same in the C++ and C# test clients
					byte[] payload = Encoding.UTF8.GetBytes("MikanXR synthetic avatar model " + s_avatars[avatarIndex].Name + "\n");
					_modelPayloads[avatarIndex] = payload;
					_modelSha256s[avatarIndex] = ToLowerHex(sha256.ComputeHash(payload));
				}
			}

			_modelFilePaths = new string[s_avatars.Length];
			for (int avatarIndex = 0; avatarIndex < s_avatars.Length; ++avatarIndex)
			{
				string fileName = "MikanClientTestCSharp_avatar_model_" + s_avatars[avatarIndex].Name + ".vrm";
				_modelFilePaths[avatarIndex] = Path.Combine(Path.GetTempPath(), fileName);
			}
		}

		public void HandleRecordingStarted(MikanAPI mikanAPI, MikanRecordingStartedEvent startedEvent)
		{
			// A start without a stop leaves the earlier recording's buffers closed and not uploaded
			if (_isBufferOpen)
			{
				CloseBuffer(mikanAPI);
			}

			_recordingId = startedEvent.recording_id ?? "";
			_recordingCameraId = -1;

			Console.WriteLine($"INFO: Recording {_recordingId} started");
		}

		public void HandleShotStarted(MikanAPI mikanAPI, MikanRecordingShotStartedEvent shotEvent)
		{
			// A shot start without a stop leaves the earlier shot's buffer closed
			if (_isBufferOpen)
			{
				CloseBuffer(mikanAPI);
			}

			string recordingId = shotEvent.recording_id ?? "";
			if (recordingId != _recordingId)
			{
				Console.WriteLine($"WARNING: Shot of recording {recordingId} arrived during recording {_recordingId}");
				_recordingId = recordingId;
			}
			_recordingCameraId = shotEvent.camera_id;

			Console.WriteLine($"INFO: Shot {shotEvent.shot_index} of recording {_recordingId} started (scene {shotEvent.scene_id}, camera {_recordingCameraId}, {shotEvent.frame_rate} fps)");

			// The client renders every camera, so every shot records its avatars
			MikanAPIResult openResult = mikanAPI.SendRequest(
				new OpenAvatarDataBuffer() { recording_id = _recordingId, shot_index = shotEvent.shot_index }).FetchResponse().resultCode;
			if (openResult != MikanAPIResult.Success)
			{
				Console.WriteLine($"ERROR: OpenAvatarDataBuffer failed ({openResult})");
				return;
			}

			_isBufferOpen = true;
			RegisterAvatars(mikanAPI);
		}

		public void HandleShotStopped(MikanAPI mikanAPI, MikanRecordingShotStoppedEvent shotEvent)
		{
			Console.WriteLine($"INFO: Shot {shotEvent.shot_index} of recording {_recordingId} stopped");

			if (_isBufferOpen)
			{
				CloseBuffer(mikanAPI);
			}
		}

		private void RegisterAvatars(MikanAPI mikanAPI)
		{
			for (int avatarIndex = 0; avatarIndex < s_avatars.Length; ++avatarIndex)
			{
				SyntheticAvatar avatar = s_avatars[avatarIndex];

				var registerRequest = new RegisterAvatar()
				{
					avatar_id = avatar.AvatarId,
					name = avatar.Name,
					model_sha256 = _modelSha256s[avatarIndex]
				};
				foreach (SyntheticJoint joint in avatar.Joints)
				{
					registerRequest.joint_names.Add(joint.Name);
					registerRequest.joint_parents.Add(joint.Parent);

					// Identity rotation (x, y, z, w), then the translation
					registerRequest.rest_pose.AddRange(new[] {
						0f, 0f, 0f, 1f, joint.RestTranslation[0], joint.RestTranslation[1], joint.RestTranslation[2] });
				}
				registerRequest.morph_target_names.AddRange(avatar.MorphTargetNames);

				MikanAPIResult result = mikanAPI.SendRequest(registerRequest).FetchResponse().resultCode;
				if (result == MikanAPIResult.Success)
				{
					Console.WriteLine($"INFO: Registered avatar {avatar.AvatarId} ({avatar.Name}, model {_modelSha256s[avatarIndex]})");
				}
				else
				{
					Console.WriteLine($"ERROR: RegisterAvatar {avatar.AvatarId} failed ({result})");
				}
			}
		}

		// Called beside the publish of each frame a camera renders, with the publish's client frame index
		public void WritePoses(MikanAPI mikanAPI, int cameraId, long clientFrameIndex)
		{
			if (!_isBufferOpen)
			{
				return;
			}

			// Only frames of the recorded camera land in the take
			if (_recordingCameraId != -1 && cameraId != _recordingCameraId)
			{
				return;
			}

			double frame = clientFrameIndex;
			double swingAngle = SwingAmplitudeRadians * Math.Sin(2.0 * Math.PI * frame / SwingFrames);
			float morphWeight = (float)(0.5 + 0.5 * Math.Sin(2.0 * Math.PI * frame / MorphFrames));

			foreach (SyntheticAvatar avatar in s_avatars)
			{
				double circleAngle = 2.0 * Math.PI * frame / CircleFrames + avatar.CirclePhase;

				var poseRequest = new WriteAvatarPose()
				{
					avatar_id = avatar.AvatarId,
					client_frame_index = clientFrameIndex
				};

				// Identity rotation, translated along the circle on the stage floor. The
				// translation is the fourth column, w0..w2.
				poseRequest.root_transform.w0 = (float)(CircleRadiusMeters * Math.Cos(circleAngle));
				poseRequest.root_transform.w1 = 0f;
				poseRequest.root_transform.w2 = (float)(CircleRadiusMeters * Math.Sin(circleAngle));

				for (int jointIndex = 0; jointIndex < avatar.Joints.Length; ++jointIndex)
				{
					SyntheticJoint joint = avatar.Joints[jointIndex];

					// Joint 1 swings about its Z axis, and the others hold their rest rotation
					double halfAngle = jointIndex == 1 ? 0.5 * swingAngle : 0.0;
					poseRequest.joint_poses.Add(0f);
					poseRequest.joint_poses.Add(0f);
					poseRequest.joint_poses.Add((float)Math.Sin(halfAngle));
					poseRequest.joint_poses.Add((float)Math.Cos(halfAngle));
					poseRequest.joint_poses.Add(joint.RestTranslation[0]);
					poseRequest.joint_poses.Add(joint.RestTranslation[1]);
					poseRequest.joint_poses.Add(joint.RestTranslation[2]);
				}

				// The first weight oscillates and the second is its complement
				if (avatar.MorphTargetNames.Length == 2)
				{
					poseRequest.morph_weights.Add(morphWeight);
					poseRequest.morph_weights.Add(1f - morphWeight);
				}

				MikanAPIResult result = mikanAPI.SendRequest(poseRequest).FetchResponse().resultCode;
				if (result != MikanAPIResult.Success)
				{
					Console.WriteLine($"ERROR: WriteAvatarPose {avatar.AvatarId} at client frame {clientFrameIndex} failed ({result})");
				}
			}
		}

		public void HandleRecordingStopped(MikanAPI mikanAPI, MikanRecordingStoppedEvent stoppedEvent)
		{
			Console.WriteLine($"INFO: Recording {stoppedEvent.recording_id} stopped");

			if (_isBufferOpen)
			{
				CloseBuffer(mikanAPI);
			}

			if (_recordingId.Length == 0)
			{
				return;
			}

			// One request uploads every shot's buffer
			_pendingUploads.Add(new PendingUpload()
			{
				Label = "avatar data buffers",
				Future = mikanAPI.SendRequest(new UploadAvatarDataBuffer() { recording_id = _recordingId })
			});

			for (int avatarIndex = 0; avatarIndex < s_avatars.Length; ++avatarIndex)
			{
				UploadModel(mikanAPI, avatarIndex);
			}
		}

		private void UploadModel(MikanAPI mikanAPI, int avatarIndex)
		{
			SyntheticAvatar avatar = s_avatars[avatarIndex];
			byte[] payload = _modelPayloads[avatarIndex];

			var uploadRequest = new UploadAvatarModel()
			{
				recording_id = _recordingId,
				model_sha256 = _modelSha256s[avatarIndex]
			};

			string label = "model of " + avatar.Name;
			MikanResponseFuture future;
			if (avatar.ModelFromFile || _modelsFromFiles)
			{
				string modelFilePath = _modelFilePaths[avatarIndex];
				File.WriteAllBytes(modelFilePath, payload);

				uploadRequest.model_path = modelFilePath;
				label += " from " + modelFilePath;
				if (!avatar.ModelFromFile)
				{
					Console.WriteLine($"INFO: The model of {avatar.Name} uploads from a file, since the managed writer takes no model from memory");
				}
				future = mikanAPI.SendRequest(uploadRequest);
			}
			else
			{
				// The SDK copies the bytes before the request returns, so they are pinned only
				// for the call
				GCHandle pin = GCHandle.Alloc(payload, GCHandleType.Pinned);
				try
				{
					uploadRequest.model_data = pin.AddrOfPinnedObject();
					uploadRequest.model_data_size = payload.Length;
					label += " from memory";
					future = mikanAPI.SendRequest(uploadRequest);
				}
				finally
				{
					pin.Free();
				}
			}

			_pendingUploads.Add(new PendingUpload() { Label = label, Future = future });
		}

		private void CloseBuffer(MikanAPI mikanAPI)
		{
			MikanAPIResult result = mikanAPI.SendRequest(new CloseAvatarDataBuffer()).FetchResponse().resultCode;
			if (result != MikanAPIResult.Success)
			{
				Console.WriteLine($"ERROR: CloseAvatarDataBuffer failed ({result})");
			}

			_isBufferOpen = false;
		}

		public void HandleDisconnected(MikanAPI mikanAPI)
		{
			// The recording cannot be uploaded to an editor that is gone
			if (_isBufferOpen)
			{
				CloseBuffer(mikanAPI);
			}
		}

		// Logs the uploads that have finished
		public void Update()
		{
			for (int index = _pendingUploads.Count - 1; index >= 0; --index)
			{
				PendingUpload upload = _pendingUploads[index];
				if (upload.Future.TryFetchResponse(out MikanResponse response))
				{
					if (response.resultCode == MikanAPIResult.Success)
					{
						Console.WriteLine($"INFO: Uploaded {upload.Label}");
					}
					else
					{
						Console.WriteLine($"ERROR: Upload of {upload.Label} failed ({response.resultCode})");
					}

					_pendingUploads.RemoveAt(index);
				}
			}
		}

		public void Dispose(MikanAPI mikanAPI)
		{
			if (_isBufferOpen)
			{
				CloseBuffer(mikanAPI);
			}

			// The SDK cancels the uploads still under way when it shuts down
			if (_pendingUploads.Count > 0)
			{
				Console.WriteLine($"WARNING: {_pendingUploads.Count} uploads unfinished at exit");
				_pendingUploads.Clear();
			}

			foreach (string modelFilePath in _modelFilePaths)
			{
				try
				{
					File.Delete(modelFilePath);
				}
				catch (IOException)
				{
					// Left for the temp directory's own cleanup
				}
			}
		}

		private static string ToLowerHex(byte[] bytes)
		{
			var builder = new StringBuilder(bytes.Length * 2);
			foreach (byte value in bytes)
			{
				builder.Append(value.ToString("x2"));
			}

			return builder.ToString();
		}
	}
}
