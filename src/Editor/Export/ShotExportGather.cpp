#include "ShotExportGather.h"
#include "ShotExport.h"
#include "CameraComponent.h"
#include "Capture.h"
#include "CaptureManifest.h"
#include "FileVideoSourceComponent.h"
#include "FileVideoSourceSystem.h"
#include "JsonlSessionLogWriter.h"
#include "LightEnvironmentComponent.h"
#include "LocText.h"
#include "Logger.h"
#include "MathTypeConversion.h"
#include "MikanObject.h"
#include "MikanRenderModelResource.h"
#include "ModelStencilComponent.h"
#include "ModelStencilSystem.h"
#include "PathUtils.h"
#include "SceneComponent.h"
#include "StageComponent.h"
#include "VideoSourceComponent.h"

namespace
{
void gatherModelStencils(const SceneComponent& scene, std::vector<ShotExportMesh>& outMeshes)
{
	ModelStencilSystemPtr stencilSystem= scene.getObjectSystemOfType<ModelStencilSystem>();
	if (!stencilSystem)
		return;

	for (const auto& stencilPair : stencilSystem->getComponentMap())
	{
		ModelStencilComponentPtr stencil= stencilPair.second.lock();
		if (!stencil)
			continue;

		ModelStencilDefinitionPtr definition= stencil->getModelStencilDefinition();
		if (definition->getIsDisabled() || findOwnerSceneId(stencil->getOwnerObject()) != scene.getSceneId())
			continue;

		MikanRenderModelResourcePtr modelResource= stencil->getRenderModelResource();
		if (!modelResource)
			continue;

		// The same bytes the geometry route serves to clients
		std::shared_ptr<const std::vector<uint8_t>> glbBytes= modelResource->getOrBuildGlbPayload();
		if (!glbBytes)
		{
			MIKAN_LOG_WARNING("gatherShotExportRequest")
				<< "Left the stencil " << definition->getComponentName() << " out: its model has no geometry to export";
			continue;
		}

		ShotExportMesh mesh;
		mesh.name= definition->getComponentName();
		mesh.glbBytes= *glbBytes;
		mesh.worldTransform= stencil->getWorldTransform();
		mesh.bClientHoldout= definition->getClientHoldout();
		outMeshes.push_back(std::move(mesh));
	}
}

void gatherLighting(const SceneComponent& scene, ShotExportLighting& outLighting)
{
	LightEnvironmentComponentPtr probe= scene.getLightEnvironment();
	LightEnvironmentDefinitionPtr definition= probe ? probe->getLightEnvironmentDefinition() : nullptr;
	if (!definition || !definition->hasCapturedLighting())
		return;

	StageComponentConstPtr ownerStage= probe->getOwnerStageComponent();

	outLighting.bHasLighting= true;
	outLighting.environment= probe->getScaledLightingEnvironment();
	outLighting.directionality= definition->getDirectionality();
	outLighting.keyLightDirection= MikanVector3f_to_glm_vec3(definition->getKeyLightDirection());
	outLighting.stageToWorld= ownerStage ? ownerStage->getWorldTransform() : glm::mat4(1.f);
}
} // namespace

bool gatherShotExportRequest(const SceneComponent& scene, ShotExportRequest& outRequest, std::string& outRefusal)
{
	const std::filesystem::path projectDir= PathUtils::getProjectDirectory();
	if (projectDir.empty())
	{
		outRefusal= locText("shotExport.noProjectLoaded");
		return false;
	}

	CameraComponentPtr camera= scene.getCameraComponent();
	if (!camera)
	{
		outRefusal= locText("shotExport.noCamera");
		return false;
	}

	FileVideoSourceComponentPtr source=
		std::dynamic_pointer_cast<FileVideoSourceComponent>(camera->getVideoSourceComponent());
	const Capture* capture= source ? &source->getCapture() : nullptr;
	if (capture == nullptr || !capture->isOpen() || capture->getKind() != eCaptureKind::trackcamera)
	{
		outRefusal= locText("shotExport.notTrackCamera");
		return false;
	}

	// A stage space capture reports itself aligned with an identity offset
	if (!capture->isStageSpace() && !source->hasPoseOffset())
	{
		outRefusal= locText("shotExport.notAligned");
		return false;
	}

	// A track placed from an offset that is about to move would land off the
	// table its take measured
	if (source->isAlignmentSettling())
	{
		outRefusal= locText("shotExport.alignmentSettling");
		return false;
	}

	StageComponentConstPtr stage= camera->getOwnerStageComponent();
	if (!stage)
	{
		outRefusal= locText("shotExport.noStage");
		return false;
	}

	outRequest= ShotExportRequest();
	outRequest.capturePath= capture->getPath();
	outRequest.takeToWorld= FileVideoSourceSystem::computeTakeToWorldTransform(*stage, *source);
	gatherModelStencils(scene, outRequest.meshes);
	gatherLighting(scene, outRequest.lighting);
	outRequest.outputDirectory= ShotExporter::makeOutputDirectory(
		projectDir, outRequest.capturePath, JsonlSessionLogWriter::makeLocalTimestampString("%Y%m%d_%H%M%S"));
	outRequest.producer= CaptureManifest::makeEditorProducer();

	return true;
}
