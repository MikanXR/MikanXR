// This file is auto generated. DO NOT EDIT.

import { MikanEvent } from './../MikanAPITypes.js';
import type { SerializationField } from './SerializationTypes.js';

export class MikanRecordingShotStartedEvent extends MikanEvent {
  recording_id: string = '';
  shot_index: number = 0;
  scene_id: number = -1;
  camera_id: number = -1;
  frame_rate: number = 0;

  constructor() {
    super();
    this.eventTypeName = 'MikanRecordingShotStartedEvent';
  }

  static __serializationMetadata: SerializationField[] = [
    { name: 'recording_id', type: 'string' },
    { name: 'shot_index', type: 'int32' },
    { name: 'scene_id', type: 'int32' },
    { name: 'camera_id', type: 'int32' },
    { name: 'frame_rate', type: 'float' }
  ];
}

export class MikanRecordingShotStoppedEvent extends MikanEvent {
  recording_id: string = '';
  shot_index: number = 0;

  constructor() {
    super();
    this.eventTypeName = 'MikanRecordingShotStoppedEvent';
  }

  static __serializationMetadata: SerializationField[] = [
    { name: 'recording_id', type: 'string' },
    { name: 'shot_index', type: 'int32' }
  ];
}

export class MikanRecordingStartedEvent extends MikanEvent {
  recording_id: string = '';

  constructor() {
    super();
    this.eventTypeName = 'MikanRecordingStartedEvent';
  }

  static __serializationMetadata: SerializationField[] = [
    { name: 'recording_id', type: 'string' }
  ];
}

export class MikanRecordingStoppedEvent extends MikanEvent {
  recording_id: string = '';

  constructor() {
    super();
    this.eventTypeName = 'MikanRecordingStoppedEvent';
  }

  static __serializationMetadata: SerializationField[] = [
    { name: 'recording_id', type: 'string' }
  ];
}

