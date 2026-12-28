// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Text;
using System.Threading;
using Newtonsoft.Json.Linq;

namespace MikanXR
{
	// MikanManagedAvatarDataWriter against the native writer's track bytes and rules, and its
	// uploads against a transport that records each post and answers it as a test asks
	public class MikanManagedAvatarDataWriterUnitTests
	{
		private const string BaseUrl = "http://127.0.0.1:8090";
		private static readonly string s_sha256 = new string('a', 64);

		public bool RunAllTests()
		{
			Console.WriteLine("[MikanManagedAvatarDataWriterUnitTests]");
			bool success = true;
			success &= TestTrackMatchesNativeWriter();
			success &= TestTrackLayout();
			success &= TestBufferRefusals();
			success &= TestRegisterAndPoseRefusals();
			success &= TestReopenReplacesClosedShot();
			success &= TestNextRecordingDropsClosedShots();
			success &= TestUploadingShotSpared();
			success &= TestUploadRefusals();
			success &= TestUploadUrlsAndShotOrder();
			success &= TestFailedShotKeptAndRetried();
			success &= TestUploadOutcomes();
			success &= TestModelUploads();
			success &= TestUploadsRunOneAtATime();
			success &= TestSynchronousTransportThroughApi();
			success &= TestCompletionFromAnotherThread();
			Console.WriteLine($"  MikanManagedAvatarDataWriterUnitTests module - {(success ? "PASSED" : "FAILED")}");
			return success;
		}

		// The same calls given to the native writer and to the managed one write the same file.
		// The native writer is reached through MikanClientCore, which the suite finds beside it
		// on Windows. Elsewhere TestTrackLayout checks the bytes against the layout alone.
		private bool TestTrackMatchesNativeWriter()
		{
			const string testName = "track bytes match the native writer's";
			bool success = true;

			const string clientName = "parity client/1";
			string recordingId = "parity \u00e9 " + Guid.NewGuid().ToString("N");

			MikanNativeTransport nativeTransport = null;
			try
			{
				try
				{
					nativeTransport = new MikanNativeTransport();
					if (nativeTransport.Initialize(clientName, MikanLogLevel.Fatal, null) != MikanAPIResult.Success)
					{
						Console.WriteLine($"    {testName} - SKIPPED (MikanClientCore did not initialize)");
						return true;
					}
				}
				catch (Exception e) when (e is DllNotFoundException || e is EntryPointNotFoundException || e is BadImageFormatException)
				{
					Console.WriteLine($"    {testName} - SKIPPED (MikanClientCore is not loadable here: {e.GetType().Name})");
					return true;
				}

				var nativeWriter = new MikanNativeAvatarDataWriter(nativeTransport);
				var managedWriter = new MikanManagedAvatarDataWriter(clientName, new FakeUploadTransport());

				List<MikanAPIResult> nativeResults = WriteParityTake(nativeWriter, recordingId);
				List<MikanAPIResult> managedResults = WriteParityTake(managedWriter, recordingId);
				for (int index = 0; index < nativeResults.Count; ++index)
				{
					if (nativeResults[index] != managedResults[index])
					{
						Console.WriteLine($"    call {index}: native {nativeResults[index]}, managed {managedResults[index]}");
						success = false;
					}
				}
				Debug.Assert(success, "the writers answered a call differently");

				for (int shotIndex = 0; shotIndex < 2; ++shotIndex)
				{
					string nativePath = Path.Combine(Path.GetTempPath(),
						"mikan_avatars_parity_client_1_" + SanitizeForTest(recordingId) + "_" + shotIndex + ".mkavtrk");
					byte[] nativeBytes = File.ReadAllBytes(nativePath);
					byte[] managedBytes = managedWriter.GetClosedShotBytes(recordingId, shotIndex);

					int nativeTrailerOffset = (int)BitConverter.ToUInt64(nativeBytes, 16);
					int managedTrailerOffset = (int)BitConverter.ToUInt64(managedBytes, 16);
					bool recordsMatch = nativeTrailerOffset == managedTrailerOffset &&
						SameBytes(nativeBytes, managedBytes, nativeTrailerOffset);
					if (!recordsMatch)
					{
						Console.WriteLine($"    shot {shotIndex}: preamble or records differ (trailer at {nativeTrailerOffset} and {managedTrailerOffset})");
					}
					success &= recordsMatch;

					string nativeTrailer = Encoding.UTF8.GetString(nativeBytes, nativeTrailerOffset, nativeBytes.Length - nativeTrailerOffset);
					string managedTrailer = Encoding.UTF8.GetString(managedBytes, managedTrailerOffset, managedBytes.Length - managedTrailerOffset);
					bool trailersParseAlike = JToken.DeepEquals(JToken.Parse(nativeTrailer), JToken.Parse(managedTrailer));
					if (!trailersParseAlike)
					{
						Console.WriteLine($"    shot {shotIndex} native trailer:  {nativeTrailer}");
						Console.WriteLine($"    shot {shotIndex} managed trailer: {managedTrailer}");
					}
					success &= trailersParseAlike;

					// The trailers are written alike too, digit for digit
					bool trailersMatch = nativeTrailer == managedTrailer;
					if (trailersParseAlike && !trailersMatch)
					{
						Console.WriteLine($"    shot {shotIndex} native trailer:  {nativeTrailer}");
						Console.WriteLine($"    shot {shotIndex} managed trailer: {managedTrailer}");
					}
					success &= trailersMatch;

					File.Delete(nativePath);
				}
				Debug.Assert(success, "the managed track differs from the native one");
			}
			catch (Exception e)
			{
				Console.WriteLine($"    {testName} - EXCEPTION: {e.Message}");
				success = false;
			}
			finally
			{
				if (nativeTransport != null && nativeTransport.GetIsInitialized())
				{
					nativeTransport.Shutdown();
				}
			}

			Console.WriteLine($"    {testName} - {(success ? "PASSED" : "FAILED")}");
			return success;
		}

		// A shot with two avatars, an unregister and a register again with another layout, and
		// an empty shot. The names and floats reach each corner of the trailer's escaping and
		// number layout, and the poses each kind of float bits.
		private static List<MikanAPIResult> WriteParityTake(IMikanAvatarDataWriter writer, string recordingId)
		{
			var results = new List<MikanAPIResult>();

			results.Add(writer.OpenAvatarDataBuffer(recordingId, 0));
			results.Add(writer.RegisterAvatar(
				1, "Chain \"quoted\" \\ \u00fc\t\u0001\u007f", s_sha256,
				4, "root\nspine\nneck\nhead", new[] { -1, 0, 1, 2 },
				new[]
				{
					0f, 0f, 0f, 1f, 0f, 0f, 0f,
					0.1f, -0.2f, 0.3f, 0.9f, 1e-5f, 0.001f, 100f,
					-0f, float.Epsilon, 1.5e-40f, float.MaxValue, 1234567f, 1e16f, 1e15f,
					0.5f, 123.456f, -1e-30f, 3e38f, 0.0001f, 99999.99f, 1f / 3f
				},
				2, "blink\nsmile \u3042"));
			results.Add(writer.RegisterAvatar(
				2, "Pair", "",
				2, "base\ntip", new[] { -1, 0 },
				new[] { 0f, 0f, 0f, 1f, 0f, 0f, 0f, 0f, 0f, 0f, 1f, 0f, 0.5f, 0f },
				0, ""));

			for (long frame = 10; frame < 15; ++frame)
			{
				results.Add(WriteTestPose(writer, 1, frame, 4, 2));
				results.Add(WriteTestPose(writer, 2, frame, 2, 0));
			}

			results.Add(writer.UnregisterAvatar(2));
			results.Add(WriteTestPose(writer, 1, 15, 4, 2));
			results.Add(writer.RegisterAvatar(
				2, "Pair again", s_sha256,
				3, "base\nmid\ntip", new[] { -1, 0, 1 },
				new float[21],
				1, "grow"));

			for (long frame = 16; frame < 18; ++frame)
			{
				results.Add(WriteTestPose(writer, 1, frame, 4, 2));
				results.Add(WriteTestPose(writer, 2, frame, 3, 1));
			}

			results.Add(writer.CloseAvatarDataBuffer());

			results.Add(writer.OpenAvatarDataBuffer(recordingId, 1));
			results.Add(writer.CloseAvatarDataBuffer());

			return results;
		}

		// Distinct values per avatar, frame and slot, with the special floats in the root
		private static MikanAPIResult WriteTestPose(IMikanAvatarDataWriter writer, int avatarId, long frame, int jointCount, int morphCount)
		{
			var root = new float[16];
			for (int index = 0; index < 16; ++index)
			{
				root[index] = avatarId * 1000f + frame + index * 0.125f;
			}
			root[12] = float.NaN;
			root[13] = float.NegativeInfinity;
			root[14] = float.Epsilon;
			root[15] = -0f;

			var joints = new float[7 * jointCount];
			for (int index = 0; index < joints.Length; ++index)
			{
				joints[index] = (float)Math.Sin(frame + index);
			}

			var morphs = new float[morphCount];
			for (int index = 0; index < morphCount; ++index)
			{
				morphs[index] = (float)(0.5 + 0.5 * Math.Cos(frame * 0.3 + index));
			}

			return writer.WriteAvatarPose(avatarId, frame, root, joints, joints.Length, morphs, morphs.Length);
		}

		// The layout MikanCoreCAPI.h states beside Mikan_OpenAvatarDataBuffer, read back field by
		// field from a managed track
		private bool TestTrackLayout()
		{
			const string testName = "track bytes follow the mikan-avatar-track layout";
			bool success = true;

			try
			{
				var writer = new MikanManagedAvatarDataWriter("layout", new FakeUploadTransport());
				success &= writer.OpenAvatarDataBuffer("take", 3) == MikanAPIResult.Success;
				success &= writer.RegisterAvatar(7, "solo", s_sha256, 1, "root", new[] { -1 },
					new[] { 0f, 0f, 0f, 1f, 1f, 2f, 3f }, 1, "blink") == MikanAPIResult.Success;
				success &= WriteTestPose(writer, 7, 42, 1, 1) == MikanAPIResult.Success;
				success &= WriteTestPose(writer, 7, 43, 1, 1) == MikanAPIResult.Success;
				success &= writer.CloseAvatarDataBuffer() == MikanAPIResult.Success;

				byte[] bytes = writer.GetClosedShotBytes("take", 3);
				using (var reader = new BinaryReader(new MemoryStream(bytes)))
				{
					success &= Encoding.ASCII.GetString(reader.ReadBytes(8)) == "MKAVTRK\0";
					success &= reader.ReadUInt32() == 2;
					success &= reader.ReadUInt32() == 0;
					ulong trailerOffset = reader.ReadUInt64();

					const int recordBytes = 4 + 8 + 4 * (16 + 7 + 1);
					for (long frame = 42; frame < 44; ++frame)
					{
						success &= reader.ReadUInt32() == recordBytes;
						success &= reader.ReadInt32() == 0;
						success &= reader.ReadInt64() == frame;
						success &= reader.ReadSingle() == 7000f + frame;
						reader.ReadBytes(recordBytes - 4 - 8 - 4);
					}
					success &= (ulong)reader.BaseStream.Position == trailerOffset;

					JObject trailer = JObject.Parse(Encoding.UTF8.GetString(reader.ReadBytes(bytes.Length - (int)trailerOffset)));
					success &= (string)trailer["format"] == "mikan-avatar-track" &&
						(int)trailer["version"] == 2 &&
						(string)trailer["recording_id"] == "take" &&
						(int)trailer["shot_index"] == 3 &&
						(string)trailer["client_id"] == "layout" &&
						(int)trailer["record_count"] == 2;

					var avatar = (JObject)((JArray)trailer["avatars"])[0];
					success &= (int)avatar["id"] == 7 &&
						(string)avatar["name"] == "solo" &&
						(string)avatar["model_sha256"] == s_sha256 &&
						(string)avatar["joint_names"][0] == "root" &&
						(int)avatar["joint_parents"][0] == -1 &&
						(float)avatar["rest_pose"][6] == 3f &&
						(string)avatar["morph_target_names"][0] == "blink";
				}
				Debug.Assert(success, "a managed track does not follow the layout");
			}
			catch (Exception e)
			{
				Console.WriteLine($"    {testName} - EXCEPTION: {e.Message}");
				success = false;
			}

			Console.WriteLine($"    {testName} - {(success ? "PASSED" : "FAILED")}");
			return success;
		}

		// One buffer open at a time, and nothing written to a buffer that is not open
		private bool TestBufferRefusals()
		{
			const string testName = "buffer calls refuse as the native writer does";
			bool success = true;

			try
			{
				var writer = new MikanManagedAvatarDataWriter("rules", new FakeUploadTransport());

				success &= writer.CloseAvatarDataBuffer() == MikanAPIResult.RequestFailed;
				success &= writer.RegisterAvatar(1, "a", "", 0, "", new int[0], new float[0], 0, "") == MikanAPIResult.RequestFailed;
				success &= writer.UnregisterAvatar(1) == MikanAPIResult.RequestFailed;
				success &= WriteTestPose(writer, 1, 0, 0, 0) == MikanAPIResult.RequestFailed;
				success &= writer.OpenAvatarDataBuffer(null, 0) == MikanAPIResult.NullParam;
				success &= writer.OpenAvatarDataBuffer("take", -1) == MikanAPIResult.InvalidParam;

				success &= writer.OpenAvatarDataBuffer("take", 0) == MikanAPIResult.Success;
				success &= writer.OpenAvatarDataBuffer("take", 1) == MikanAPIResult.RequestFailed;
				success &= writer.RegisterAvatar(1, "a", "", 0, "", null, null, 0, "") == MikanAPIResult.Success;
				success &= writer.CloseAvatarDataBuffer() == MikanAPIResult.Success;

				// Poses are refused once the buffer is closed
				success &= WriteTestPose(writer, 1, 1, 0, 0) == MikanAPIResult.RequestFailed;
				success &= writer.CloseAvatarDataBuffer() == MikanAPIResult.RequestFailed;
				Debug.Assert(success, "a buffer call was not refused");
			}
			catch (Exception e)
			{
				Console.WriteLine($"    {testName} - EXCEPTION: {e.Message}");
				success = false;
			}

			Console.WriteLine($"    {testName} - {(success ? "PASSED" : "FAILED")}");
			return success;
		}

		private bool TestRegisterAndPoseRefusals()
		{
			const string testName = "register and pose calls refuse as the native writer does";
			bool success = true;

			try
			{
				var writer = new MikanManagedAvatarDataWriter("rules", new FakeUploadTransport());
				success &= writer.OpenAvatarDataBuffer("take", 0) == MikanAPIResult.Success;

				int[] parents = { -1, 0 };
				float[] rest = new float[14];
				success &= writer.RegisterAvatar(1, "a", "", 2, "a\nb", parents, rest, 1, "m") == MikanAPIResult.Success;
				success &= writer.RegisterAvatar(1, "a", "", 2, "a\nb", parents, rest, 1, "m") == MikanAPIResult.InvalidParam;
				success &= writer.RegisterAvatar(2, "b", "", 2, "a\nb", null, rest, 0, "") == MikanAPIResult.NullParam;
				success &= writer.RegisterAvatar(2, "b", "", 2, "a\nb", parents, null, 0, "") == MikanAPIResult.NullParam;
				success &= writer.RegisterAvatar(2, "b", "", 2, "a", parents, rest, 0, "") == MikanAPIResult.MalformedParameters;
				success &= writer.RegisterAvatar(2, "b", "", 2, "a\nb", parents, rest, 1, "") == MikanAPIResult.MalformedParameters;
				success &= writer.RegisterAvatar(2, "b", "", 0, "", null, null, 1, "m\nn") == MikanAPIResult.MalformedParameters;
				success &= writer.RegisterAvatar(2, "b", "", 2, "a\nb", new[] { -1, 1 }, rest, 0, "") == MikanAPIResult.MalformedParameters;
				success &= writer.RegisterAvatar(2, "b", "", 2, "a\nb", new[] { -2, 0 }, rest, 0, "") == MikanAPIResult.MalformedParameters;
				success &= writer.RegisterAvatar(2, "b", "", 2, "a\nb", new[] { -1 }, rest, 0, "") == MikanAPIResult.MalformedParameters;
				success &= writer.RegisterAvatar(2, "b", "", 2, "a\nb", parents, new float[13], 0, "") == MikanAPIResult.MalformedParameters;
				success &= writer.RegisterAvatar(2, "b", "", -1, "", parents, rest, 0, "") == MikanAPIResult.MalformedParameters;
				Debug.Assert(success, "a registration was not refused");

				success &= writer.UnregisterAvatar(2) == MikanAPIResult.InvalidParam;
				success &= WriteTestPose(writer, 2, 0, 2, 1) == MikanAPIResult.InvalidParam;

				var root = new float[16];
				var joints = new float[14];
				var morphs = new float[1];
				success &= writer.WriteAvatarPose(1, 0, null, joints, 14, morphs, 1) == MikanAPIResult.NullParam;
				success &= writer.WriteAvatarPose(1, 0, root, null, 14, morphs, 1) == MikanAPIResult.NullParam;
				success &= writer.WriteAvatarPose(1, 0, root, joints, 14, null, 1) == MikanAPIResult.NullParam;
				success &= writer.WriteAvatarPose(1, 0, root, joints, 7, morphs, 1) == MikanAPIResult.MalformedParameters;
				success &= writer.WriteAvatarPose(1, 0, root, joints, 14, morphs, 0) == MikanAPIResult.MalformedParameters;
				success &= writer.WriteAvatarPose(1, 0, new float[15], joints, 14, morphs, 1) == MikanAPIResult.MalformedParameters;
				success &= writer.WriteAvatarPose(1, 0, root, new float[13], 14, morphs, 1) == MikanAPIResult.MalformedParameters;
				success &= writer.WriteAvatarPose(1, 0, root, joints, 14, morphs, 1) == MikanAPIResult.Success;

				// An unregistered id stops its poses and may register again
				success &= writer.UnregisterAvatar(1) == MikanAPIResult.Success;
				success &= writer.WriteAvatarPose(1, 1, root, joints, 14, morphs, 1) == MikanAPIResult.InvalidParam;
				success &= writer.RegisterAvatar(1, "a", "", 0, "", null, null, 0, "") == MikanAPIResult.Success;
				success &= writer.WriteAvatarPose(1, 1, root, joints, 0, morphs, 0) == MikanAPIResult.Success;
				Debug.Assert(success, "a pose was not refused");
			}
			catch (Exception e)
			{
				Console.WriteLine($"    {testName} - EXCEPTION: {e.Message}");
				success = false;
			}

			Console.WriteLine($"    {testName} - {(success ? "PASSED" : "FAILED")}");
			return success;
		}

		// Opening a closed shot again replaces its track and leaves the other shots alone
		private bool TestReopenReplacesClosedShot()
		{
			const string testName = "reopening a shot replaces its closed track";
			bool success = true;

			try
			{
				var transport = new FakeUploadTransport();
				var writer = new MikanManagedAvatarDataWriter("rules", transport);

				WriteShot(writer, "take", 0, 1);
				WriteShot(writer, "take", 1, 1);
				WriteShot(writer, "take", 0, 3);

				success &= RecordCount(writer.GetClosedShotBytes("take", 0)) == 3;
				success &= RecordCount(writer.GetClosedShotBytes("take", 1)) == 1;

				var completion = new CompletionLog();
				success &= writer.UploadAvatarDataBuffer(BaseUrl, "take", completion.OnCompleted) == MikanAPIResult.Success;
				success &= transport.Posts.Count == 2;
				Debug.Assert(success, "the reopened shot did not replace its closed track");
			}
			catch (Exception e)
			{
				Console.WriteLine($"    {testName} - EXCEPTION: {e.Message}");
				success = false;
			}

			Console.WriteLine($"    {testName} - {(success ? "PASSED" : "FAILED")}");
			return success;
		}

		// The shots of one recording stay across its shots, and the next recording's first open
		// drops them, since only the recording being written is still uploaded
		private bool TestNextRecordingDropsClosedShots()
		{
			const string testName = "opening another recording drops the closed shots of the one before";
			bool success = true;

			try
			{
				var transport = new FakeUploadTransport();
				var writer = new MikanManagedAvatarDataWriter("rules", transport);

				WriteShot(writer, "first", 0, 1);
				WriteShot(writer, "first", 1, 1);
				success &= writer.GetClosedShotBytes("first", 0) != null && writer.GetClosedShotBytes("first", 1) != null;

				success &= writer.OpenAvatarDataBuffer("second", 0) == MikanAPIResult.Success;
				success &= writer.GetClosedShotBytes("first", 0) == null && writer.GetClosedShotBytes("first", 1) == null;
				success &= writer.CloseAvatarDataBuffer() == MikanAPIResult.Success;
				success &= writer.GetClosedShotBytes("second", 0) != null;

				var completion = new CompletionLog();
				success &= writer.UploadAvatarDataBuffer(BaseUrl, "first", completion.OnCompleted) == MikanAPIResult.NoData;
				Debug.Assert(success, "the next recording did not drop the closed shots of the one before");
			}
			catch (Exception e)
			{
				Console.WriteLine($"    {testName} - EXCEPTION: {e.Message}");
				success = false;
			}

			Console.WriteLine($"    {testName} - {(success ? "PASSED" : "FAILED")}");
			return success;
		}

		// A shot an upload holds outlives the next recording's open, and is dropped when its post
		// ends, whether the post landed or failed
		private bool TestUploadingShotSpared()
		{
			const string testName = "a shot an upload holds is spared until its post ends";
			bool success = true;

			try
			{
				foreach (int answerStatus in new[] { 200, 500 })
				{
					var transport = new FakeUploadTransport() { Mode = FakeUploadTransport.AnswerMode.Defer };
					var writer = new MikanManagedAvatarDataWriter("spared", transport);
					WriteShot(writer, "first", 0, 1);

					var completion = new CompletionLog();
					success &= writer.UploadAvatarDataBuffer(BaseUrl, "first", completion.OnCompleted) == MikanAPIResult.Success;
					success &= transport.Posts.Count == 1;

					WriteShot(writer, "second", 0, 1);
					success &= writer.GetClosedShotBytes("first", 0) != null;

					transport.CompletePending(0, MikanAvatarPostOutcome.Responded, answerStatus);
					MikanAPIResult expected = answerStatus == 200 ? MikanAPIResult.Success : MikanAPIResult.RequestFailed;
					success &= completion.Results.Count == 1 && completion.Results[0] == expected;
					success &= writer.GetClosedShotBytes("first", 0) == null;
					success &= writer.GetClosedShotBytes("second", 0) != null;
				}
				Debug.Assert(success, "a shot an upload held was not spared, or not dropped when its post ended");
			}
			catch (Exception e)
			{
				Console.WriteLine($"    {testName} - EXCEPTION: {e.Message}");
				success = false;
			}

			Console.WriteLine($"    {testName} - {(success ? "PASSED" : "FAILED")}");
			return success;
		}

		private bool TestUploadRefusals()
		{
			const string testName = "uploads refuse as the native writer does";
			bool success = true;

			try
			{
				var transport = new FakeUploadTransport();
				var writer = new MikanManagedAvatarDataWriter("rules", transport);
				var completion = new CompletionLog();

				success &= writer.UploadAvatarDataBuffer(null, "take", completion.OnCompleted) == MikanAPIResult.NullParam;
				success &= writer.UploadAvatarDataBuffer(BaseUrl, null, completion.OnCompleted) == MikanAPIResult.NullParam;
				success &= writer.UploadAvatarDataBuffer("", "take", completion.OnCompleted) == MikanAPIResult.InvalidParam;
				success &= writer.UploadAvatarDataBuffer(BaseUrl, "", completion.OnCompleted) == MikanAPIResult.InvalidParam;
				success &= writer.UploadAvatarDataBuffer(BaseUrl, "take", completion.OnCompleted) == MikanAPIResult.NoData;

				// The open buffer's recording is not complete yet
				success &= writer.OpenAvatarDataBuffer("take", 0) == MikanAPIResult.Success;
				success &= writer.UploadAvatarDataBuffer(BaseUrl, "take", completion.OnCompleted) == MikanAPIResult.RequestFailed;
				success &= writer.UploadAvatarDataBuffer(BaseUrl, "other", completion.OnCompleted) == MikanAPIResult.NoData;
				success &= writer.CloseAvatarDataBuffer() == MikanAPIResult.Success;

				// A shot an upload holds cannot be uploaded again or reopened until the upload ends
				transport.Mode = FakeUploadTransport.AnswerMode.Defer;
				success &= writer.UploadAvatarDataBuffer(BaseUrl, "take", completion.OnCompleted) == MikanAPIResult.Success;
				success &= writer.UploadAvatarDataBuffer(BaseUrl, "take", completion.OnCompleted) == MikanAPIResult.RequestFailed;
				success &= writer.OpenAvatarDataBuffer("take", 0) == MikanAPIResult.RequestFailed;
				success &= writer.OpenAvatarDataBuffer("take", 1) == MikanAPIResult.Success;
				success &= writer.CloseAvatarDataBuffer() == MikanAPIResult.Success;

				transport.CompletePending(0, MikanAvatarPostOutcome.Responded, 200);
				success &= completion.Results.Count == 1 && completion.Results[0] == MikanAPIResult.Success;
				success &= writer.OpenAvatarDataBuffer("take", 0) == MikanAPIResult.Success;
				success &= writer.CloseAvatarDataBuffer() == MikanAPIResult.Success;

				success &= writer.UploadAvatarModel(null, "take", s_sha256, "m.vrm", IntPtr.Zero, 0, completion.OnCompleted) == MikanAPIResult.NullParam;
				success &= writer.UploadAvatarModel(BaseUrl, null, s_sha256, "m.vrm", IntPtr.Zero, 0, completion.OnCompleted) == MikanAPIResult.NullParam;
				success &= writer.UploadAvatarModel(BaseUrl, "take", null, "m.vrm", IntPtr.Zero, 0, completion.OnCompleted) == MikanAPIResult.NullParam;
				success &= writer.UploadAvatarModel("", "take", s_sha256, "m.vrm", IntPtr.Zero, 0, completion.OnCompleted) == MikanAPIResult.InvalidParam;
				success &= writer.UploadAvatarModel(BaseUrl, "", s_sha256, "m.vrm", IntPtr.Zero, 0, completion.OnCompleted) == MikanAPIResult.InvalidParam;
				success &= writer.UploadAvatarModel(BaseUrl, "take", "", "m.vrm", IntPtr.Zero, 0, completion.OnCompleted) == MikanAPIResult.InvalidParam;

				// The bytes behind a pointer are out of reach without interop
				success &= writer.UploadAvatarModel(BaseUrl, "take", s_sha256, "", new IntPtr(0x1000), 64, completion.OnCompleted) == MikanAPIResult.InvalidParam;
				success &= writer.UploadAvatarModel(BaseUrl, "take", s_sha256, null, new IntPtr(0x1000), 64, completion.OnCompleted) == MikanAPIResult.InvalidParam;
				success &= transport.Posts.Count == 1 && completion.Results.Count == 1;
				Debug.Assert(success, "an upload was not refused");
			}
			catch (Exception e)
			{
				Console.WriteLine($"    {testName} - EXCEPTION: {e.Message}");
				success = false;
			}

			Console.WriteLine($"    {testName} - {(success ? "PASSED" : "FAILED")}");
			return success;
		}

		// Each shot posts to the avatars route with its arguments percent encoded, in shot order
		// whatever order the shots closed in, and the base url's trailing slashes dropped
		private bool TestUploadUrlsAndShotOrder()
		{
			const string testName = "shots post to the native urls in shot order";
			bool success = true;

			try
			{
				var transport = new FakeUploadTransport();
				var writer = new MikanManagedAvatarDataWriter("client name/\u00fc~", transport);
				const string recordingId = "take \u00e9/1&x=y";

				WriteShot(writer, recordingId, 2, 1);
				WriteShot(writer, recordingId, 0, 1);
				WriteShot(writer, recordingId, 1, 1);
				byte[] shot1 = writer.GetClosedShotBytes(recordingId, 1);

				var completion = new CompletionLog();
				success &= writer.UploadAvatarDataBuffer(BaseUrl + "//", recordingId, completion.OnCompleted) == MikanAPIResult.Success;

				const string prefix = "http://127.0.0.1:8090/recordings/avatars?recording=take%20%C3%A9%2F1%26x%3Dy&shot=";
				const string client = "&client=client%20name%2F%C3%BC~";
				success &= transport.Posts.Count == 3 &&
					transport.Posts[0].Url == prefix + "0" + client &&
					transport.Posts[1].Url == prefix + "1" + client &&
					transport.Posts[2].Url == prefix + "2" + client;
				if (!success)
				{
					foreach (FakeUploadTransport.Post post in transport.Posts)
					{
						Console.WriteLine($"    posted {post.Url}");
					}
				}

				// Each body is the shot's track
				success &= SameBytes(transport.Posts[1].Body, shot1, shot1.Length) && transport.Posts[1].Body.Length == shot1.Length;
				success &= completion.Results.Count == 1 && completion.Results[0] == MikanAPIResult.Success;

				// The landed shots are gone
				success &= writer.GetClosedShotBytes(recordingId, 0) == null &&
					writer.GetClosedShotBytes(recordingId, 1) == null &&
					writer.GetClosedShotBytes(recordingId, 2) == null;
				Debug.Assert(success, "the shots did not post to the native urls in shot order");
			}
			catch (Exception e)
			{
				Console.WriteLine($"    {testName} - EXCEPTION: {e.Message}");
				success = false;
			}

			Console.WriteLine($"    {testName} - {(success ? "PASSED" : "FAILED")}");
			return success;
		}

		// A shot that landed is dropped, a failed one is kept for the next upload of the
		// recording, and the one completion carries the first failure
		private bool TestFailedShotKeptAndRetried()
		{
			const string testName = "a failed shot is kept and posted again by the next upload";
			bool success = true;

			try
			{
				var transport = new FakeUploadTransport() { Mode = FakeUploadTransport.AnswerMode.Defer };
				var writer = new MikanManagedAvatarDataWriter("retry", transport);
				WriteShot(writer, "take", 0, 1);
				WriteShot(writer, "take", 1, 2);
				WriteShot(writer, "take", 2, 3);
				byte[] shot1 = writer.GetClosedShotBytes("take", 1);

				var completion = new CompletionLog();
				success &= writer.UploadAvatarDataBuffer(BaseUrl, "take", completion.OnCompleted) == MikanAPIResult.Success;

				// One post at a time, the next started as the one before ends
				success &= transport.Posts.Count == 1;
				transport.CompletePending(0, MikanAvatarPostOutcome.Responded, 200);
				success &= transport.Posts.Count == 2;
				transport.CompletePending(1, MikanAvatarPostOutcome.Responded, 500);
				success &= transport.Posts.Count == 3 && completion.Results.Count == 0;
				transport.CompletePending(2, MikanAvatarPostOutcome.NoResponse, 0);

				success &= completion.Results.Count == 1 && completion.Results[0] == MikanAPIResult.RequestFailed;
				success &= writer.GetClosedShotBytes("take", 0) == null &&
					writer.GetClosedShotBytes("take", 1) != null &&
					writer.GetClosedShotBytes("take", 2) != null;
				Debug.Assert(success, "the first upload did not drop the landed shot and keep the failed ones");

				// A second call of the same post's completion is ignored
				transport.CompletePending(2, MikanAvatarPostOutcome.Responded, 200);
				success &= completion.Results.Count == 1 && writer.GetClosedShotBytes("take", 2) != null;

				transport.Mode = FakeUploadTransport.AnswerMode.Respond;
				success &= writer.UploadAvatarDataBuffer(BaseUrl, "take", completion.OnCompleted) == MikanAPIResult.Success;
				success &= transport.Posts.Count == 5 &&
					transport.Posts[3].Url.EndsWith("&shot=1&client=retry") &&
					transport.Posts[4].Url.EndsWith("&shot=2&client=retry") &&
					SameBytes(transport.Posts[3].Body, shot1, shot1.Length);
				success &= completion.Results.Count == 2 && completion.Results[1] == MikanAPIResult.Success;
				success &= writer.UploadAvatarDataBuffer(BaseUrl, "take", completion.OnCompleted) == MikanAPIResult.NoData;
				Debug.Assert(success, "the second upload did not post the kept shots");
			}
			catch (Exception e)
			{
				Console.WriteLine($"    {testName} - EXCEPTION: {e.Message}");
				success = false;
			}

			Console.WriteLine($"    {testName} - {(success ? "PASSED" : "FAILED")}");
			return success;
		}

		// The native worker's mapping: a 2xx reply is Success, no reply SocketError, any other
		// status RequestFailed, a cancel Canceled, and a transport that throws or cannot send
		// GeneralError
		private bool TestUploadOutcomes()
		{
			const string testName = "post outcomes map to the native results";
			bool success = true;

			try
			{
				var none = FakeUploadTransport.ThrowMode.None;
				success &= UploadOneShot(MikanAvatarPostOutcome.Responded, 204, none) == MikanAPIResult.Success;
				success &= UploadOneShot(MikanAvatarPostOutcome.Responded, 404, none) == MikanAPIResult.RequestFailed;
				success &= UploadOneShot(MikanAvatarPostOutcome.Responded, 302, none) == MikanAPIResult.RequestFailed;
				success &= UploadOneShot(MikanAvatarPostOutcome.Responded, 0, none) == MikanAPIResult.SocketError;
				success &= UploadOneShot(MikanAvatarPostOutcome.NoResponse, 0, none) == MikanAPIResult.SocketError;
				success &= UploadOneShot(MikanAvatarPostOutcome.Canceled, 0, none) == MikanAPIResult.Canceled;
				success &= UploadOneShot(MikanAvatarPostOutcome.Failed, 0, none) == MikanAPIResult.GeneralError;
				success &= UploadOneShot(MikanAvatarPostOutcome.Responded, 200, FakeUploadTransport.ThrowMode.Instead) ==
					MikanAPIResult.GeneralError;

				// An answer that came before the throw stands
				success &= UploadOneShot(MikanAvatarPostOutcome.Responded, 200, FakeUploadTransport.ThrowMode.AfterAnswer) ==
					MikanAPIResult.Success;
				Debug.Assert(success, "a post outcome mapped to the wrong result");
			}
			catch (Exception e)
			{
				Console.WriteLine($"    {testName} - EXCEPTION: {e.Message}");
				success = false;
			}

			Console.WriteLine($"    {testName} - {(success ? "PASSED" : "FAILED")}");
			return success;
		}

		private static MikanAPIResult UploadOneShot(MikanAvatarPostOutcome outcome, int httpStatus, FakeUploadTransport.ThrowMode throwMode)
		{
			var transport = new FakeUploadTransport()
			{
				AnswerOutcome = outcome,
				AnswerStatus = httpStatus,
				Throw = throwMode
			};
			var writer = new MikanManagedAvatarDataWriter("outcome", transport);
			WriteShot(writer, "take", 0, 1);

			var completion = new CompletionLog();
			if (writer.UploadAvatarDataBuffer(BaseUrl, "take", completion.OnCompleted) != MikanAPIResult.Success ||
				completion.Results.Count != 1)
			{
				return MikanAPIResult.MalformedResponse;
			}

			// Only a shot that landed is dropped
			bool kept = writer.GetClosedShotBytes("take", 0) != null;
			if (kept != (completion.Results[0] != MikanAPIResult.Success))
			{
				return MikanAPIResult.MalformedResponse;
			}

			return completion.Results[0];
		}

		// A model posts its file to the models route
		private bool TestModelUploads()
		{
			const string testName = "a model posts its file to the native url";
			bool success = true;

			try
			{
				var transport = new FakeUploadTransport();
				var writer = new MikanManagedAvatarDataWriter("model", transport);
				var completion = new CompletionLog();

				success &= writer.UploadAvatarModel(BaseUrl + "/", "take #1", s_sha256, "C:/models/a.vrm", IntPtr.Zero, 0, completion.OnCompleted) ==
					MikanAPIResult.Success;
				success &= transport.Posts.Count == 1 &&
					transport.Posts[0].Url == "http://127.0.0.1:8090/recordings/models?recording=take%20%231&sha256=" + s_sha256 &&
					transport.Posts[0].FilePath == "C:/models/a.vrm" &&
					transport.Posts[0].Body == null;
				success &= completion.Results.Count == 1 && completion.Results[0] == MikanAPIResult.Success;

				transport.AnswerStatus = 400;
				success &= writer.UploadAvatarModel(BaseUrl, "take", s_sha256, "a.vrm", IntPtr.Zero, 0, completion.OnCompleted) == MikanAPIResult.Success;
				success &= completion.Results.Count == 2 && completion.Results[1] == MikanAPIResult.RequestFailed;
				Debug.Assert(success, "the model did not post its file to the models route");
			}
			catch (Exception e)
			{
				Console.WriteLine($"    {testName} - EXCEPTION: {e.Message}");
				success = false;
			}

			Console.WriteLine($"    {testName} - {(success ? "PASSED" : "FAILED")}");
			return success;
		}

		// Uploads queue behind each other as on the native worker: a model accepted while the
		// shots post waits for the last of them
		private bool TestUploadsRunOneAtATime()
		{
			const string testName = "uploads run one at a time in the order they were accepted";
			bool success = true;

			try
			{
				var transport = new FakeUploadTransport() { Mode = FakeUploadTransport.AnswerMode.Defer };
				var writer = new MikanManagedAvatarDataWriter("queue", transport);
				WriteShot(writer, "take", 0, 1);
				WriteShot(writer, "take", 1, 1);

				var shotCompletion = new CompletionLog();
				var modelCompletion = new CompletionLog();
				success &= writer.UploadAvatarDataBuffer(BaseUrl, "take", shotCompletion.OnCompleted) == MikanAPIResult.Success;
				success &= writer.UploadAvatarModel(BaseUrl, "take", s_sha256, "a.vrm", IntPtr.Zero, 0, modelCompletion.OnCompleted) == MikanAPIResult.Success;
				success &= transport.Posts.Count == 1;

				transport.CompletePending(0, MikanAvatarPostOutcome.Responded, 200);
				success &= transport.Posts.Count == 2 && transport.Posts[1].FilePath == null;
				transport.CompletePending(1, MikanAvatarPostOutcome.Responded, 200);
				success &= shotCompletion.Results.Count == 1 && modelCompletion.Results.Count == 0;
				success &= transport.Posts.Count == 3 && transport.Posts[2].FilePath == "a.vrm";
				transport.CompletePending(2, MikanAvatarPostOutcome.Responded, 200);
				success &= modelCompletion.Results.Count == 1 && modelCompletion.Results[0] == MikanAPIResult.Success;
				Debug.Assert(success, "the uploads did not run one at a time");
			}
			catch (Exception e)
			{
				Console.WriteLine($"    {testName} - EXCEPTION: {e.Message}");
				success = false;
			}

			Console.WriteLine($"    {testName} - {(success ? "PASSED" : "FAILED")}");
			return success;
		}

		// Through MikanAPI, a transport that answers inside the post call completes the upload's
		// future before SendRequest returns
		private bool TestSynchronousTransportThroughApi()
		{
			const string testName = "a transport answering inside the post completes the request";
			bool success = true;

			try
			{
				var transport = new MikanAPIUnitTests.FakeTransport();
				var uploadTransport = new FakeUploadTransport();
				var api = MikanAvatarAPIUnitTests.MakeApi(transport, new MikanManagedAvatarDataWriter("AvatarTest", uploadTransport));
				MikanAvatarAPIUnitTests.ConnectWithHttpPort(api, transport, 8090);

				success &= api.SendRequest(new OpenAvatarDataBuffer() { recording_id = "take", shot_index = 0 }).FetchResponse(0).resultCode == MikanAPIResult.Success;
				success &= api.SendRequest(new CloseAvatarDataBuffer()).FetchResponse(0).resultCode == MikanAPIResult.Success;

				MikanResponseFuture future = api.SendRequest(new UploadAvatarDataBuffer() { recording_id = "take" });
				success &= future.IsCompleted() && future.FetchResponse(0).resultCode == MikanAPIResult.Success;
				success &= uploadTransport.Posts.Count == 1 &&
					uploadTransport.Posts[0].Url == "http://127.0.0.1:8090/recordings/avatars?recording=take&shot=0&client=AvatarTest";

				MikanResponseFuture modelFuture = api.SendRequest(new UploadAvatarModel()
				{
					recording_id = "take",
					model_sha256 = s_sha256,
					model_data = new IntPtr(0x1000),
					model_data_size = 64
				});
				success &= modelFuture.IsCompleted() && modelFuture.FetchResponse(0).resultCode == MikanAPIResult.InvalidParam;
				success &= transport.LastSentFrame == null;
				Debug.Assert(success, "a synchronous post did not complete the request");
			}
			catch (Exception e)
			{
				Console.WriteLine($"    {testName} - EXCEPTION: {e.Message}");
				success = false;
			}

			Console.WriteLine($"    {testName} - {(success ? "PASSED" : "FAILED")}");
			return success;
		}

		// Posts answered on other threads, as an HTTP client does, still run one at a time and
		// complete once
		private bool TestCompletionFromAnotherThread()
		{
			const string testName = "posts answered on other threads complete the upload once";
			bool success = true;

			try
			{
				var transport = new FakeUploadTransport() { Mode = FakeUploadTransport.AnswerMode.Thread };
				var writer = new MikanManagedAvatarDataWriter("threads", transport);
				for (int shotIndex = 0; shotIndex < 8; ++shotIndex)
				{
					WriteShot(writer, "take", shotIndex, 1);
				}

				var completion = new CompletionLog();
				success &= writer.UploadAvatarDataBuffer(BaseUrl, "take", completion.OnCompleted) == MikanAPIResult.Success;
				success &= completion.Done.Wait(TimeSpan.FromSeconds(10));

				success &= completion.Results.Count == 1 && completion.Results[0] == MikanAPIResult.Success;
				success &= transport.Posts.Count == 8 && transport.MaxPostsInFlight == 1;
				for (int shotIndex = 0; shotIndex < 8; ++shotIndex)
				{
					success &= transport.Posts[shotIndex].Url.Contains("&shot=" + shotIndex + "&");
				}
				Debug.Assert(success, "posts answered on other threads did not complete the upload once");
			}
			catch (Exception e)
			{
				Console.WriteLine($"    {testName} - EXCEPTION: {e.Message}");
				success = false;
			}

			Console.WriteLine($"    {testName} - {(success ? "PASSED" : "FAILED")}");
			return success;
		}

		// A shot with one avatar of one joint and poseCount poses
		private static void WriteShot(MikanManagedAvatarDataWriter writer, string recordingId, int shotIndex, int poseCount)
		{
			writer.OpenAvatarDataBuffer(recordingId, shotIndex);
			writer.RegisterAvatar(1, "a", s_sha256, 1, "root", new[] { -1 }, new[] { 0f, 0f, 0f, 1f, 0f, 0f, 0f }, 0, "");
			for (int frame = 0; frame < poseCount; ++frame)
			{
				WriteTestPose(writer, 1, frame, 1, 0);
			}
			writer.CloseAvatarDataBuffer();
		}

		private static int RecordCount(byte[] track)
		{
			int trailerOffset = (int)BitConverter.ToUInt64(track, 16);
			JObject trailer = JObject.Parse(Encoding.UTF8.GetString(track, trailerOffset, track.Length - trailerOffset));

			return (int)trailer["record_count"];
		}

		private static bool SameBytes(byte[] a, byte[] b, int count)
		{
			if (a == null || b == null || a.Length < count || b.Length < count)
			{
				return false;
			}

			for (int index = 0; index < count; ++index)
			{
				if (a[index] != b[index])
				{
					return false;
				}
			}

			return true;
		}

		// The native writer's file name part: every UTF-8 byte outside [A-Za-z0-9._-] becomes '_'
		private static string SanitizeForTest(string text)
		{
			var builder = new StringBuilder();
			foreach (byte value in Encoding.UTF8.GetBytes(text))
			{
				bool allowed = (value < 0x80 && char.IsLetterOrDigit((char)value)) || value == '.' || value == '_' || value == '-';
				builder.Append(allowed ? (char)value : '_');
			}

			return builder.ToString();
		}

		private class CompletionLog
		{
			public readonly List<MikanAPIResult> Results = new List<MikanAPIResult>();
			public readonly ManualResetEventSlim Done = new ManualResetEventSlim(false);

			public void OnCompleted(MikanAPIResult result)
			{
				lock (Results)
				{
					Results.Add(result);
				}
				Done.Set();
			}
		}

		// Records each post. Respond answers inside the post call, Defer holds the answer until
		// the test calls CompletePending, and Thread answers from a new thread.
		private class FakeUploadTransport : IMikanAvatarUploadTransport
		{
			public enum AnswerMode
			{
				Respond,
				Defer,
				Thread
			}

			// Whether a post call throws, in place of its answer or after it
			public enum ThrowMode
			{
				None,
				Instead,
				AfterAnswer
			}

			public class Post
			{
				public string Url;
				public byte[] Body;
				public string FilePath;
				public MikanAvatarPostCompleted OnCompleted;
			}

			public AnswerMode Mode = AnswerMode.Respond;
			public MikanAvatarPostOutcome AnswerOutcome = MikanAvatarPostOutcome.Responded;
			public int AnswerStatus = 200;
			public ThrowMode Throw = ThrowMode.None;
			public readonly List<Post> Posts = new List<Post>();
			public int MaxPostsInFlight;
			private int _postsInFlight;

			public void PostBytes(string url, byte[] body, MikanAvatarPostCompleted onCompleted)
			{
				Add(new Post() { Url = url, Body = body, OnCompleted = onCompleted });
			}

			public void PostFile(string url, string filePath, MikanAvatarPostCompleted onCompleted)
			{
				Add(new Post() { Url = url, FilePath = filePath, OnCompleted = onCompleted });
			}

			public void CompletePending(int postIndex, MikanAvatarPostOutcome outcome, int httpStatus)
			{
				Posts[postIndex].OnCompleted(outcome, httpStatus);
			}

			private void Add(Post post)
			{
				lock (Posts)
				{
					Posts.Add(post);
					MaxPostsInFlight = Math.Max(MaxPostsInFlight, Interlocked.Increment(ref _postsInFlight));
				}

				if (Mode == AnswerMode.Respond)
				{
					if (Throw != ThrowMode.Instead)
					{
						Answer(post);
					}
					if (Throw != ThrowMode.None)
					{
						throw new InvalidOperationException("the transport failed");
					}
				}
				else if (Mode == AnswerMode.Thread)
				{
					new Thread(() =>
					{
						Thread.Sleep(5);
						Answer(post);
					}).Start();
				}
			}

			private void Answer(Post post)
			{
				Interlocked.Decrement(ref _postsInFlight);
				post.OnCompleted(AnswerOutcome, AnswerStatus);
			}
		}
	}
}
