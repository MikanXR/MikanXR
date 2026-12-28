// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "ShapeUtils.h"
#include "BoxShapeSystem.h"
#include "BoxShapeComponent.h"
#include "ModelShapeSystem.h"
#include "ModelShapeComponent.h"
#include "ProjectManager.h"
#include "QuadShapeSystem.h"
#include "QuadShapeComponent.h"
#include "SurfaceShapeSystem.h"
#include "SurfaceShapeComponent.h"
#include "StaticMeshComponent.h"
#include "TextureSourceComponent.h"

#include "IMkMesh.h"
#include "IMkSceneRenderable.h"
#include "IMkShader.h"
#include "IMkStaticMeshInstance.h"
#include "IMkVertexDefinition.h"
#include "MikanCoreTypes.h"
#include "MkMaterial.h"
#include "MkMaterialInstance.h"

namespace ShapeUtils
{
ShapeComponentPtr getShapeById(ProjectManagerPtr projectManager, MikanShapeID shapeId)
{
	QuadShapeSystemPtr quadSystem= projectManager->getSystemOfType<QuadShapeSystem>();
	if (quadSystem)
	{
		QuadShapeComponentPtr ptr= quadSystem->getQuadShapeById(shapeId);
		if (ptr)
			return ptr;
	}

	BoxShapeSystemPtr boxSystem= projectManager->getSystemOfType<BoxShapeSystem>();
	if (boxSystem)
	{
		BoxShapeComponentPtr ptr= boxSystem->getBoxShapeById(shapeId);
		if (ptr)
			return ptr;
	}

	ModelShapeSystemPtr modelSystem= projectManager->getSystemOfType<ModelShapeSystem>();
	if (modelSystem)
	{
		ModelShapeComponentPtr ptr= modelSystem->getModelShapeById(shapeId);
		if (ptr)
			return ptr;
	}

	SurfaceShapeSystemPtr surfaceSystem= projectManager->getSystemOfType<SurfaceShapeSystem>();
	if (surfaceSystem)
	{
		SurfaceShapeComponentPtr ptr= surfaceSystem->getSurfaceShapeById(shapeId);
		if (ptr)
			return ptr;
	}

	return ShapeComponentPtr();
}

eShapeType getShapeType(ProjectManagerPtr projectManager, MikanShapeID shapeId)
{
	QuadShapeSystemPtr quadSystem= projectManager->getSystemOfType<QuadShapeSystem>();
	if (quadSystem && quadSystem->getQuadShapeById(shapeId))
		return eShapeType::quad;

	BoxShapeSystemPtr boxSystem= projectManager->getSystemOfType<BoxShapeSystem>();
	if (boxSystem && boxSystem->getBoxShapeById(shapeId))
		return eShapeType::box;

	ModelShapeSystemPtr modelSystem= projectManager->getSystemOfType<ModelShapeSystem>();
	if (modelSystem && modelSystem->getModelShapeById(shapeId))
		return eShapeType::model;

	SurfaceShapeSystemPtr surfaceSystem= projectManager->getSystemOfType<SurfaceShapeSystem>();
	if (surfaceSystem && surfaceSystem->getSurfaceShapeById(shapeId))
		return eShapeType::surface;

	return eShapeType::INVALID;
}

bool removeShape(ProjectManagerPtr projectManager, MikanShapeID shapeId)
{
	switch (getShapeType(projectManager, shapeId))
	{
	case eShapeType::quad:
	{
		auto system= projectManager->getSystemOfType<QuadShapeSystem>();
		return system ? system->removeObjectByPrimaryComponentId(shapeId) : false;
	}
	case eShapeType::box:
	{
		auto system= projectManager->getSystemOfType<BoxShapeSystem>();
		return system ? system->removeObjectByPrimaryComponentId(shapeId) : false;
	}
	case eShapeType::model:
	{
		auto system= projectManager->getSystemOfType<ModelShapeSystem>();
		return system ? system->removeObjectByPrimaryComponentId(shapeId) : false;
	}
	case eShapeType::surface:
	{
		auto system= projectManager->getSystemOfType<SurfaceShapeSystem>();
		return system ? system->removeObjectByPrimaryComponentId(shapeId) : false;
	}
	default:
		return false;
	}
}

void gatherShapeRenderables(const ShapeComponentConstPtr& shape,
							std::vector<IMkSceneRenderableConstPtr>& outRenderables)
{
	outRenderables.clear();

	if (auto quadShape= std::dynamic_pointer_cast<const QuadShapeComponent>(shape))
	{
		if (IMkSceneRenderableConstPtr renderable= quadShape->getGlSceneRenderableConst())
			outRenderables.push_back(renderable);
	}
	else if (auto boxShape= std::dynamic_pointer_cast<const BoxShapeComponent>(shape))
	{
		if (IMkSceneRenderableConstPtr renderable= boxShape->getGlSceneRenderableConst())
			outRenderables.push_back(renderable);
	}
	else if (auto modelShape= std::dynamic_pointer_cast<const ModelShapeComponent>(shape))
	{
		for (auto& meshComp : modelShape->getTriangulatedMeshes())
		{
			if (IMkSceneRenderableConstPtr renderable= meshComp->getGlSceneRenderableConst())
				outRenderables.push_back(renderable);
		}
	}
	else if (auto surfaceShape= std::dynamic_pointer_cast<const SurfaceShapeComponent>(shape))
	{
		// No mesh component while the surface's picture is absent, so nothing draws
		StaticMeshComponentPtr meshComp= surfaceShape->getSurfaceMeshComponent();
		IMkSceneRenderableConstPtr renderable= meshComp ? meshComp->getGlSceneRenderableConst() : nullptr;
		if (renderable)
			outRenderables.push_back(renderable);
	}
}

IMkTexturePtr getShapeTextureSourcePicture(const ShapeComponentConstPtr& shape)
{
	TextureSourceComponentPtr textureSource= shape ? shape->getShapeTextureSource() : TextureSourceComponentPtr();
	return textureSource
			   ? textureSource->getClientColorSourceTexture(INVALID_MIKAN_ID, eTextureSourceColorType::colorRGBA)
			   : IMkTexturePtr();
}

IMkVertexDefinitionConstPtr getRenderableVertexDefinition(const IMkSceneRenderableConstPtr& renderable,
														  IMkMeshConstPtr& outMesh)
{
	auto staticMeshInstance= std::dynamic_pointer_cast<const IMkStaticMeshInstance>(renderable);
	outMesh= staticMeshInstance ? staticMeshInstance->getMesh() : IMkMeshConstPtr();
	MkMaterialInstancePtr materialInstance= outMesh ? outMesh->getMaterialInstance() : MkMaterialInstancePtr();
	MkMaterialConstPtr material= materialInstance ? materialInstance->getMaterial() : MkMaterialConstPtr();
	return material ? material->getProgram()->getVertexDefinition() : IMkVertexDefinitionConstPtr();
}

const IMkVertexAttribute* findVertexAttributeAtLocation(const IMkVertexDefinitionConstPtr& vertexDefinition,
														int location)
{
	for (const IMkVertexAttributeConstPtr& attribute : vertexDefinition->getAttributes())
	{
		if (attribute->getLocation() == location)
			return attribute.get();
	}
	return nullptr;
}

bool hasPositionAtLocation0(const IMkVertexDefinitionConstPtr& vertexDefinition)
{
	const IMkVertexAttribute* position= findVertexAttributeAtLocation(vertexDefinition, 0);
	return position && position->getSemantic() == eVertexSemantic::position
		   && position->getDataType() == eVertexDataType::datatype_vec3;
}

bool hasTexCoordAtLocation1(const IMkVertexDefinitionConstPtr& vertexDefinition)
{
	const IMkVertexAttribute* texCoord= findVertexAttributeAtLocation(vertexDefinition, 1);
	return texCoord && texCoord->getSemantic() == eVertexSemantic::texCoord
		   && texCoord->getDataType() == eVertexDataType::datatype_vec2;
}
} // namespace ShapeUtils
