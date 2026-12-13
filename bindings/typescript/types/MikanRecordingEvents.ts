// This file is auto generated. DO NOT EDIT.

import { MikanEvent } from './../MikanAPITypes.js';
import type { SerializationField } from './SerializationTypes.js';

export class MikanRecordingStartedEvent extends MikanEvent {
  recording_id: string = '';
  camera_id: number = -1;
  frame_rate: number = 0;

  constructor() {
    super();
    this.eventTypeName = 'MikanRecordingStartedEvent';
  }

  static __serializationMetadata: SerializationField[] = [
    { name: 'recording_id', type: 'string' },
    { name: 'camera_id', type: 'int32' },
    { name: 'frame_rate', type: 'float' }
  ];
}

export class MikanRecordingStoppedEvent extends MikanEvent {
  recording_id: string = '';
  camera_id: number = -1;

  constructor() {
    super();
    this.eventTypeName = 'MikanRecordingStoppedEvent';
  }

  static __serializationMetadata: SerializationField[] = [
    { name: 'recording_id', type: 'string' },
    { name: 'camera_id', type: 'int32' }
  ];
}

