// This file is auto generated. DO NO EDIT.
using Newtonsoft.Json.Linq;
using System;
using System.Collections.Generic;

namespace MikanXR
{
	public class MikanSceneChangedEvent : MikanEvent
	{
		public int scene_id = -1;
		public string scene_name = "";
		public int camera_id = -1;

		public MikanSceneChangedEvent()
		{
			eventTypeName = "MikanSceneChangedEvent";
		}

		public override void WriteFields(JObject json)
		{
			base.WriteFields(json);
			json.Add("scene_id", MikanJson.WriteInt(this.scene_id));
			json.Add("scene_name", MikanJson.WriteString(this.scene_name));
			json.Add("camera_id", MikanJson.WriteInt(this.camera_id));
		}

		public override void ReadFields(JObject json)
		{
			base.ReadFields(json);
			this.scene_id = MikanJson.ReadInt(MikanJson.Field(json, "scene_id"));
			this.scene_name = MikanJson.ReadString(MikanJson.Field(json, "scene_name"));
			this.camera_id = MikanJson.ReadInt(MikanJson.Field(json, "camera_id"));
		}

		public override bool TryGetField(string fieldName, out object value)
		{
			switch (fieldName)
			{
				case "scene_id": value = this.scene_id; return true;
				case "scene_name": value = this.scene_name; return true;
				case "camera_id": value = this.camera_id; return true;
			}
			return base.TryGetField(fieldName, out value);
		}

		public override bool TrySetField(string fieldName, object value)
		{
			switch (fieldName)
			{
				case "scene_id": return MikanJson.TryAssign(value, ref this.scene_id);
				case "scene_name": return MikanJson.TryAssign(value, ref this.scene_name);
				case "camera_id": return MikanJson.TryAssign(value, ref this.camera_id);
			}
			return base.TrySetField(fieldName, value);
		}
	};

}
