// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Threading;

namespace MikanXR
{
	// The avatar requests are answered in the client and never reach the wire. These drive
	// MikanAPI's routing over a fake transport and a writer that records what it is handed.
	public class MikanAvatarAPIUnitTests
	{
		public bool RunAllTests()
		{
			Console.WriteLine("[MikanAvatarAPIUnitTests]");
			bool success = true;
			success &= TestNoWriterRefusesWithoutSending();
			success &= TestOpenRegisterWriteClose();
			success &= TestRegisterRefusesMalformedLists();
			success &= TestPoseBuffersAreReused();
			success &= TestUploadNeedsHttpBaseUrl();
			success &= TestUploadCompletesFromAnotherThread();
			success &= TestUploadRefusedByWriterCompletesAtOnce();
			success &= TestNativeDescriptorLayouts();
			Console.WriteLine($"  MikanAvatarAPIUnitTests module - {(success ? "PASSED" : "FAILED")}");
			return success;
		}

		// Without a writer every avatar request fails in the client, UploadAvatarModel included,
		// whose pointer field would throw if it were serialized
		private bool TestNoWriterRefusesWithoutSending()
		{
			const string testName = "avatar requests without a writer fail without reaching the wire";
			bool success = true;

			try
			{
				var transport = new MikanAPIUnitTests.FakeTransport();
				var api = MakeApi(transport, null);

				var requests = new List<MikanRequest>
				{
					new OpenAvatarDataBuffer() { recording_id = "take" },
					MakeChainRegistration(),
					new WriteAvatarPose() { avatar_id = 1 },
					new UnregisterAvatar() { avatar_id = 1 },
					new CloseAvatarDataBuffer(),
					new UploadAvatarDataBuffer(),
					new UploadAvatarModel() { model_data = new IntPtr(1), model_data_size = 1 }
				};

				foreach (MikanRequest request in requests)
				{
					MikanResponse response = api.SendRequest(request).FetchResponse(0);
					if (response.resultCode != MikanAPIResult.RequestFailed)
					{
						Console.WriteLine($"    {request.requestTypeName} answered {response.resultCode}");
						success = false;
					}
				}

				success &= transport.LastSentFrame == null;
				Debug.Assert(success, "an avatar request reached the transport");
			}
			catch (Exception e)
			{
				Console.WriteLine($"    {testName} - EXCEPTION: {e.Message}");
				success = false;
			}

			Console.WriteLine($"    {testName} - {(success ? "PASSED" : "FAILED")}");
			return success;
		}

		// The router hands the writer the recording id, the joined names and copied lists, and
		// the root transform in row major order
		private bool TestOpenRegisterWriteClose()
		{
			const string testName = "open, register, write, unregister and close reach the writer";
			bool success = true;

			try
			{
				var transport = new MikanAPIUnitTests.FakeTransport();
				var writer = new RecordingWriter();
				var api = MakeApi(transport, writer);

				success &= Send(api, new OpenAvatarDataBuffer() { recording_id = "take_7", shot_index = 2 }) == MikanAPIResult.Success;
				success &= writer.OpenedRecordingId == "take_7" && writer.OpenedShotIndex == 2;
				Debug.Assert(success, "open did not reach the writer with its shot");

				success &= Send(api, MakeChainRegistration()) == MikanAPIResult.Success;
				success &= writer.RegisteredAvatarId == 1 &&
					writer.RegisteredName == "chain" &&
					writer.RegisteredModelSha256 == new string('a', 64) &&
					writer.RegisteredJointCount == 2 &&
					writer.RegisteredJointNames == "root\ntip" &&
					writer.RegisteredJointParents.Length == 2 &&
					writer.RegisteredJointParents[0] == -1 &&
					writer.RegisteredJointParents[1] == 0 &&
					writer.RegisteredRestPose.Length == 14 &&
					writer.RegisteredRestPose[13] == 0.5f &&
					writer.RegisteredMorphTargetCount == 2 &&
					writer.RegisteredMorphTargetNames == "blink\nsmile";
				Debug.Assert(success, "register did not reach the writer as joined names and arrays");

				var pose = new WriteAvatarPose() { avatar_id = 1, client_frame_index = 42 };
				FillDistinctMatrix(pose.root_transform);
				pose.joint_poses.AddRange(new float[14]);
				pose.joint_poses[3] = 1.0f;
				pose.morph_weights.Add(0.25f);
				pose.morph_weights.Add(0.75f);
				success &= Send(api, pose) == MikanAPIResult.Success;

				// Columns hold x0..x3, y0..y3, z0..z3, w0..w3, so the row major record reads
				// x0, y0, z0, w0 first
				float[] expectedRows =
				{
					1f, 5f, 9f, 13f,
					2f, 6f, 10f, 14f,
					3f, 7f, 11f, 15f,
					4f, 8f, 12f, 16f
				};
				for (int index = 0; index < 16; ++index)
				{
					success &= writer.LastRootTransform[index] == expectedRows[index];
				}
				Debug.Assert(success, "root transform not handed over in row major order");

				success &= writer.LastAvatarId == 1 &&
					writer.LastClientFrameIndex == 42 &&
					writer.LastJointFloatCount == 14 &&
					writer.LastJointPoses[3] == 1.0f &&
					writer.LastMorphCount == 2 &&
					writer.LastMorphWeights[1] == 0.75f;
				Debug.Assert(success, "pose not handed over with its client frame index and counts");

				success &= Send(api, new UnregisterAvatar() { avatar_id = 1 }) == MikanAPIResult.Success;
				success &= writer.UnregisteredAvatarId == 1;
				success &= Send(api, new CloseAvatarDataBuffer()) == MikanAPIResult.Success;
				success &= writer.CloseCount == 1;
				Debug.Assert(success, "unregister or close did not reach the writer");

				success &= transport.LastSentFrame == null;
				Debug.Assert(success, "an avatar request reached the transport");
			}
			catch (Exception e)
			{
				Console.WriteLine($"    {testName} - EXCEPTION: {e.Message}");
				success = false;
			}

			Console.WriteLine($"    {testName} - {(success ? "PASSED" : "FAILED")}");
			return success;
		}

		// Lists whose counts disagree, or a name that holds the separator, are refused before the
		// writer sees them
		private bool TestRegisterRefusesMalformedLists()
		{
			const string testName = "register refuses lists that do not hold their counts";
			bool success = true;

			try
			{
				var writer = new RecordingWriter();
				var api = MakeApi(new MikanAPIUnitTests.FakeTransport(), writer);

				RegisterAvatar shortParents = MakeChainRegistration();
				shortParents.joint_parents.RemoveAt(1);
				success &= Send(api, shortParents) == MikanAPIResult.MalformedParameters;

				RegisterAvatar shortRestPose = MakeChainRegistration();
				shortRestPose.rest_pose.RemoveAt(0);
				success &= Send(api, shortRestPose) == MikanAPIResult.MalformedParameters;

				RegisterAvatar splitJointName = MakeChainRegistration();
				splitJointName.joint_names[1] = "t\nip";
				success &= Send(api, splitJointName) == MikanAPIResult.MalformedParameters;

				RegisterAvatar splitMorphName = MakeChainRegistration();
				splitMorphName.morph_target_names[0] = "bl\nink";
				success &= Send(api, splitMorphName) == MikanAPIResult.MalformedParameters;

				success &= writer.RegisterCount == 0;
				Debug.Assert(success, "a malformed registration reached the writer");
			}
			catch (Exception e)
			{
				Console.WriteLine($"    {testName} - EXCEPTION: {e.Message}");
				success = false;
			}

			Console.WriteLine($"    {testName} - {(success ? "PASSED" : "FAILED")}");
			return success;
		}

		// A pose written every frame reuses the router's buffers, which grow only for a larger
		// avatar
		private bool TestPoseBuffersAreReused()
		{
			const string testName = "pose buffers are reused from pose to pose";
			bool success = true;

			try
			{
				var writer = new RecordingWriter();
				var api = MakeApi(new MikanAPIUnitTests.FakeTransport(), writer);

				var pose = new WriteAvatarPose() { avatar_id = 1 };
				pose.joint_poses.AddRange(new float[14]);
				pose.morph_weights.Add(0.5f);

				Send(api, pose);
				float[] rootTransform = writer.LastRootTransform;
				float[] jointPoses = writer.LastJointPoses;
				float[] morphWeights = writer.LastMorphWeights;

				pose.client_frame_index = 1;
				Send(api, pose);
				success &= ReferenceEquals(rootTransform, writer.LastRootTransform) &&
					ReferenceEquals(jointPoses, writer.LastJointPoses) &&
					ReferenceEquals(morphWeights, writer.LastMorphWeights);
				Debug.Assert(success, "a second pose of the same size allocated new buffers");

				// A smaller avatar keeps the larger buffers, and its count says how much is its own
				var smallPose = new WriteAvatarPose() { avatar_id = 2 };
				smallPose.joint_poses.AddRange(new float[7]);
				Send(api, smallPose);
				success &= ReferenceEquals(jointPoses, writer.LastJointPoses) &&
					writer.LastJointFloatCount == 7 &&
					writer.LastMorphCount == 0;
				Debug.Assert(success, "a smaller pose did not reuse the buffers with its own counts");
			}
			catch (Exception e)
			{
				Console.WriteLine($"    {testName} - EXCEPTION: {e.Message}");
				success = false;
			}

			Console.WriteLine($"    {testName} - {(success ? "PASSED" : "FAILED")}");
			return success;
		}

		// An upload goes to the editor's HTTP server, so it answers NotConnected until the
		// connected event has named the port. A negative model size is refused before that.
		private bool TestUploadNeedsHttpBaseUrl()
		{
			const string testName = "uploads answer NotConnected without an HTTP base url";
			bool success = true;

			try
			{
				var writer = new RecordingWriter();
				var api = MakeApi(new MikanAPIUnitTests.FakeTransport(), writer);

				success &= Send(api, new UploadAvatarDataBuffer()) == MikanAPIResult.NotConnected;
				success &= Send(api, new UploadAvatarModel() { model_path = "model.vrm" }) == MikanAPIResult.NotConnected;
				success &= Send(api, new UploadAvatarModel() { model_data = new IntPtr(1), model_data_size = -1 }) ==
					MikanAPIResult.MalformedParameters;
				success &= writer.UploadCount == 0;
				Debug.Assert(success, "an upload without an HTTP base url reached the writer");
			}
			catch (Exception e)
			{
				Console.WriteLine($"    {testName} - EXCEPTION: {e.Message}");
				success = false;
			}

			Console.WriteLine($"    {testName} - {(success ? "PASSED" : "FAILED")}");
			return success;
		}

		// The future an upload answers with stays open until the writer's completion fires, and
		// then completes from that thread with the upload's result
		private bool TestUploadCompletesFromAnotherThread()
		{
			const string testName = "upload future completes when the writer's completion fires";
			bool success = true;

			try
			{
				var transport = new MikanAPIUnitTests.FakeTransport();
				var writer = new RecordingWriter();
				var api = MakeApi(transport, writer);
				ConnectWithHttpPort(api, transport, 8090);

				MikanResponseFuture bufferFuture = api.SendRequest(new UploadAvatarDataBuffer() { recording_id = "take_7" });
				success &= bufferFuture.IsValid() && !bufferFuture.IsCompleted();
				success &= writer.LastHttpBaseUrl == "http://127.0.0.1:8090" &&
					writer.LastBufferRecordingId == "take_7";
				Debug.Assert(success, "the buffer upload did not start with the HTTP base url and its recording");

				var model = new UploadAvatarModel()
				{
					recording_id = "take_7",
					model_sha256 = new string('b', 64),
					model_data = new IntPtr(0x1000),
					model_data_size = 64
				};
				MikanResponseFuture modelFuture = api.SendRequest(model);
				success &= writer.LastModelRecordingId == "take_7" &&
					writer.LastModelSha256 == new string('b', 64) &&
					writer.LastModelData == new IntPtr(0x1000) &&
					writer.LastModelDataSize == 64;
				Debug.Assert(success, "the model upload did not reach the writer");

				// The native writer fires completions from its upload worker
				var worker = new Thread(() =>
				{
					writer.Completions[0](MikanAPIResult.Success);
					writer.Completions[1](MikanAPIResult.RequestFailed);
				});
				worker.Start();
				worker.Join();

				MikanResponse bufferResponse = bufferFuture.FetchResponse(1000);
				MikanResponse modelResponse = modelFuture.FetchResponse(1000);
				success &= bufferResponse.resultCode == MikanAPIResult.Success &&
					bufferResponse.requestId == 0;
				success &= modelResponse.resultCode == MikanAPIResult.RequestFailed &&
					modelResponse.requestId == 1;
				Debug.Assert(success, "the upload futures did not complete with the upload results");

				success &= transport.LastSentFrame == null;
				Debug.Assert(success, "an upload reached the transport");
			}
			catch (Exception e)
			{
				Console.WriteLine($"    {testName} - EXCEPTION: {e.Message}");
				success = false;
			}

			Console.WriteLine($"    {testName} - {(success ? "PASSED" : "FAILED")}");
			return success;
		}

		// An upload the writer refuses never fires its completion, so the router completes the
		// future itself with the refusal
		private bool TestUploadRefusedByWriterCompletesAtOnce()
		{
			const string testName = "an upload the writer refuses completes at once";
			bool success = true;

			try
			{
				var transport = new MikanAPIUnitTests.FakeTransport();
				var writer = new RecordingWriter() { UploadResult = MikanAPIResult.NoData };
				var api = MakeApi(transport, writer);
				ConnectWithHttpPort(api, transport, 8090);

				MikanResponseFuture future = api.SendRequest(new UploadAvatarDataBuffer());
				success &= future.IsCompleted() &&
					future.FetchResponse(0).resultCode == MikanAPIResult.NoData;
				Debug.Assert(success, "a refused upload did not complete with the refusal");
			}
			catch (Exception e)
			{
				Console.WriteLine($"    {testName} - EXCEPTION: {e.Message}");
				success = false;
			}

			Console.WriteLine($"    {testName} - {(success ? "PASSED" : "FAILED")}");
			return success;
		}

		// The native mirrors cross the core C API as raw memory, so their offsets have to be the
		// C struct's. These are the 64-bit offsets of MikanCoreTypes.h, which
		// csharp_interop_unit_tests.cpp asserts on the C++ side.
		private bool TestNativeDescriptorLayouts()
		{
			const string testName = "native descriptor mirrors keep the C layout";
			bool success = true;

			try
			{
				if (IntPtr.Size != 8)
				{
					Console.WriteLine($"    {testName} - SKIPPED (not a 64-bit process)");
					return true;
				}

				success &= Marshal.SizeOf(typeof(MikanRenderTargetDescriptor_Native)) == 32;
				Debug.Assert(success, "MikanRenderTargetDescriptor_Native is not 32 bytes");

				var avatarOffsets = new Dictionary<string, int>
				{
					{ "avatar_id", 0 },
					{ "name", 8 },
					{ "model_sha256", 16 },
					{ "joint_count", 24 },
					{ "joint_names", 32 },
					{ "joint_parents", 40 },
					{ "rest_pose", 48 },
					{ "morph_target_count", 56 },
					{ "morph_target_names", 64 }
				};
				foreach (KeyValuePair<string, int> field in avatarOffsets)
				{
					int offset = Marshal.OffsetOf(typeof(MikanAvatarDescriptor_Native), field.Key).ToInt32();
					if (offset != field.Value)
					{
						Console.WriteLine($"    MikanAvatarDescriptor_Native.{field.Key} at {offset}, expected {field.Value}");
						success = false;
					}
				}

				success &= Marshal.SizeOf(typeof(MikanAvatarDescriptor_Native)) == 72;
				Debug.Assert(success, "MikanAvatarDescriptor_Native does not match the C layout");
			}
			catch (Exception e)
			{
				Console.WriteLine($"    {testName} - EXCEPTION: {e.Message}");
				success = false;
			}

			Console.WriteLine($"    {testName} - {(success ? "PASSED" : "FAILED")}");
			return success;
		}

		internal static MikanAPI MakeApi(MikanAPIUnitTests.FakeTransport transport, IMikanAvatarDataWriter writer)
		{
			var api = new MikanAPI(transport, null);
			api.Initialize("AvatarTest", MikanLogLevel.Error);
			api.AvatarDataWriter = writer;

			return api;
		}

		// The HTTP base url comes from the editor's connected event
		internal static void ConnectWithHttpPort(MikanAPI api, MikanAPIUnitTests.FakeTransport transport, int httpPort)
		{
			var connectedEvent = new MikanConnectedEvent()
			{
				serverVersion = new MikanClientAPIVersion() { version = 1 },
				minClientVersion = new MikanClientAPIVersion() { version = 1 },
				isClientCompatible = true,
				httpPort = httpPort
			};
			var frame = new Newtonsoft.Json.Linq.JObject();
			frame.Add("jsonrpc", "2.0");
			frame.Add("method", nameof(MikanConnectedEvent));
			frame.Add("params", JsonSerializer.serializeToJson(connectedEvent));
			transport.QueueEvent(frame.ToString());

			api.FetchNextEvent(out MikanEvent _);
		}

		private static MikanAPIResult Send(MikanAPI api, MikanRequest request)
		{
			return api.SendRequest(request).FetchResponse(0).resultCode;
		}

		private static RegisterAvatar MakeChainRegistration()
		{
			var request = new RegisterAvatar()
			{
				avatar_id = 1,
				name = "chain",
				model_sha256 = new string('a', 64)
			};
			request.joint_names.Add("root");
			request.joint_names.Add("tip");
			request.joint_parents.Add(-1);
			request.joint_parents.Add(0);
			request.rest_pose.AddRange(new float[] { 0f, 0f, 0f, 1f, 0f, 0f, 0f });
			request.rest_pose.AddRange(new float[] { 0f, 0f, 0f, 1f, 0f, 0f, 0.5f });
			request.morph_target_names.Add("blink");
			request.morph_target_names.Add("smile");

			return request;
		}

		private static void FillDistinctMatrix(MikanMatrix4f m)
		{
			m.x0 = 1f; m.x1 = 2f; m.x2 = 3f; m.x3 = 4f;
			m.y0 = 5f; m.y1 = 6f; m.y2 = 7f; m.y3 = 8f;
			m.z0 = 9f; m.z1 = 10f; m.z2 = 11f; m.z3 = 12f;
			m.w0 = 13f; m.w1 = 14f; m.w2 = 15f; m.w3 = 16f;
		}

		// Records what the router hands over, and holds the upload completions for a test to fire
		private class RecordingWriter : IMikanAvatarDataWriter
		{
			public MikanAPIResult UploadResult = MikanAPIResult.Success;

			public string OpenedRecordingId;
			public int OpenedShotIndex = -1;
			public int CloseCount;
			public int RegisterCount;
			public int RegisteredAvatarId;
			public string RegisteredName;
			public string RegisteredModelSha256;
			public int RegisteredJointCount;
			public string RegisteredJointNames;
			public int[] RegisteredJointParents;
			public float[] RegisteredRestPose;
			public int RegisteredMorphTargetCount;
			public string RegisteredMorphTargetNames;
			public int UnregisteredAvatarId;
			public int LastAvatarId;
			public long LastClientFrameIndex;
			public float[] LastRootTransform;
			public float[] LastJointPoses;
			public int LastJointFloatCount;
			public float[] LastMorphWeights;
			public int LastMorphCount;
			public int UploadCount;
			public string LastHttpBaseUrl;
			public string LastBufferRecordingId;
			public string LastModelRecordingId;
			public string LastModelSha256;
			public IntPtr LastModelData;
			public long LastModelDataSize;
			public readonly List<MikanAvatarUploadCompleted> Completions = new List<MikanAvatarUploadCompleted>();

			public MikanAPIResult OpenAvatarDataBuffer(string recordingId, int shotIndex)
			{
				OpenedRecordingId = recordingId;
				OpenedShotIndex = shotIndex;
				return MikanAPIResult.Success;
			}

			public MikanAPIResult CloseAvatarDataBuffer()
			{
				CloseCount++;
				return MikanAPIResult.Success;
			}

			public MikanAPIResult RegisterAvatar(
				int avatarId, string name, string modelSha256, int jointCount, string jointNames,
				int[] jointParents, float[] restPose, int morphTargetCount, string morphTargetNames)
			{
				RegisterCount++;
				RegisteredAvatarId = avatarId;
				RegisteredName = name;
				RegisteredModelSha256 = modelSha256;
				RegisteredJointCount = jointCount;
				RegisteredJointNames = jointNames;
				RegisteredJointParents = jointParents;
				RegisteredRestPose = restPose;
				RegisteredMorphTargetCount = morphTargetCount;
				RegisteredMorphTargetNames = morphTargetNames;
				return MikanAPIResult.Success;
			}

			public MikanAPIResult UnregisterAvatar(int avatarId)
			{
				UnregisteredAvatarId = avatarId;
				return MikanAPIResult.Success;
			}

			public MikanAPIResult WriteAvatarPose(
				int avatarId, long clientFrameIndex, float[] rootTransformRowMajor, float[] jointPoses,
				int jointFloatCount, float[] morphWeights, int morphCount)
			{
				LastAvatarId = avatarId;
				LastClientFrameIndex = clientFrameIndex;
				LastRootTransform = rootTransformRowMajor;
				LastJointPoses = jointPoses;
				LastJointFloatCount = jointFloatCount;
				LastMorphWeights = morphWeights;
				LastMorphCount = morphCount;
				return MikanAPIResult.Success;
			}

			public MikanAPIResult UploadAvatarDataBuffer(
				string httpBaseUrl, string recordingId, MikanAvatarUploadCompleted onCompleted)
			{
				UploadCount++;
				LastHttpBaseUrl = httpBaseUrl;
				LastBufferRecordingId = recordingId;
				if (UploadResult == MikanAPIResult.Success)
				{
					Completions.Add(onCompleted);
				}
				return UploadResult;
			}

			public MikanAPIResult UploadAvatarModel(
				string httpBaseUrl, string recordingId, string modelSha256, string modelPath,
				IntPtr modelData, long modelDataSize, MikanAvatarUploadCompleted onCompleted)
			{
				UploadCount++;
				LastHttpBaseUrl = httpBaseUrl;
				LastModelRecordingId = recordingId;
				LastModelSha256 = modelSha256;
				LastModelData = modelData;
				LastModelDataSize = modelDataSize;
				if (UploadResult == MikanAPIResult.Success)
				{
					Completions.Add(onCompleted);
				}
				return UploadResult;
			}
		}
	}
}
