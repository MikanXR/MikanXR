// This file is auto generated. DO NO EDIT.
using Newtonsoft.Json.Linq;
using System;
using System.Collections.Generic;

namespace MikanXR
{
	public class MikanRecordingShotStartedEvent : MikanEvent
	{
		public string recording_id = "";
		public int shot_index;
		public int scene_id = -1;
		public int camera_id = -1;
		public float frame_rate;

		public MikanRecordingShotStartedEvent()
		{
			eventTypeName = "MikanRecordingShotStartedEvent";
		}

		public override void WriteFields(JObject json)
		{
			base.WriteFields(json);
			json.Add("recording_id", MikanJson.WriteString(this.recording_id));
			json.Add("shot_index", MikanJson.WriteInt(this.shot_index));
			json.Add("scene_id", MikanJson.WriteInt(this.scene_id));
			json.Add("camera_id", MikanJson.WriteInt(this.camera_id));
			json.Add("frame_rate", MikanJson.WriteFloat(this.frame_rate));
		}

		public override void ReadFields(JObject json)
		{
			base.ReadFields(json);
			this.recording_id = MikanJson.ReadString(MikanJson.Field(json, "recording_id"));
			this.shot_index = MikanJson.ReadInt(MikanJson.Field(json, "shot_index"));
			this.scene_id = MikanJson.ReadInt(MikanJson.Field(json, "scene_id"));
			this.camera_id = MikanJson.ReadInt(MikanJson.Field(json, "camera_id"));
			this.frame_rate = MikanJson.ReadFloat(MikanJson.Field(json, "frame_rate"));
		}

		public override bool TryGetField(string fieldName, out object value)
		{
			switch (fieldName)
			{
				case "recording_id": value = this.recording_id; return true;
				case "shot_index": value = this.shot_index; return true;
				case "scene_id": value = this.scene_id; return true;
				case "camera_id": value = this.camera_id; return true;
				case "frame_rate": value = this.frame_rate; return true;
			}
			return base.TryGetField(fieldName, out value);
		}

		public override bool TrySetField(string fieldName, object value)
		{
			switch (fieldName)
			{
				case "recording_id": return MikanJson.TryAssign(value, ref this.recording_id);
				case "shot_index": return MikanJson.TryAssign(value, ref this.shot_index);
				case "scene_id": return MikanJson.TryAssign(value, ref this.scene_id);
				case "camera_id": return MikanJson.TryAssign(value, ref this.camera_id);
				case "frame_rate": return MikanJson.TryAssign(value, ref this.frame_rate);
			}
			return base.TrySetField(fieldName, value);
		}
	};

	public class MikanRecordingShotStoppedEvent : MikanEvent
	{
		public string recording_id = "";
		public int shot_index;

		public MikanRecordingShotStoppedEvent()
		{
			eventTypeName = "MikanRecordingShotStoppedEvent";
		}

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

	public class MikanRecordingStartedEvent : MikanEvent
	{
		public string recording_id = "";

		public MikanRecordingStartedEvent()
		{
			eventTypeName = "MikanRecordingStartedEvent";
		}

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

	public class MikanRecordingStoppedEvent : MikanEvent
	{
		public string recording_id = "";

		public MikanRecordingStoppedEvent()
		{
			eventTypeName = "MikanRecordingStoppedEvent";
		}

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

}
