// This file is auto generated. DO NOT EDIT.

import { MikanRequest } from './../MikanAPITypes.js';
import { MikanMatrix4f } from './MikanMathTypes.js';
import type { SerializationField } from './SerializationTypes.js';

export class CloseAvatarDataBuffer extends MikanRequest {

  constructor() {
    super();
    this.requestTypeName = 'CloseAvatarDataBuffer';
  }

  static readonly responseTypeName: string = 'MikanResponse';

  static __serializationMetadata: SerializationField[] = [
  ];
}

export class OpenAvatarDataBuffer extends MikanRequest {
  recording_id: string = '';
  shot_index: number = 0;

  constructor() {
    super();
    this.requestTypeName = 'OpenAvatarDataBuffer';
  }

  static readonly responseTypeName: string = 'MikanResponse';

  static __serializationMetadata: SerializationField[] = [
    { name: 'recording_id', type: 'string' },
    { name: 'shot_index', type: 'int32' }
  ];
}

export class RegisterAvatar extends MikanRequest {
  avatar_id: number = 0;
  name: string = '';
  model_sha256: string = '';
  joint_names: string[] = [];
  joint_parents: number[] = [];
  rest_pose: number[] = [];
  morph_target_names: string[] = [];

  constructor() {
    super();
    this.requestTypeName = 'RegisterAvatar';
  }

  static readonly responseTypeName: string = 'MikanResponse';

  static __serializationMetadata: SerializationField[] = [
    { name: 'avatar_id', type: 'int32' },
    { name: 'name', type: 'string' },
    { name: 'model_sha256', type: 'string' },
    { name: 'joint_names', type: 'string', isArray: true },
    { name: 'joint_parents', type: 'int32', isArray: true },
    { name: 'rest_pose', type: 'float', isArray: true },
    { name: 'morph_target_names', type: 'string', isArray: true }
  ];
}

export class UnregisterAvatar extends MikanRequest {
  avatar_id: number = 0;

  constructor() {
    super();
    this.requestTypeName = 'UnregisterAvatar';
  }

  static readonly responseTypeName: string = 'MikanResponse';

  static __serializationMetadata: SerializationField[] = [
    { name: 'avatar_id', type: 'int32' }
  ];
}

export class UploadAvatarDataBuffer extends MikanRequest {
  recording_id: string = '';

  constructor() {
    super();
    this.requestTypeName = 'UploadAvatarDataBuffer';
  }

  static readonly responseTypeName: string = 'MikanResponse';

  static __serializationMetadata: SerializationField[] = [
    { name: 'recording_id', type: 'string' }
  ];
}

export class UploadAvatarModel extends MikanRequest {
  recording_id: string = '';
  model_sha256: string = '';
  model_path: string = '';
  model_data: any = null;
  model_data_size: bigint = 0n;

  constructor() {
    super();
    this.requestTypeName = 'UploadAvatarModel';
  }

  static readonly responseTypeName: string = 'MikanResponse';

  static __serializationMetadata: SerializationField[] = [
    { name: 'recording_id', type: 'string' },
    { name: 'model_sha256', type: 'string' },
    { name: 'model_path', type: 'string' },
    { name: 'model_data', type: 'any' },
    { name: 'model_data_size', type: 'int64' }
  ];
}

export class WriteAvatarPose extends MikanRequest {
  avatar_id: number = 0;
  client_frame_index: bigint = -1n;
  root_transform: MikanMatrix4f = new MikanMatrix4f();
  joint_poses: number[] = [];
  morph_weights: number[] = [];

  constructor() {
    super();
    this.requestTypeName = 'WriteAvatarPose';
  }

  static readonly responseTypeName: string = 'MikanResponse';

  static __serializationMetadata: SerializationField[] = [
    { name: 'avatar_id', type: 'int32' },
    { name: 'client_frame_index', type: 'int64' },
    { name: 'root_transform', type: 'MikanMatrix4f' },
    { name: 'joint_poses', type: 'float', isArray: true },
    { name: 'morph_weights', type: 'float', isArray: true }
  ];
}

