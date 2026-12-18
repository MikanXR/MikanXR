// This file is auto generated. DO NOT EDIT.

import { MikanVector2f } from './MikanMathTypes.js';
import { MikanSystemValues } from './MikanPropertyTypes.js';
import { MikanTransformComponentValues } from './MikanTransformTypes.js';
import type { SerializationField } from './SerializationTypes.js';

export class MikanShapeComponentValues extends MikanTransformComponentValues {
  shape_graph_path: string = '';
  casts_shadow: boolean = false;
  is_disabled: boolean = false;

  static __serializationMetadata: SerializationField[] = [
    { name: 'shape_graph_path', type: 'string' },
    { name: 'casts_shadow', type: 'boolean' },
    { name: 'is_disabled', type: 'boolean' }
  ];
}

export class MikanBoxShapeComponentValues extends MikanShapeComponentValues {
  static readonly k_componentClassName = 'BoxShapeComponent';
  static readonly k_ownerSystemName = 'BoxShapeSystem';
  box_x_size: number = 0;
  box_y_size: number = 0;
  box_z_size: number = 0;

  static __serializationMetadata: SerializationField[] = [
    { name: 'box_x_size', type: 'float' },
    { name: 'box_y_size', type: 'float' },
    { name: 'box_z_size', type: 'float' }
  ];
}

export class MikanBoxShapeSystemValues extends MikanSystemValues {
  static readonly k_systemName = 'BoxShapeSystem';

  static __serializationMetadata: SerializationField[] = [
  ];
}

export class MikanModelShapeComponentValues extends MikanShapeComponentValues {
  static readonly k_componentClassName = 'ModelShapeComponent';
  static readonly k_ownerSystemName = 'ModelShapeSystem';
  model_path: string = '';
  geometry_url: string = '';

  static __serializationMetadata: SerializationField[] = [
    { name: 'model_path', type: 'string' },
    { name: 'geometry_url', type: 'string' }
  ];
}

export class MikanModelShapeSystemValues extends MikanSystemValues {
  static readonly k_systemName = 'ModelShapeSystem';

  static __serializationMetadata: SerializationField[] = [
  ];
}

export class MikanQuadShapeComponentValues extends MikanShapeComponentValues {
  static readonly k_componentClassName = 'QuadShapeComponent';
  static readonly k_ownerSystemName = 'QuadShapeSystem';
  quad_width: number = 0;
  quad_height: number = 0;
  is_double_sided: boolean = false;

  static __serializationMetadata: SerializationField[] = [
    { name: 'quad_width', type: 'float' },
    { name: 'quad_height', type: 'float' },
    { name: 'is_double_sided', type: 'boolean' }
  ];
}

export class MikanQuadShapeSystemValues extends MikanSystemValues {
  static readonly k_systemName = 'QuadShapeSystem';

  static __serializationMetadata: SerializationField[] = [
  ];
}

export class MikanSurfaceShapeComponentValues extends MikanShapeComponentValues {
  static readonly k_componentClassName = 'SurfaceShapeComponent';
  static readonly k_ownerSystemName = 'SurfaceShapeSystem';
  crop_min: MikanVector2f = new MikanVector2f();
  crop_max: MikanVector2f = Object.assign(new MikanVector2f(), { x: 1, y: 1 });
  height: number = 1.60000002;
  hip_v: number = 0.5;
  knee_v: number = 0.75;
  alpha_cutoff: number = 0.5;
  texture_source_id: number = -1;

  static __serializationMetadata: SerializationField[] = [
    { name: 'crop_min', type: 'MikanVector2f' },
    { name: 'crop_max', type: 'MikanVector2f' },
    { name: 'height', type: 'float' },
    { name: 'hip_v', type: 'float' },
    { name: 'knee_v', type: 'float' },
    { name: 'alpha_cutoff', type: 'float' },
    { name: 'texture_source_id', type: 'int32' }
  ];
}

export class MikanSurfaceShapeSystemValues extends MikanSystemValues {
  static readonly k_systemName = 'SurfaceShapeSystem';

  static __serializationMetadata: SerializationField[] = [
  ];
}

