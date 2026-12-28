// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

using System;
using System.Collections.Generic;
using System.Globalization;
using System.Text;

namespace MikanXR
{
	// The avatar data writer for a host that loads no Mikan DLL. It keeps the native writer's
	// rules and writes the same "mikan-avatar-track" version 2 bytes, but holds each shot's track
	// in memory rather than in a temp file, and posts the uploads through the host's
	// IMikanAvatarUploadTransport. It uses no file access, interop, or thread of its own, so it
	// compiles into hosts that forbid them.
	//
	// Where it has no file access it differs from the native writer: UploadAvatarModel uploads a
	// model from modelPath only and answers InvalidParam when the path is empty, and a path that
	// names no file fails when the transport posts it rather than at the call.
	//
	// The uploads run one at a time, each queued behind the one before, as the native upload
	// worker runs them. An upload's completion is called from the thread the transport called
	// back on, or inside the upload call when the transport finishes a post before returning.
	public class MikanManagedAvatarDataWriter : IMikanAvatarDataWriter
	{
		private const uint FormatVersion= 2;
		private const string FormatName= "mikan-avatar-track";
		private const int TrailerOffsetPosition= 16;
		private const int FloatsPerJoint= 7;
		private const int RootTransformFloats= 16;
		private static readonly byte[] s_magic= { (byte)'M', (byte)'K', (byte)'A', (byte)'V', (byte)'T', (byte)'R', (byte)'K', 0 };

		private class AvatarEntry
		{
			public int AvatarId;
			public string Name;
			public string ModelSha256;
			public readonly List<string> JointNames= new List<string>();
			public int[] JointParents;
			public float[] RestPose;
			public readonly List<string> MorphTargetNames= new List<string>();
		}

		// A completed track waiting to be uploaded
		private class ClosedShot
		{
			// The name the native writer gives the shot's file, which decides what counts as the
			// same shot
			public string ShotKey;
			public string RecordingId;
			public int ShotIndex;
			public byte[] Bytes;
		}

		private class UploadPost
		{
			public string Url;
			// A track's bytes, or null for a model posted from FilePath
			public byte[] Body;
			public string FilePath;
			// The shot the post uploads, null for a model
			public ClosedShot Shot;
		}

		private class UploadJob
		{
			public readonly List<UploadPost> Posts= new List<UploadPost>();
			public int NextPost;
			public bool IsPostRunning;
			// The first failure among the posts, or Success
			public MikanAPIResult Result= MikanAPIResult.Success;
			public MikanAvatarUploadCompleted OnCompleted;
		}

		private readonly object _lock= new object();
		private readonly string _clientName;
		private readonly string _sanitizedClientName;
		private readonly IMikanAvatarUploadTransport _transport;

		// The open buffer and what it records. The recording id outlives the close, naming the
		// recording opened last.
		private TrackBytes _track;
		private string _recordingId= "";
		private int _shotIndex;
		private bool _isOpen;
		// Set by the open buffer's first failed pose write, after which every pose is refused
		private bool _writeFailed;

		// Every registration, in order. A record names its avatar by index into this table.
		private readonly List<AvatarEntry> _avatarTable= new List<AvatarEntry>();
		// The client's avatar id to the table index of its current registration
		private readonly Dictionary<int, int> _registeredAvatars= new Dictionary<int, int>();
		private ulong _recordCount;

		// The completed tracks not yet uploaded, in the order they closed
		private readonly List<ClosedShot> _closedShots= new List<ClosedShot>();
		// The shots an upload holds
		private readonly HashSet<string> _uploadingShotKeys= new HashSet<string>();

		private readonly Queue<UploadJob> _queuedJobs= new Queue<UploadJob>();
		private UploadJob _runningJob;
		// Set while one thread runs the upload loop, so a post that completes inside the transport
		// call is taken up by that loop rather than by a nested one
		private bool _isPumping;

		// clientName is the name the client initialized with, which the editor's avatars route
		// checks against the connected clients
		public MikanManagedAvatarDataWriter(string clientName, IMikanAvatarUploadTransport transport)
		{
			_clientName= ToCString(clientName) ?? "";
			_sanitizedClientName= SanitizeFileNamePart(_clientName);
			_transport= transport;
		}

		public MikanAPIResult OpenAvatarDataBuffer(string recordingId, int shotIndex)
		{
			if (recordingId == null)
			{
				return MikanAPIResult.NullParam;
			}
			if (shotIndex < 0)
			{
				return MikanAPIResult.InvalidParam;
			}

			recordingId= ToCString(recordingId);

			lock (_lock)
			{
				if (_isOpen)
				{
					return MikanAPIResult.RequestFailed;
				}

				string shotKey= MakeShotKey(recordingId, shotIndex);
				if (_uploadingShotKeys.Contains(shotKey))
				{
					return MikanAPIResult.RequestFailed;
				}

				// The same shot opened again replaces its closed buffer, which no upload holds
				_closedShots.RemoveAll(closed => closed.ShotKey == shotKey);

				// Only the recording being written is still uploaded, so every other recording's
				// closed shots go. One an upload holds is dropped when its post ends.
				_closedShots.RemoveAll(closed => closed.RecordingId != recordingId && !_uploadingShotKeys.Contains(closed.ShotKey));

				_track= new TrackBytes();
				_recordingId= recordingId;
				_shotIndex= shotIndex;
				_avatarTable.Clear();
				_registeredAvatars.Clear();
				_recordCount= 0;
				_writeFailed= false;
				_isOpen= true;

				// The trailer offset stays 0 until the buffer closes
				_track.Reserve(s_magic.Length + 16);
				_track.WriteBytes(s_magic);
				_track.WriteUInt32(FormatVersion);
				_track.WriteUInt32(0);
				_track.WriteUInt64(0);
			}

			return MikanAPIResult.Success;
		}

		public MikanAPIResult CloseAvatarDataBuffer()
		{
			lock (_lock)
			{
				if (!_isOpen)
				{
					return MikanAPIResult.RequestFailed;
				}

				byte[] trailer= Encoding.UTF8.GetBytes(BuildTrailerLocked());
				int trailerOffset= _track.Length;
				bool written= _track.Reserve(trailer.Length);
				if (written)
				{
					_track.WriteBytes(trailer);
					_track.PatchUInt64(TrailerOffsetPosition, (ulong)trailerOffset);
				}

				var closed= written
					? new ClosedShot()
					{
						ShotKey= MakeShotKey(_recordingId, _shotIndex),
						RecordingId= _recordingId,
						ShotIndex= _shotIndex,
						Bytes= _track.ToArray()
					}
					: null;

				// A buffer that could not be completed is discarded
				_track= null;
				_isOpen= false;

				if (closed == null)
				{
					return MikanAPIResult.GeneralError;
				}

				_closedShots.Add(closed);
			}

			return MikanAPIResult.Success;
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
			lock (_lock)
			{
				if (!_isOpen)
				{
					return MikanAPIResult.RequestFailed;
				}
				if (_registeredAvatars.ContainsKey(avatarId))
				{
					return MikanAPIResult.InvalidParam;
				}
				if (jointCount != 0 && (jointParents == null || restPose == null))
				{
					return MikanAPIResult.NullParam;
				}

				// The native writer reads as many entries as the counts say, and this one checks
				// that the arrays hold them
				if (jointCount < 0 || morphTargetCount < 0 ||
					(jointCount > 0 && (jointParents.Length < jointCount || restPose.Length < (long)FloatsPerJoint * jointCount)))
				{
					return MikanAPIResult.MalformedParameters;
				}

				var entry= new AvatarEntry()
				{
					AvatarId= avatarId,
					Name= ToCString(name) ?? "",
					ModelSha256= ToCString(modelSha256) ?? ""
				};

				if (!TrySplitNames(jointNames, jointCount, entry.JointNames) ||
					!TrySplitNames(morphTargetNames, morphTargetCount, entry.MorphTargetNames))
				{
					return MikanAPIResult.MalformedParameters;
				}

				entry.JointParents= new int[jointCount];
				for (int jointIndex= 0; jointIndex < jointCount; ++jointIndex)
				{
					int parentIndex= jointParents[jointIndex];
					if (parentIndex < -1 || parentIndex >= jointIndex)
					{
						return MikanAPIResult.MalformedParameters;
					}

					entry.JointParents[jointIndex]= parentIndex;
				}

				entry.RestPose= new float[FloatsPerJoint * jointCount];
				if (jointCount > 0)
				{
					Array.Copy(restPose, entry.RestPose, entry.RestPose.Length);
				}

				_registeredAvatars[avatarId]= _avatarTable.Count;
				_avatarTable.Add(entry);
			}

			return MikanAPIResult.Success;
		}

		public MikanAPIResult UnregisterAvatar(int avatarId)
		{
			lock (_lock)
			{
				if (!_isOpen)
				{
					return MikanAPIResult.RequestFailed;
				}
				if (!_registeredAvatars.Remove(avatarId))
				{
					return MikanAPIResult.InvalidParam;
				}
			}

			return MikanAPIResult.Success;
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
			lock (_lock)
			{
				if (!_isOpen)
				{
					return MikanAPIResult.RequestFailed;
				}
				if (_writeFailed)
				{
					return MikanAPIResult.GeneralError;
				}

				int tableIndex;
				if (!_registeredAvatars.TryGetValue(avatarId, out tableIndex))
				{
					return MikanAPIResult.InvalidParam;
				}

				AvatarEntry entry= _avatarTable[tableIndex];
				if (rootTransformRowMajor == null ||
					(jointFloatCount != 0 && jointPoses == null) ||
					(morphCount != 0 && morphWeights == null))
				{
					return MikanAPIResult.NullParam;
				}
				if (jointFloatCount != FloatsPerJoint * entry.JointNames.Count ||
					morphCount != entry.MorphTargetNames.Count)
				{
					return MikanAPIResult.MalformedParameters;
				}
				if (rootTransformRowMajor.Length < RootTransformFloats ||
					(jointFloatCount > 0 && jointPoses.Length < jointFloatCount) ||
					(morphCount > 0 && morphWeights.Length < morphCount))
				{
					return MikanAPIResult.MalformedParameters;
				}

				// The bytes after the size field: the avatar index, the frame index, then the floats
				long recordBytes= 4 + 8 + 4L * (RootTransformFloats + jointFloatCount + morphCount);
				if (!_track.Reserve(4 + recordBytes))
				{
					_writeFailed= true;
					return MikanAPIResult.GeneralError;
				}

				_track.WriteUInt32((uint)recordBytes);
				_track.WriteUInt32((uint)tableIndex);
				_track.WriteUInt64((ulong)clientFrameIndex);
				_track.WriteSingles(rootTransformRowMajor, RootTransformFloats);
				_track.WriteSingles(jointPoses, jointFloatCount);
				_track.WriteSingles(morphWeights, morphCount);

				++_recordCount;
			}

			return MikanAPIResult.Success;
		}

		public MikanAPIResult UploadAvatarDataBuffer(
			string httpBaseUrl,
			string recordingId,
			MikanAvatarUploadCompleted onCompleted)
		{
			if (httpBaseUrl == null || recordingId == null)
			{
				return MikanAPIResult.NullParam;
			}

			httpBaseUrl= ToCString(httpBaseUrl);
			recordingId= ToCString(recordingId);
			if (httpBaseUrl.Length == 0 || recordingId.Length == 0)
			{
				return MikanAPIResult.InvalidParam;
			}

			lock (_lock)
			{
				// The open buffer's shot is not complete yet
				if (_isOpen && _recordingId == recordingId)
				{
					return MikanAPIResult.RequestFailed;
				}

				var shots= new List<ClosedShot>();
				foreach (ClosedShot closed in _closedShots)
				{
					if (closed.RecordingId != recordingId)
					{
						continue;
					}
					if (_uploadingShotKeys.Contains(closed.ShotKey))
					{
						return MikanAPIResult.RequestFailed;
					}

					shots.Add(closed);
				}
				if (shots.Count == 0)
				{
					return MikanAPIResult.NoData;
				}

				shots.Sort((a, b) => a.ShotIndex.CompareTo(b.ShotIndex));

				// One upload posts every shot in turn, so its completion reports them all at once
				var job= new UploadJob() { OnCompleted= onCompleted };
				foreach (ClosedShot shot in shots)
				{
					_uploadingShotKeys.Add(shot.ShotKey);

					string pathAndQuery=
						"/recordings/avatars?recording=" + PercentEncode(shot.RecordingId) +
						"&shot=" + shot.ShotIndex.ToString(CultureInfo.InvariantCulture) +
						"&client=" + PercentEncode(_clientName);
					job.Posts.Add(new UploadPost() { Url= JoinUrl(httpBaseUrl, pathAndQuery), Body= shot.Bytes, Shot= shot });
				}

				_queuedJobs.Enqueue(job);
			}

			PumpUploads();

			return MikanAPIResult.Success;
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
			if (httpBaseUrl == null || recordingId == null || modelSha256 == null)
			{
				return MikanAPIResult.NullParam;
			}

			httpBaseUrl= ToCString(httpBaseUrl);
			recordingId= ToCString(recordingId);
			modelSha256= ToCString(modelSha256);
			modelPath= ToCString(modelPath) ?? "";
			if (httpBaseUrl.Length == 0 || recordingId.Length == 0 || modelSha256.Length == 0)
			{
				return MikanAPIResult.InvalidParam;
			}

			// Reading the bytes behind modelData would take interop, so a model comes from its file
			if (modelPath.Length == 0)
			{
				return MikanAPIResult.InvalidParam;
			}

			string pathAndQuery=
				"/recordings/models?recording=" + PercentEncode(recordingId) +
				"&sha256=" + PercentEncode(modelSha256);

			var job= new UploadJob() { OnCompleted= onCompleted };
			job.Posts.Add(new UploadPost() { Url= JoinUrl(httpBaseUrl, pathAndQuery), FilePath= modelPath });

			lock (_lock)
			{
				_queuedJobs.Enqueue(job);
			}

			PumpUploads();

			return MikanAPIResult.Success;
		}

		// The bytes of a closed shot not yet uploaded, or null
		internal byte[] GetClosedShotBytes(string recordingId, int shotIndex)
		{
			lock (_lock)
			{
				string shotKey= MakeShotKey(ToCString(recordingId) ?? "", shotIndex);
				ClosedShot closed= _closedShots.Find(shot => shot.ShotKey == shotKey);

				return closed != null ? (byte[])closed.Bytes.Clone() : null;
			}
		}

		// Starts the next post, or completes the running upload, until a post is out or nothing
		// is queued. One thread runs the loop at a time. A post's completion calls back in, and
		// either finds the loop running, which then takes the next post up, or runs it itself.
		private void PumpUploads()
		{
			lock (_lock)
			{
				if (_isPumping)
				{
					return;
				}

				_isPumping= true;
			}

			bool stopped= false;
			try
			{
				for (;;)
				{
					UploadJob job;
					UploadPost post= null;
					int postIndex= 0;
					bool isJobFinished= false;

					lock (_lock)
					{
						if (_runningJob == null && _queuedJobs.Count > 0)
						{
							_runningJob= _queuedJobs.Dequeue();
						}

						job= _runningJob;
						if (job == null || job.IsPostRunning)
						{
							// The running post's completion starts the loop again
							_isPumping= false;
							stopped= true;
							return;
						}

						if (job.NextPost >= job.Posts.Count)
						{
							_runningJob= null;
							isJobFinished= true;
						}
						else
						{
							postIndex= job.NextPost;
							post= job.Posts[postIndex];
							job.IsPostRunning= true;
						}
					}

					if (isJobFinished)
					{
						if (job.OnCompleted != null)
						{
							job.OnCompleted(job.Result);
						}
						continue;
					}

					MikanAvatarPostCompleted onPosted=
						(outcome, httpStatus) => EndPost(job, postIndex, ToUploadResult(outcome, httpStatus));
					try
					{
						if (post.Body != null)
						{
							_transport.PostBytes(post.Url, post.Body, onPosted);
						}
						else
						{
							_transport.PostFile(post.Url, post.FilePath, onPosted);
						}
					}
					catch (Exception)
					{
						// The upload is still owed its one completion when the transport throws
						EndPost(job, postIndex, MikanAPIResult.GeneralError);
					}
				}
			}
			finally
			{
				// A completion that threw leaves the queue to the next upload or post to restart
				if (!stopped)
				{
					lock (_lock)
					{
						_isPumping= false;
					}
				}
			}
		}

		private void EndPost(UploadJob job, int postIndex, MikanAPIResult result)
		{
			lock (_lock)
			{
				// A second call for the same post, or one after its post call threw, is ignored
				if (job != _runningJob || !job.IsPostRunning || job.NextPost != postIndex)
				{
					return;
				}

				// A shot that landed is dropped, and one that failed stays for another try unless a
				// later recording has opened since
				ClosedShot shot= job.Posts[postIndex].Shot;
				if (shot != null)
				{
					_uploadingShotKeys.Remove(shot.ShotKey);
					if (result == MikanAPIResult.Success || shot.RecordingId != _recordingId)
					{
						_closedShots.RemoveAll(closed => closed.ShotKey == shot.ShotKey);
					}
				}

				if (job.Result == MikanAPIResult.Success)
				{
					job.Result= result;
				}

				job.IsPostRunning= false;
				++job.NextPost;
			}

			PumpUploads();
		}

		private static MikanAPIResult ToUploadResult(MikanAvatarPostOutcome outcome, int httpStatus)
		{
			switch (outcome)
			{
				case MikanAvatarPostOutcome.Responded:
					if (httpStatus >= 200 && httpStatus < 300)
					{
						return MikanAPIResult.Success;
					}
					// No status means the server was never heard from
					return httpStatus == 0 ? MikanAPIResult.SocketError : MikanAPIResult.RequestFailed;
				case MikanAvatarPostOutcome.NoResponse:
					return MikanAPIResult.SocketError;
				case MikanAvatarPostOutcome.Canceled:
					return MikanAPIResult.Canceled;
				default:
					return MikanAPIResult.GeneralError;
			}
		}

		// The trailer the native writer's JSON library writes: compact, each object's keys in
		// byte order, every float widened to a double
		private string BuildTrailerLocked()
		{
			var json= new StringBuilder();
			json.Append("{\"avatars\":[");
			for (int tableIndex= 0; tableIndex < _avatarTable.Count; ++tableIndex)
			{
				AvatarEntry entry= _avatarTable[tableIndex];
				if (tableIndex > 0)
				{
					json.Append(',');
				}

				json.Append("{\"id\":").Append(entry.AvatarId.ToString(CultureInfo.InvariantCulture));
				json.Append(",\"joint_names\":");
				AppendJsonStrings(json, entry.JointNames);
				json.Append(",\"joint_parents\":[");
				for (int index= 0; index < entry.JointParents.Length; ++index)
				{
					if (index > 0)
					{
						json.Append(',');
					}
					json.Append(entry.JointParents[index].ToString(CultureInfo.InvariantCulture));
				}
				json.Append("],\"model_sha256\":");
				AppendJsonString(json, entry.ModelSha256);
				json.Append(",\"morph_target_names\":");
				AppendJsonStrings(json, entry.MorphTargetNames);
				json.Append(",\"name\":");
				AppendJsonString(json, entry.Name);
				json.Append(",\"rest_pose\":[");
				for (int index= 0; index < entry.RestPose.Length; ++index)
				{
					if (index > 0)
					{
						json.Append(',');
					}
					AppendJsonFloat(json, entry.RestPose[index]);
				}
				json.Append("]}");
			}

			json.Append("],\"client_id\":");
			AppendJsonString(json, _clientName);
			json.Append(",\"format\":");
			AppendJsonString(json, FormatName);
			json.Append(",\"record_count\":").Append(_recordCount.ToString(CultureInfo.InvariantCulture));
			json.Append(",\"recording_id\":");
			AppendJsonString(json, _recordingId);
			json.Append(",\"shot_index\":").Append(_shotIndex.ToString(CultureInfo.InvariantCulture));
			json.Append(",\"version\":").Append(FormatVersion.ToString(CultureInfo.InvariantCulture));
			json.Append('}');

			return json.ToString();
		}

		private static void AppendJsonStrings(StringBuilder json, List<string> values)
		{
			json.Append('[');
			for (int index= 0; index < values.Count; ++index)
			{
				if (index > 0)
				{
					json.Append(',');
				}
				AppendJsonString(json, values[index]);
			}
			json.Append(']');
		}

		// Escapes as the native writer's JSON library does with its non-ASCII output left as UTF-8.
		// A lone surrogate becomes U+FFFD when the text is encoded, as it does on the way to the
		// native writer.
		private static void AppendJsonString(StringBuilder json, string text)
		{
			json.Append('"');
			foreach (char c in text)
			{
				switch (c)
				{
					case '"':
						json.Append("\\\"");
						break;
					case '\\':
						json.Append("\\\\");
						break;
					case '\b':
						json.Append("\\b");
						break;
					case '\f':
						json.Append("\\f");
						break;
					case '\n':
						json.Append("\\n");
						break;
					case '\r':
						json.Append("\\r");
						break;
					case '\t':
						json.Append("\\t");
						break;
					default:
						if (c < 0x20)
						{
							json.Append("\\u").Append(((int)c).ToString("x4", CultureInfo.InvariantCulture));
						}
						else
						{
							json.Append(c);
						}
						break;
				}
			}
			json.Append('"');
		}

		// The shortest digits that read back as the same double, laid out as the native writer's
		// JSON library lays them out: plain notation for a decimal point within 15 digits, and
		// otherwise d.ddde+XX. A value that is not finite is null.
		private static void AppendJsonFloat(StringBuilder json, float singleValue)
		{
			double value= singleValue;
			if (double.IsNaN(value) || double.IsInfinity(value))
			{
				json.Append("null");
				return;
			}

			if (BitConverter.DoubleToInt64Bits(value) < 0)
			{
				json.Append('-');
				value= -value;
			}

			if (value == 0.0)
			{
				json.Append("0.0");
				return;
			}

			// "R" can miss the round trip on .NET Framework, where G17 always makes it
			string text= value.ToString("R", CultureInfo.InvariantCulture);
			if (double.Parse(text, NumberStyles.Float, CultureInfo.InvariantCulture) != value)
			{
				text= value.ToString("G17", CultureInfo.InvariantCulture);
			}

			// Split into the significant digits and where the decimal point sits among them
			int exponent= 0;
			int exponentStart= text.IndexOfAny(new[] { 'E', 'e' });
			if (exponentStart >= 0)
			{
				exponent= int.Parse(text.Substring(exponentStart + 1), NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture);
				text= text.Substring(0, exponentStart);
			}

			int pointIndex= text.IndexOf('.');
			string digits= pointIndex >= 0 ? text.Remove(pointIndex, 1) : text;
			int point= (pointIndex >= 0 ? pointIndex : text.Length) + exponent;

			int leadingZeros= 0;
			while (leadingZeros < digits.Length - 1 && digits[leadingZeros] == '0')
			{
				++leadingZeros;
			}
			digits= digits.Substring(leadingZeros).TrimEnd('0');
			point-= leadingZeros;

			const int minExponent= -4;
			const int maxExponent= 15;
			int digitCount= digits.Length;
			if (digitCount <= point && point <= maxExponent)
			{
				// digits[000].0
				json.Append(digits).Append('0', point - digitCount).Append(".0");
			}
			else if (0 < point && point <= maxExponent)
			{
				// dig.its
				json.Append(digits, 0, point).Append('.').Append(digits, point, digitCount - point);
			}
			else if (minExponent < point && point <= 0)
			{
				// 0.[000]digits
				json.Append("0.").Append('0', -point).Append(digits);
			}
			else
			{
				// d[.igits]e+XX, with at least two exponent digits
				json.Append(digits[0]);
				if (digitCount > 1)
				{
					json.Append('.').Append(digits, 1, digitCount - 1);
				}

				int decimalExponent= point - 1;
				json.Append('e').Append(decimalExponent < 0 ? '-' : '+');
				json.Append(Math.Abs(decimalExponent).ToString("00", CultureInfo.InvariantCulture));
			}
		}

		// Splits a '\n' separated list that must hold exactly count names. A count of 0 takes a
		// null or empty list.
		private static bool TrySplitNames(string text, int count, List<string> outNames)
		{
			outNames.Clear();

			text= ToCString(text);
			if (string.IsNullOrEmpty(text))
			{
				return count == 0;
			}

			outNames.AddRange(text.Split('\n'));
			return outNames.Count == count;
		}

		// The native writer takes each string as a C string, which ends at the first NUL
		private static string ToCString(string text)
		{
			if (text == null)
			{
				return null;
			}

			int end= text.IndexOf('\0');
			return end >= 0 ? text.Substring(0, end) : text;
		}

		private string MakeShotKey(string recordingId, int shotIndex)
		{
			return _sanitizedClientName + "_" + SanitizeFileNamePart(recordingId) + "_" +
				shotIndex.ToString(CultureInfo.InvariantCulture);
		}

		// Every UTF-8 byte outside [A-Za-z0-9._-] becomes '_'
		private static string SanitizeFileNamePart(string text)
		{
			byte[] bytes= Encoding.UTF8.GetBytes(text);
			var builder= new StringBuilder(bytes.Length);
			foreach (byte value in bytes)
			{
				bool allowed=
					(value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z') || (value >= '0' && value <= '9') ||
					value == '.' || value == '_' || value == '-';
				builder.Append(allowed ? (char)value : '_');
			}

			return builder.ToString();
		}

		// Every UTF-8 byte outside the unreserved set becomes %XX
		private static string PercentEncode(string text)
		{
			const string hexDigits= "0123456789ABCDEF";

			byte[] bytes= Encoding.UTF8.GetBytes(text);
			var builder= new StringBuilder(bytes.Length);
			foreach (byte value in bytes)
			{
				bool unreserved=
					(value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z') || (value >= '0' && value <= '9') ||
					value == '-' || value == '.' || value == '_' || value == '~';
				if (unreserved)
				{
					builder.Append((char)value);
				}
				else
				{
					builder.Append('%').Append(hexDigits[value >> 4]).Append(hexDigits[value & 0x0F]);
				}
			}

			return builder.ToString();
		}

		// The base URL may or may not end in a slash, and the path always starts with one
		private static string JoinUrl(string baseUrl, string pathAndQuery)
		{
			return baseUrl.TrimEnd('/') + pathAndQuery;
		}

		// A track's bytes, grown as records arrive and written little endian whatever the host
		private class TrackBytes
		{
			// The longest byte array the runtime allows
			private const int MaxLength= 0x7FFFFFC7;

			private byte[] _data= new byte[4096];
			private int _length;

			public int Length
			{
				get { return _length; }
			}

			// False when the track cannot grow by count bytes, which leaves it as it was
			public bool Reserve(long count)
			{
				long needed= _length + count;
				if (needed > MaxLength)
				{
					return false;
				}

				if (needed > _data.Length)
				{
					long capacity= Math.Max(needed, Math.Min(2L * _data.Length, MaxLength));
					var grown= new byte[capacity];
					Buffer.BlockCopy(_data, 0, grown, 0, _length);
					_data= grown;
				}

				return true;
			}

			public void WriteBytes(byte[] bytes)
			{
				Buffer.BlockCopy(bytes, 0, _data, _length, bytes.Length);
				_length+= bytes.Length;
			}

			public void WriteUInt32(uint value)
			{
				_data[_length]= (byte)value;
				_data[_length + 1]= (byte)(value >> 8);
				_data[_length + 2]= (byte)(value >> 16);
				_data[_length + 3]= (byte)(value >> 24);
				_length+= 4;
			}

			public void WriteUInt64(ulong value)
			{
				WriteUInt32((uint)value);
				WriteUInt32((uint)(value >> 32));
			}

			public void WriteSingles(float[] values, int count)
			{
				for (int index= 0; index < count; ++index)
				{
					WriteUInt32(SingleToBits(values[index]));
				}
			}

			public void PatchUInt64(int position, ulong value)
			{
				int end= _length;
				_length= position;
				WriteUInt64(value);
				_length= end;
			}

			public byte[] ToArray()
			{
				var bytes= new byte[_length];
				Buffer.BlockCopy(_data, 0, bytes, 0, _length);

				return bytes;
			}

			// A float's IEEE 754 bits, read from the double it widens to exactly, since
			// BitConverter.SingleToInt32Bits is missing from netstandard2.0 and GetBytes would
			// allocate per float
			private static uint SingleToBits(float value)
			{
				long bits= BitConverter.DoubleToInt64Bits(value);
				uint sign= bits < 0 ? 0x80000000u : 0u;
				int exponent= (int)((bits >> 52) & 0x7FF);
				long mantissa= bits & 0xFFFFFFFFFFFFFL;

				if (exponent == 0x7FF)
				{
					// Infinity, or a NaN with the top of its payload
					return sign | 0x7F800000u | (uint)(mantissa >> 29);
				}
				if (exponent == 0)
				{
					// A widened float is never a double subnormal, so this is a zero
					return sign;
				}

				int singleExponent= exponent - 1023 + 127;
				if (singleExponent > 0)
				{
					return sign | ((uint)singleExponent << 23) | (uint)(mantissa >> 29);
				}

				// A float subnormal: the significand with its leading bit, shifted to the
				// subnormal scale
				long significand= (mantissa | (1L << 52)) >> 29;
				return sign | (uint)(significand >> (1 - singleExponent));
			}
		}
	}
}
