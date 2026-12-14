// This file is auto generated. DO NOT EDIT.

import { MikanEvent } from './../MikanAPITypes.js';
import type { SerializationField } from './SerializationTypes.js';

export class MikanSceneChangedEvent extends MikanEvent {
  scene_id: number = -1;
  scene_name: string = '';
  camera_id: number = -1;

  constructor() {
    super();
    this.eventTypeName = 'MikanSceneChangedEvent';
  }

  static __serializationMetadata: SerializationField[] = [
    { name: 'scene_id', type: 'int32' },
    { name: 'scene_name', type: 'string' },
    { name: 'camera_id', type: 'int32' }
  ];
}

