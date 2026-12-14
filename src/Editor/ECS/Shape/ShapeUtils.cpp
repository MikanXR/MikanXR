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
} // namespace ShapeUtils
