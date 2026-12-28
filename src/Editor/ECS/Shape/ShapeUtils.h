// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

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
// The picture a shape draws when it draws one texture source (ShapeComponent::getShapeTextureSource), null otherwise
IMkTexturePtr getShapeTextureSourcePicture(const ShapeComponentConstPtr& shape);

// The vertex layout of the mesh a renderable draws, null when it is not a static mesh with a material
IMkVertexDefinitionConstPtr getRenderableVertexDefinition(const IMkSceneRenderableConstPtr& renderable,
														  IMkMeshConstPtr& outMesh);
// The vertex attribute a mesh's own layout puts at the location, null with none there
const IMkVertexAttribute* findVertexAttributeAtLocation(const IMkVertexDefinitionConstPtr& vertexDefinition,
														int location);
// Whether an internal shader that declares only the attributes it reads can draw the mesh through its own vertex
// array: a vec3 position at location 0, and for a textured one a vec2 texture coordinate at location 1
bool hasPositionAtLocation0(const IMkVertexDefinitionConstPtr& vertexDefinition);
bool hasTexCoordAtLocation1(const IMkVertexDefinitionConstPtr& vertexDefinition);
} // namespace ShapeUtils
