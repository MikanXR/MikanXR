#pragma once

#include "ComponentFwd.h"
#include "MikanRendererFwd.h"
#include "MikanTypeFwd.h"
#include "ObjectSystemFwd.h"
#include "ProjectConfigConstants.h"

#include <vector>

namespace ShapeUtils
{
ShapeComponentPtr getShapeById(ProjectManagerPtr projectManager, MikanShapeID shapeId);
eShapeType getShapeType(ProjectManagerPtr projectManager, MikanShapeID shapeId);
bool removeShape(ProjectManagerPtr projectManager, MikanShapeID shapeId);
// The scene renderables of a shape's own meshes, each carrying its model matrix: a quad's or a box's one, a model's
// meshes, and a surface's mesh while it has one. Empty for a shape with nothing to draw.
void gatherShapeRenderables(const ShapeComponentConstPtr& shape,
							std::vector<IMkSceneRenderableConstPtr>& outRenderables);
} // namespace ShapeUtils
