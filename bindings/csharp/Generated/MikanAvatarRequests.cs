// This file is auto generated. DO NO EDIT.
using Newtonsoft.Json.Linq;
using System;
using System.Collections.Generic;

namespace MikanXR
{
	public class CloseAvatarDataBuffer : MikanRequest
	{

		public CloseAvatarDataBuffer()
		{
			requestTypeName = "CloseAvatarDataBuffer";
		}

		public override string ResponseTypeName => nameof(MikanResponse);
	};

	public class OpenAvatarDataBuffer : MikanRequest
	{
		public string recording_id = "";
		public int shot_index;

		public OpenAvatarDataBuffer()
		{
			requestTypeName = "OpenAvatarDataBuffer";
		}

		public override string ResponseTypeName => nameof(MikanResponse);

		public override void WriteFields(JObject json)
		{
			base.WriteFields(json);
			json.Add("recording_id", MikanJson.WriteString(this.recording_id));
			json.Add("shot_index", MikanJson.WriteInt(this.shot_index));
		}

		public override void ReadFields(JObject json)
		{
			base.ReadFields(json);
			this.recording_id = MikanJson.ReadString(MikanJson.Field(json, "recording_id"));
			this.shot_index = MikanJson.ReadInt(MikanJson.Field(json, "shot_index"));
		}

		public override bool TryGetField(string fieldName, out object value)
		{
			switch (fieldName)
			{
				case "recording_id": value = this.recording_id; return true;
				case "shot_index": value = this.shot_index; return true;
			}
			return base.TryGetField(fieldName, out value);
		}

		public override bool TrySetField(string fieldName, object value)
		{
			switch (fieldName)
			{
				case "recording_id": return MikanJson.TryAssign(value, ref this.recording_id);
				case "shot_index": return MikanJson.TryAssign(value, ref this.shot_index);
			}
			return base.TrySetField(fieldName, value);
		}
	};

	public class RegisterAvatar : MikanRequest
	{
		public int avatar_id;
		public string name = "";
		public string model_sha256 = "";
		public List<string> joint_names = new List<string>();
		public List<int> joint_parents = new List<int>();
		public List<float> rest_pose = new List<float>();
		public List<string> morph_target_names = new List<string>();

		public RegisterAvatar()
		{
			requestTypeName = "RegisterAvatar";
		}

		public override string ResponseTypeName => nameof(MikanResponse);

		public override void WriteFields(JObject json)
		{
			base.WriteFields(json);
			json.Add("avatar_id", MikanJson.WriteInt(this.avatar_id));
			json.Add("name", MikanJson.WriteString(this.name));
			json.Add("model_sha256", MikanJson.WriteString(this.model_sha256));
			json.Add("joint_names", MikanJson.WriteList(this.joint_names, e0 => MikanJson.WriteString(e0)));
			json.Add("joint_parents", MikanJson.WriteList(this.joint_parents, e0 => MikanJson.WriteInt(e0)));
			json.Add("rest_pose", MikanJson.WriteList(this.rest_pose, e0 => MikanJson.WriteFloat(e0)));
			json.Add("morph_target_names", MikanJson.WriteList(this.morph_target_names, e0 => MikanJson.WriteString(e0)));
		}

		public override void ReadFields(JObject json)
		{
			base.ReadFields(json);
			this.avatar_id = MikanJson.ReadInt(MikanJson.Field(json, "avatar_id"));
			this.name = MikanJson.ReadString(MikanJson.Field(json, "name"));
			this.model_sha256 = MikanJson.ReadString(MikanJson.Field(json, "model_sha256"));
			this.joint_names = MikanJson.ReadList(MikanJson.Field(json, "joint_names"), this.joint_names, e0 => MikanJson.ReadString(e0));
			this.joint_parents = MikanJson.ReadList(MikanJson.Field(json, "joint_parents"), this.joint_parents, e0 => MikanJson.ReadInt(e0));
			this.rest_pose = MikanJson.ReadList(MikanJson.Field(json, "rest_pose"), this.rest_pose, e0 => MikanJson.ReadFloat(e0));
			this.morph_target_names = MikanJson.ReadList(MikanJson.Field(json, "morph_target_names"), this.morph_target_names, e0 => MikanJson.ReadString(e0));
		}

		public override bool TryGetField(string fieldName, out object value)
		{
			switch (fieldName)
			{
				case "avatar_id": value = this.avatar_id; return true;
				case "name": value = this.name; return true;
				case "model_sha256": value = this.model_sha256; return true;
				case "joint_names": value = this.joint_names; return true;
				case "joint_parents": value = this.joint_parents; return true;
				case "rest_pose": value = this.rest_pose; return true;
				case "morph_target_names": value = this.morph_target_names; return true;
			}
			return base.TryGetField(fieldName, out value);
		}

		public override bool TrySetField(string fieldName, object value)
		{
			switch (fieldName)
			{
				case "avatar_id": return MikanJson.TryAssign(value, ref this.avatar_id);
				case "name": return MikanJson.TryAssign(value, ref this.name);
				case "model_sha256": return MikanJson.TryAssign(value, ref this.model_sha256);
				case "joint_names": return MikanJson.TryAssign(value, ref this.joint_names);
				case "joint_parents": return MikanJson.TryAssign(value, ref this.joint_parents);
				case "rest_pose": return MikanJson.TryAssign(value, ref this.rest_pose);
				case "morph_target_names": return MikanJson.TryAssign(value, ref this.morph_target_names);
			}
			return base.TrySetField(fieldName, value);
		}
	};

	public class UnregisterAvatar : MikanRequest
	{
		public int avatar_id;

		public UnregisterAvatar()
		{
			requestTypeName = "UnregisterAvatar";
		}

		public override string ResponseTypeName => nameof(MikanResponse);

		public override void WriteFields(JObject json)
		{
			base.WriteFields(json);
			json.Add("avatar_id", MikanJson.WriteInt(this.avatar_id));
		}

		public override void ReadFields(JObject json)
		{
			base.ReadFields(json);
			this.avatar_id = MikanJson.ReadInt(MikanJson.Field(json, "avatar_id"));
		}

		public override bool TryGetField(string fieldName, out object value)
		{
			switch (fieldName)
			{
				case "avatar_id": value = this.avatar_id; return true;
			}
			return base.TryGetField(fieldName, out value);
		}

		public override bool TrySetField(string fieldName, object value)
		{
			switch (fieldName)
			{
				case "avatar_id": return MikanJson.TryAssign(value, ref this.avatar_id);
			}
			return base.TrySetField(fieldName, value);
		}
	};

	public class UploadAvatarDataBuffer : MikanRequest
	{
		public string recording_id = "";

		public UploadAvatarDataBuffer()
		{
			requestTypeName = "UploadAvatarDataBuffer";
		}

		public override string ResponseTypeName => nameof(MikanResponse);

		public override void WriteFields(JObject json)
		{
			base.WriteFields(json);
			json.Add("recording_id", MikanJson.WriteString(this.recording_id));
		}

		public override void ReadFields(JObject json)
		{
			base.ReadFields(json);
			this.recording_id = MikanJson.ReadString(MikanJson.Field(json, "recording_id"));
		}

		public override bool TryGetField(string fieldName, out object value)
		{
			switch (fieldName)
			{
				case "recording_id": value = this.recording_id; return true;
			}
			return base.TryGetField(fieldName, out value);
		}

		public override bool TrySetField(string fieldName, object value)
		{
			switch (fieldName)
			{
				case "recording_id": return MikanJson.TryAssign(value, ref this.recording_id);
			}
			return base.TrySetField(fieldName, value);
		}
	};

	public class UploadAvatarModel : MikanRequest
	{
		public string recording_id = "";
		public string model_sha256 = "";
		public string model_path = "";
		public IntPtr model_data;
		public long model_data_size;

		public UploadAvatarModel()
		{
			requestTypeName = "UploadAvatarModel";
		}

		public override string ResponseTypeName => nameof(MikanResponse);

		public override void WriteFields(JObject json)
		{
			base.WriteFields(json);
			json.Add("recording_id", MikanJson.WriteString(this.recording_id));
			json.Add("model_sha256", MikanJson.WriteString(this.model_sha256));
			json.Add("model_path", MikanJson.WriteString(this.model_path));
			json.Add("model_data", MikanJson.WritePointer(this.model_data));
			json.Add("model_data_size", MikanJson.WriteLong(this.model_data_size));
		}

		public override void ReadFields(JObject json)
		{
			base.ReadFields(json);
			this.recording_id = MikanJson.ReadString(MikanJson.Field(json, "recording_id"));
			this.model_sha256 = MikanJson.ReadString(MikanJson.Field(json, "model_sha256"));
			this.model_path = MikanJson.ReadString(MikanJson.Field(json, "model_path"));
			this.model_data = MikanJson.ReadPointer(MikanJson.Field(json, "model_data"));
			this.model_data_size = MikanJson.ReadLong(MikanJson.Field(json, "model_data_size"));
		}

		public override bool TryGetField(string fieldName, out object value)
		{
			switch (fieldName)
			{
				case "recording_id": value = this.recording_id; return true;
				case "model_sha256": value = this.model_sha256; return true;
				case "model_path": value = this.model_path; return true;
				case "model_data": value = this.model_data; return true;
				case "model_data_size": value = this.model_data_size; return true;
			}
			return base.TryGetField(fieldName, out value);
		}

		public override bool TrySetField(string fieldName, object value)
		{
			switch (fieldName)
			{
				case "recording_id": return MikanJson.TryAssign(value, ref this.recording_id);
				case "model_sha256": return MikanJson.TryAssign(value, ref this.model_sha256);
				case "model_path": return MikanJson.TryAssign(value, ref this.model_path);
				case "model_data": return MikanJson.TryAssign(value, ref this.model_data);
				case "model_data_size": return MikanJson.TryAssign(value, ref this.model_data_size);
			}
			return base.TrySetField(fieldName, value);
		}
	};

	public class WriteAvatarPose : MikanRequest
	{
		public int avatar_id;
		public long client_frame_index = -1L;
		public MikanMatrix4f root_transform = new MikanMatrix4f();
		public List<float> joint_poses = new List<float>();
		public List<float> morph_weights = new List<float>();

		public WriteAvatarPose()
		{
			requestTypeName = "WriteAvatarPose";
		}

		public override string ResponseTypeName => nameof(MikanResponse);

		public override void WriteFields(JObject json)
		{
			base.WriteFields(json);
			json.Add("avatar_id", MikanJson.WriteInt(this.avatar_id));
			json.Add("client_frame_index", MikanJson.WriteLong(this.client_frame_index));
			json.Add("root_transform", MikanJson.WriteObject(this.root_transform));
			json.Add("joint_poses", MikanJson.WriteList(this.joint_poses, e0 => MikanJson.WriteFloat(e0)));
			json.Add("morph_weights", MikanJson.WriteList(this.morph_weights, e0 => MikanJson.WriteFloat(e0)));
		}

		public override void ReadFields(JObject json)
		{
			base.ReadFields(json);
			this.avatar_id = MikanJson.ReadInt(MikanJson.Field(json, "avatar_id"));
			this.client_frame_index = MikanJson.ReadLong(MikanJson.Field(json, "client_frame_index"));
			this.root_transform = MikanJson.ReadObject(MikanJson.Field(json, "root_transform"), this.root_transform ?? new MikanMatrix4f());
			this.joint_poses = MikanJson.ReadList(MikanJson.Field(json, "joint_poses"), this.joint_poses, e0 => MikanJson.ReadFloat(e0));
			this.morph_weights = MikanJson.ReadList(MikanJson.Field(json, "morph_weights"), this.morph_weights, e0 => MikanJson.ReadFloat(e0));
		}

		public override bool TryGetField(string fieldName, out object value)
		{
			switch (fieldName)
			{
				case "avatar_id": value = this.avatar_id; return true;
				case "client_frame_index": value = this.client_frame_index; return true;
				case "root_transform": value = this.root_transform; return true;
				case "joint_poses": value = this.joint_poses; return true;
				case "morph_weights": value = this.morph_weights; return true;
			}
			return base.TryGetField(fieldName, out value);
		}

		public override bool TrySetField(string fieldName, object value)
		{
			switch (fieldName)
			{
				case "avatar_id": return MikanJson.TryAssign(value, ref this.avatar_id);
				case "client_frame_index": return MikanJson.TryAssign(value, ref this.client_frame_index);
				case "root_transform": return MikanJson.TryAssign(value, ref this.root_transform);
				case "joint_poses": return MikanJson.TryAssign(value, ref this.joint_poses);
				case "morph_weights": return MikanJson.TryAssign(value, ref this.morph_weights);
			}
			return base.TrySetField(fieldName, value);
		}
	};

}
