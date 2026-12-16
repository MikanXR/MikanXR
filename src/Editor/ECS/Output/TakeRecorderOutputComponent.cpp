#include "TakeRecorderOutputComponent.h"
#include "BoxShapeComponent.h"
#include "BoxShapeSystem.h"
#include "BoxStencilComponent.h"
#include "BoxStencilSystem.h"
#include "CameraComponent.h"
#include "CaptureManifest.h"
#include "CompositorComponent.h"
#include "CompositorObjectSystem.h"
#include "FunctionInterface.h"
#include "IMkTexture.h"
#include "LightEnvironmentComponent.h"
#include "Logger.h"
#include "MathTypeConversion.h"
#include "MikanObject.h"
#include "MikanObjectSystem.h"
#include "MikanOutputTypes.h"
#include "MikanRenderModelResource.h"
#include "MikanVariantTypes.h"
#include "MikanVideoSourceTypes.h"
#include "ModelShapeComponent.h"
#include "ModelShapeSystem.h"
#include "ModelStencilComponent.h"
#include "ModelStencilSystem.h"
#include "OutputFrameReadback.h"
#include "PathUtils.h"
#include "ProjectManager.h"
#include "PropertyInterface.h"
#include "QuadShapeComponent.h"
#include "QuadShapeSystem.h"
#include "QuadStencilComponent.h"
#include "QuadStencilSystem.h"
#include "RGBPixelGridComponent.h"
#include "RGBPixelGridSystem.h"
#include "RGBSpotLightComponent.h"
#include "RGBSpotLightSystem.h"
#include "SceneComponent.h"
#include "StageComponent.h"
#include "SurfaceShapeComponent.h"
#include "SurfaceShapeSystem.h"
#include "TakeNaming.h"
#include "TakeRecorderOutputSystem.h"
#include "TextureSourceComponent.h"
#include "TransformComponent.h"
#include "VideoSourceComponent.h"

#include "Graphs/CompositorNodeGraph.h"
#include "Graphs/ShapeNodeGraph.h"

#include "lua.hpp"
#include "LuaBridge/LuaBridge.h"

#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <random>
#include <sstream>
#include <system_error>
#include <utility>

namespace
{
constexpr float k_defaultFps= 30.f;

std::string makeRecordingId()
{
	std::random_device device;
	std::ostringstream stream;
	stream << std::hex;
	for (int i= 0; i < 4; ++i)
	{
		stream.width(8);
		stream.fill('0');
		stream << device();
	}
	return stream.str();
}

int64_t getSteadyClockUs()
{
	return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch())
		.count();
}

// One row per source: {"device_id": "", "kind": "input", "label": "mic"}
configuru::Config writeAudioSourcesToJSON(const std::vector<TakeAudioSource>& sources)
{
	configuru::Config rows= configuru::Config::array();
	for (const TakeAudioSource& source : sources)
	{
		configuru::Config row= configuru::Config::object();
		row["device_id"]= source.deviceId;
		row["kind"]= std::string(audioStemKindToString(source.kind));
		row["label"]= source.label;
		rows.push_back(row);
	}
	return rows;
}

// A row without a known kind is skipped, and a missing label becomes the sanitizer's default
std::vector<TakeAudioSource> readAudioSourcesFromJSON(const configuru::Config& rows)
{
	std::vector<TakeAudioSource> sources;
	if (!rows.is_array())
		return sources;

	auto readString= [](const configuru::Config& row, const char* key) -> std::string
	{ return row.has_key(key) && row[key].is_string() ? row[key].as_string() : std::string(); };

	for (const configuru::Config& row : rows.as_array())
	{
		if (!row.is_object())
			continue;

		TakeAudioSource source;
		source.kind= parseAudioStemKind(readString(row, "kind"));
		if (source.kind == eAudioStemKind::INVALID)
			continue;

		source.deviceId= readString(row, "device_id");
		source.label= readString(row, "label");
		sources.push_back(source);
	}
	return sources;
}

// The cull mode's project name, none for a value out of range
std::string getStencilCullModeName(eStencilCullMode cullMode)
{
	const int modeIndex= static_cast<int>(cullMode);
	return modeIndex >= 0 && modeIndex < static_cast<int>(eStencilCullMode::COUNT) ? k_stencilCullModeStrings[modeIndex]
																				   : k_stencilCullModeStrings[0];
}

// The enabled model stencils the scene owns, each with the bytes the geometry route serves for its model, and the
// components in the same order
void gatherSceneMeshes(const SceneComponent& scene, std::vector<ShotMesh>& outMeshes,
					   std::vector<TransformComponentWeakPtr>& outMeshComponents)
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

		std::shared_ptr<const std::vector<uint8_t>> glbBytes= modelResource->getOrBuildGlbPayload();
		if (!glbBytes)
		{
			MIKAN_LOG_WARNING("TakeRecorderOutputComponent") << "Left the stencil " << definition->getComponentName()
															 << " out of the shot: its model has no geometry";
			continue;
		}

		ShotMesh mesh;
		mesh.name= definition->getComponentName();
		mesh.glbBytes= glbBytes;
		mesh.worldTransform= stencil->getWorldTransform();
		mesh.bClientHoldout= definition->getClientHoldout();
		mesh.cullMode= getStencilCullModeName(definition->getCullMode());
		outMeshes.push_back(std::move(mesh));
		outMeshComponents.push_back(stencil);
	}
}

// The enabled quad and box stencils the scene owns, quads first, each as it stands now, and the components in the same
// order
void gatherSceneStencils(const SceneComponent& scene, std::vector<ShotStencil>& outStencils,
						 std::vector<TransformComponentWeakPtr>& outStencilComponents)
{
	if (QuadStencilSystemPtr quadSystem= scene.getObjectSystemOfType<QuadStencilSystem>())
	{
		for (const auto& stencilPair : quadSystem->getComponentMap())
		{
			QuadStencilComponentPtr stencil= stencilPair.second.lock();
			if (!stencil)
				continue;

			QuadStencilDefinitionPtr definition= stencil->getQuadStencilDefinition();
			if (definition->getIsDisabled() || findOwnerSceneId(stencil->getOwnerObject()) != scene.getSceneId())
				continue;

			ShotStencil shotStencil;
			shotStencil.name= definition->getComponentName();
			shotStencil.kind= eShotStencilKind::quad;
			shotStencil.width= definition->getQuadWidth();
			shotStencil.height= definition->getQuadHeight();
			shotStencil.bDoubleSided= definition->getIsDoubleSided();
			shotStencil.cullMode= getStencilCullModeName(definition->getCullMode());
			// The stencil draws its unit quad scaled by the size, which the manifest carries apart
			shotStencil.worldTransform= stencil->getWorldTransform();
			outStencils.push_back(shotStencil);
			outStencilComponents.push_back(stencil);
		}
	}

	if (BoxStencilSystemPtr boxSystem= scene.getObjectSystemOfType<BoxStencilSystem>())
	{
		for (const auto& stencilPair : boxSystem->getComponentMap())
		{
			BoxStencilComponentPtr stencil= stencilPair.second.lock();
			if (!stencil)
				continue;

			BoxStencilDefinitionPtr definition= stencil->getBoxStencilDefinition();
			if (definition->getIsDisabled() || findOwnerSceneId(stencil->getOwnerObject()) != scene.getSceneId())
				continue;

			ShotStencil shotStencil;
			shotStencil.name= definition->getComponentName();
			shotStencil.kind= eShotStencilKind::box;
			shotStencil.boxSize=
				glm::vec3(definition->getBoxXSize(), definition->getBoxYSize(), definition->getBoxZSize());
			shotStencil.cullMode= getStencilCullModeName(definition->getCullMode());
			shotStencil.worldTransform= stencil->getWorldTransform();
			outStencils.push_back(shotStencil);
			outStencilComponents.push_back(stencil);
		}
	}
}

// The scene's quad, box, model and surface shapes the compositor's graph pulls, in that order, and the texture sources
// those shapes draw, the surfaces' first. A quad, box or model draws what its saved graph binds when that is one draw
// node sampling one texture source, and a model carries its model's GLB. A surface draws what the surface's own rule
// finds over its saved graph, and carries its mesh as it stands. The shapes' components land in outShapeComponents in
// the shapes' order.
void gatherSceneShapes(const SceneComponent& scene, const std::set<int>& pulledShapeIds,
					   std::vector<ShotShape>& outShapes, std::vector<TransformComponentWeakPtr>& outShapeComponents,
					   std::vector<TakeShotTextureSource>& outTextureSources,
					   std::vector<TextureSourceComponentWeakPtr>& outTextureSourceComponents)
{
	// Per shape this adds to outShapes, the index of the texture source it draws, or -1
	const size_t firstShapeIndex= outShapes.size();
	std::vector<int> shapeSourceIndices;
	auto isPulled= [&scene, &pulledShapeIds](const ShapeComponent& shape)
	{
		return pulledShapeIds.count(shape.getComponentId()) > 0
			   && findOwnerSceneId(shape.getOwnerObject()) == scene.getSceneId();
	};
	auto warnWithoutTexture= [](const std::string& shapeName, const std::string& reason)
	{
		MIKAN_LOG_WARNING("TakeRecorderOutputComponent")
			<< "The shape " << shapeName << " is in the shot without its texture: " << reason;
	};

	// Surfaces register their texture sources first, so a source a quad draws too has a surface's size rules and alpha
	// whichever order the shapes are listed in
	std::vector<ShotShape> surfaceShapes;
	std::vector<TransformComponentWeakPtr> surfaceComponents;
	std::vector<int> surfaceSourceIndices;
	if (SurfaceShapeSystemPtr surfaceSystem= scene.getObjectSystemOfType<SurfaceShapeSystem>())
	{
		for (const auto& shapePair : surfaceSystem->getComponentMap())
		{
			SurfaceShapeComponentPtr surface= shapePair.second.lock();
			if (!surface || !isPulled(*surface))
				continue;

			SurfaceShapeDefinitionPtr definition= surface->getSurfaceShapeDefinition();
			ShotShape shape;
			shape.name= definition->getComponentName();
			shape.kind= eShotShapeKind::surface;
			// The surface draws without culling
			shape.bDoubleSided= true;
			shape.bCastsShadow= definition->getCastsShadow();
			shape.alphaCutoff= definition->getAlphaCutoff();
			// The size is in the mesh's vertices
			shape.worldTransform= surface->getWorldTransform();

			// The mesh as it is drawn now, or while its picture is away the one its last picture size builds
			SurfaceProfileMeshData meshData;
			if (surface->getExportMeshData(meshData))
			{
				auto glbBytes= std::make_shared<std::vector<uint8_t>>();
				if (ShotExport::makeSurfaceMeshGlb(shape.name, meshData.positions, meshData.normals, meshData.uvs,
												   meshData.indices, *glbBytes))
				{
					shape.glbBytes= glbBytes;
				}
				else
				{
					MIKAN_LOG_WARNING("TakeRecorderOutputComponent")
						<< "The surface " << shape.name << " is in the shot without its mesh: it could not be encoded";
				}
			}
			else
			{
				MIKAN_LOG_WARNING("TakeRecorderOutputComponent")
					<< "The surface " << shape.name << " is in the shot without its mesh: it has never shown a picture";
			}

			int sourceIndex= -1;
			std::string reason;
			SurfaceTextureBinding binding;
			eSurfaceShapeStatus status= eSurfaceShapeStatus::noShapeGraph;
			if (surface->findTextureBinding(surface->getSavedShapeNodeGraph(), binding, status))
			{
				sourceIndex= TakeRecorderOutputComponent::addShotTextureSource(
					binding.textureSource, surface.get(), outTextureSources, outTextureSourceComponents);
				if (sourceIndex >= 0)
				{
					shape.materialName= binding.materialName;
					shape.samplerName= binding.samplerName;
				}
				else
				{
					reason= "its texture source " + binding.textureSource->getDefinition()->getComponentName()
							+ " has no known size";
				}
			}
			else if (status == eSurfaceShapeStatus::noShapeGraph)
			{
				reason= "it has no shape graph";
			}
			else if (status == eSurfaceShapeStatus::noTextureSourcePicked)
			{
				reason= "it has no texture source picked";
			}
			else
			{
				reason= "its graph does not draw one texture source";
			}

			if (!reason.empty())
				warnWithoutTexture(shape.name, reason);
			surfaceShapes.push_back(shape);
			surfaceComponents.push_back(surface);
			surfaceSourceIndices.push_back(sourceIndex);
		}
	}

	// A quad, box or model draws what its saved graph binds when that is one draw node sampling one texture source.
	// Adds the shape and the index of the texture source it draws, or -1.
	auto addGraphBoundShape= [&](const ShapeComponent& shapeComponent, ShotShape& shape)
	{
		int sourceIndex= -1;
		ShapeDrawBinding binding;
		std::string reason;
		ShapeNodeGraphPtr shapeGraph= shapeComponent.getSavedShapeNodeGraph();
		if (!shapeGraph)
		{
			reason= "it has no shape graph";
		}
		else
		{
			std::vector<ShapeDrawBinding> bindings;
			shapeGraph->gatherDrawBindings(bindings);
			ShapeNodeGraph::findSingleTextureSourceBinding(bindings, binding, reason);
		}

		if (reason.empty())
		{
			TextureSourceComponentPtr textureSource= binding.textures.front().textureSource;
			sourceIndex= TakeRecorderOutputComponent::addShotTextureSource(textureSource, nullptr, outTextureSources,
																		   outTextureSourceComponents);
			if (sourceIndex >= 0)
			{
				shape.materialName= binding.materialName;
				shape.samplerName= binding.textures.front().uniformName;
			}
			else
			{
				reason=
					"its texture source " + textureSource->getDefinition()->getComponentName() + " has no known size";
			}
		}

		if (!reason.empty())
			warnWithoutTexture(shape.name, reason);
		outShapes.push_back(shape);
		shapeSourceIndices.push_back(sourceIndex);
	};

	if (QuadShapeSystemPtr quadSystem= scene.getObjectSystemOfType<QuadShapeSystem>())
	{
		for (const auto& shapePair : quadSystem->getComponentMap())
		{
			QuadShapeComponentPtr quad= shapePair.second.lock();
			if (!quad || !isPulled(*quad))
				continue;

			QuadShapeDefinitionPtr definition= quad->getQuadShapeDefinition();
			if (definition->getQuadWidth() <= 0.f || definition->getQuadHeight() <= 0.f)
			{
				MIKAN_LOG_WARNING("TakeRecorderOutputComponent")
					<< "Left the shape " << definition->getComponentName()
					<< " out of the shot: its width or height is not positive";
				continue;
			}

			ShotShape shape;
			shape.name= definition->getComponentName();
			shape.kind= eShotShapeKind::quad;
			shape.width= definition->getQuadWidth();
			shape.height= definition->getQuadHeight();
			shape.bDoubleSided= definition->getIsDoubleSided();
			shape.bCastsShadow= definition->getCastsShadow();
			// The renderable scales by the size, which the manifest carries apart
			shape.worldTransform= quad->getWorldTransform();
			addGraphBoundShape(*quad, shape);
			outShapeComponents.push_back(quad);
		}
	}

	if (BoxShapeSystemPtr boxSystem= scene.getObjectSystemOfType<BoxShapeSystem>())
	{
		for (const auto& shapePair : boxSystem->getComponentMap())
		{
			BoxShapeComponentPtr box= shapePair.second.lock();
			if (!box || !isPulled(*box))
				continue;

			BoxShapeDefinitionPtr definition= box->getBoxShapeDefinition();
			const glm::vec3 boxSize(definition->getBoxXSize(), definition->getBoxYSize(), definition->getBoxZSize());
			if (boxSize.x <= 0.f || boxSize.y <= 0.f || boxSize.z <= 0.f)
			{
				MIKAN_LOG_WARNING("TakeRecorderOutputComponent")
					<< "Left the shape " << definition->getComponentName()
					<< " out of the shot: a size of its box is not positive";
				continue;
			}

			ShotShape shape;
			shape.name= definition->getComponentName();
			shape.kind= eShotShapeKind::box;
			shape.boxSize= boxSize;
			shape.bCastsShadow= definition->getCastsShadow();
			// The renderable scales by the size, which the manifest carries apart
			shape.worldTransform= box->getWorldTransform();
			addGraphBoundShape(*box, shape);
			outShapeComponents.push_back(box);
		}
	}

	if (ModelShapeSystemPtr modelSystem= scene.getObjectSystemOfType<ModelShapeSystem>())
	{
		for (const auto& shapePair : modelSystem->getComponentMap())
		{
			ModelShapeComponentPtr model= shapePair.second.lock();
			if (!model || !isPulled(*model))
				continue;

			ModelShapeDefinitionPtr definition= model->getModelShapeDefinition();
			MikanRenderModelResourcePtr modelResource= model->getRenderModelResource();
			std::shared_ptr<const std::vector<uint8_t>> glbBytes=
				modelResource ? modelResource->getOrBuildGlbPayload() : nullptr;
			if (!glbBytes)
			{
				MIKAN_LOG_WARNING("TakeRecorderOutputComponent")
					<< "Left the shape " << definition->getComponentName()
					<< " out of the shot: " << (modelResource ? "its model has no geometry" : "it has no model loaded");
				continue;
			}

			ShotShape shape;
			shape.name= definition->getComponentName();
			shape.kind= eShotShapeKind::model;
			shape.bCastsShadow= definition->getCastsShadow();
			shape.glbBytes= glbBytes;
			shape.worldTransform= model->getWorldTransform();
			addGraphBoundShape(*model, shape);
			outShapeComponents.push_back(model);
		}
	}

	outShapes.insert(outShapes.end(), surfaceShapes.begin(), surfaceShapes.end());
	outShapeComponents.insert(outShapeComponents.end(), surfaceComponents.begin(), surfaceComponents.end());
	shapeSourceIndices.insert(shapeSourceIndices.end(), surfaceSourceIndices.begin(), surfaceSourceIndices.end());

	// Texture source names are not unique, so each movie's manifest name is made unique and each shape names its own
	std::vector<std::string> sourceNames;
	for (const TakeShotTextureSource& textureSource : outTextureSources)
	{
		sourceNames.push_back(textureSource.name);
	}
	const std::vector<std::string> uniqueNames= ShotExport::makeUniqueNames(sourceNames);
	for (size_t sourceIndex= 0; sourceIndex < outTextureSources.size(); ++sourceIndex)
	{
		outTextureSources[sourceIndex].name= uniqueNames[sourceIndex];
	}
	for (size_t shapeIndex= 0; shapeIndex < shapeSourceIndices.size(); ++shapeIndex)
	{
		if (shapeSourceIndices[shapeIndex] >= 0)
			outShapes[firstShapeIndex + shapeIndex].textureName= uniqueNames[shapeSourceIndices[shapeIndex]];
	}
}

// The enabled spot lights and pixel grids of the scene's stage, each with its place, shape and emitter spec as they
// stand now, and the components in the same order. Names are made unique across both lists, since they share a file.
void gatherStageLights(const SceneComponent& scene, std::vector<ShotLight>& outLights,
					   std::vector<RGBSpotLightComponentWeakPtr>& outLightComponents,
					   std::vector<ShotPixelGrid>& outGrids,
					   std::vector<RGBPixelGridComponentWeakPtr>& outGridComponents)
{
	std::vector<RGBSpotLightComponentPtr> stageLights;
	if (RGBSpotLightSystemPtr lightSystem= scene.getObjectSystemOfType<RGBSpotLightSystem>())
	{
		lightSystem->getEnabledStageLights(scene.getParentStageId(), stageLights);
	}

	std::vector<RGBPixelGridComponentPtr> stageGrids;
	if (RGBPixelGridSystemPtr gridSystem= scene.getObjectSystemOfType<RGBPixelGridSystem>())
	{
		gridSystem->getEnabledStageGrids(scene.getParentStageId(), stageGrids);
	}

	const size_t firstLightIndex= outLights.size();
	for (const RGBSpotLightComponentPtr& light : stageLights)
	{
		RGBSpotLightDefinitionPtr definition= light->getRGBSpotLightDefinition();

		ShotLight shotLight;
		shotLight.name= definition->getComponentName();
		shotLight.worldTransform= light->getWorldTransform();
		shotLight.coneAngleDegrees= definition->getConeAngleDegrees();
		shotLight.coneRangeMeters= definition->getConeRangeMeters();
		shotLight.maxWattage= definition->getMaxWattage();
		shotLight.lumensPerWatt= definition->getLumensPerWatt();
		outLights.push_back(shotLight);
		outLightComponents.push_back(light);
	}

	const size_t firstGridIndex= outGrids.size();
	for (const RGBPixelGridComponentPtr& grid : stageGrids)
	{
		RGBPixelGridDefinitionPtr definition= grid->getRGBPixelGridDefinition();
		const MikanVector3f& pixelSizeMM= definition->getPixelSizeMM();
		const MikanVector2f& pixelSeparationMM= definition->getPixelSeparationMM();

		ShotPixelGrid shotGrid;
		shotGrid.name= definition->getComponentName();
		shotGrid.worldTransform= grid->getWorldTransform();
		shotGrid.columns= definition->getColumns();
		shotGrid.rows= definition->getRows();
		shotGrid.pixelSizeMM= glm::vec3(pixelSizeMM.x, pixelSizeMM.y, pixelSizeMM.z);
		shotGrid.pixelSeparationMM= glm::vec2(pixelSeparationMM.x, pixelSeparationMM.y);
		shotGrid.maxWattage= definition->getMaxWattage();
		shotGrid.lumensPerWatt= definition->getLumensPerWatt();
		shotGrid.wireIndices= TakeRecorderOutputComponent::makePixelGridWireIndices(*definition);
		outGrids.push_back(shotGrid);
		outGridComponents.push_back(grid);
	}

	std::vector<std::string> names;
	for (size_t lightIndex= firstLightIndex; lightIndex < outLights.size(); ++lightIndex)
	{
		names.push_back(outLights[lightIndex].name);
	}
	for (size_t gridIndex= firstGridIndex; gridIndex < outGrids.size(); ++gridIndex)
	{
		names.push_back(outGrids[gridIndex].name);
	}
	const std::vector<std::string> uniqueNames= ShotExport::makeUniqueNames(names);
	const size_t lightCount= outLights.size() - firstLightIndex;
	for (size_t nameIndex= 0; nameIndex < uniqueNames.size(); ++nameIndex)
	{
		if (nameIndex < lightCount)
			outLights[firstLightIndex + nameIndex].name= uniqueNames[nameIndex];
		else
			outGrids[firstGridIndex + nameIndex - lightCount].name= uniqueNames[nameIndex];
	}
}

void gatherSceneLighting(const SceneComponent& scene, ShotLighting& outLighting)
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

// -- TakeRecorderOutputDefinition -----
TakeRecorderOutputDefinition::TakeRecorderOutputDefinition()
	: OutputDefinition()
{
}

TakeRecorderOutputDefinition::TakeRecorderOutputDefinition(MikanOutputID outputId)
	: OutputDefinition(outputId)
{
}

const std::string TakeRecorderOutputDefinition::k_audioSourcesPropertyId= "audio_sources";
const std::string TakeRecorderOutputDefinition::k_outputFolderPropertyId= "output_folder";

configuru::Config TakeRecorderOutputDefinition::writeToJSON()
{
	configuru::Config pt= OutputDefinition::writeToJSON();

	pt[k_audioSourcesPropertyId]= writeAudioSourcesToJSON(m_audioSources);
	pt[k_outputFolderPropertyId]= m_outputFolder;

	return pt;
}

void TakeRecorderOutputDefinition::readFromJSON(const configuru::Config& pt)
{
	OutputDefinition::readFromJSON(pt);

	m_audioSources.clear();
	if (pt.has_key(k_audioSourcesPropertyId))
	{
		m_audioSources= normalizeTakeAudioSources(readAudioSourcesFromJSON(pt[k_audioSourcesPropertyId]));
	}

	m_outputFolder= pt.get_or<std::string>(k_outputFolderPropertyId, std::string());
}

void TakeRecorderOutputDefinition::setAudioSources(const std::vector<TakeAudioSource>& sources)
{
	const std::vector<TakeAudioSource> normalized= normalizeTakeAudioSources(sources);
	if (m_audioSources != normalized)
	{
		m_audioSources= normalized;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_audioSourcesPropertyId));
	}
}

std::string TakeRecorderOutputDefinition::audioSourcesToJsonString() const
{
	configuru::FormatOptions options= configuru::make_json_options();
	options.indentation= "";

	return configuru::dump_string(writeAudioSourcesToJSON(m_audioSources), options);
}

bool TakeRecorderOutputDefinition::audioSourcesFromJsonString(const std::string& jsonText)
{
	try
	{
		const configuru::Config rows=
			configuru::parse_string(jsonText.c_str(), configuru::JSON, "TakeRecorderOutputDefinition");
		if (!rows.is_array())
			return false;

		setAudioSources(readAudioSourcesFromJSON(rows));
		return true;
	}
	catch (const std::exception&)
	{
		return false;
	}
}

void TakeRecorderOutputDefinition::setOutputFolder(const std::string& folder)
{
	const std::string stored= folder.empty() ? std::string() : PathUtils::makeStoredProjectPath(folder);
	if (m_outputFolder != stored)
	{
		m_outputFolder= stored;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_outputFolderPropertyId));
	}
}

// -- TakeRecorderOutputComponent -----
const std::string TakeRecorderOutputComponent::k_takeRecorderStatusPropertyId= "take_recorder_status";
const std::string TakeRecorderOutputComponent::k_lastRecordingPathPropertyId= "last_recording_path";
const std::string TakeRecorderOutputComponent::k_mutedAudioSourcesPropertyId= "muted_audio_sources";
const std::string TakeRecorderOutputComponent::k_audioLevelsPropertyId= "audio_levels";
const std::string TakeRecorderOutputComponent::k_startRecordingFunctionId= "start_recording";
const std::string TakeRecorderOutputComponent::k_stopRecordingFunctionId= "stop_recording";

TakeRecorderOutputComponent::TakeRecorderOutputComponent(MikanObjectWeakPtr owner)
	: OutputComponent(owner)
{
	// The encoders and the shot writers finish on threads of their own, polled per frame
	m_bWantsUpdate= true;
}

// A component that was never disposed still leaves the system's delegates
TakeRecorderOutputComponent::~TakeRecorderOutputComponent() { unbindFromOwnerSystem(); }

void TakeRecorderOutputComponent::update(float deltaSeconds)
{
	OutputComponent::update(deltaSeconds);

	// Runs whatever the recorder's state, so the threads of abandoned opens are reaped when nothing records
	updateAudioOpening();
	updateShots();

	// Runs whether or not the output is enabled, so the meters work on a disabled output too
	const bool bMetersWanted=
		m_lastAudioMeterRequestUs != 0 && getSteadyClockUs() - m_lastAudioMeterRequestUs < k_audioMeterRequestHoldUs;
	m_audioMeters.update(deltaSeconds, getTakeRecorderOutputDefinition()->getAudioSources(), m_audioStems,
						 bMetersWanted);
}

// Finishes synchronously, since a disposed component gets no further update to poll from, and the shots taken so
// far are written rather than discarded
void TakeRecorderOutputComponent::dispose()
{
	// The meters stop first, while the stems they read and whatever their stream opener refers to are still here
	m_audioMeters.shutdown();

	if (m_state == eTakeRecorderState::armed)
	{
		discardArming();
	}
	else if (m_state == eTakeRecorderState::recording)
	{
		requestStop();
	}

	for (const TakeShotWriterPtr& shot : m_shots)
	{
		const bool bWasSettled= shot->isSettled();
		if (shot->getState() == eTakeShotState::encoding)
		{
			shot->startWriting(m_audioStems.takeSegmentResult(shot->audioSegmentKey));
		}
		shot->finishNow();
		if (!bWasSettled)
		{
			onShotSettled(*shot);
		}
	}
	tryCompleteRecording();
	// Waits for the threads of the opens, abandoned or not, so none outlives the component
	m_audioStems.shutdown();
	m_shots.clear();
	m_recordingShots.clear();

	unbindFromOwnerSystem();
	m_readback.reset();
	m_sourceReadbacks.clear();
	m_shotLights.clear();
	m_shotPixelGrids.clear();
	m_shotItems.clear();
	m_shotItemComponents.clear();
	m_shotCamera.reset();

	OutputComponent::dispose();
}

bool TakeRecorderOutputComponent::startRecording()
{
	if (m_state != eTakeRecorderState::idle || !getOutputDefinition()->getIsEnabled())
		return false;

	m_lastError= eTakeRecorderError::none;
	m_outputFolder= resolveOutputFolder();
	if (m_outputFolder.empty())
	{
		m_lastError= eTakeRecorderError::noProject;
		return false;
	}

	std::error_code ec;
	std::filesystem::create_directories(m_outputFolder, ec);
	if (ec || !std::filesystem::is_directory(m_outputFolder, ec))
	{
		MIKAN_LOG_ERROR("TakeRecorderOutputComponent::startRecording")
			<< "Could not create the output folder " << m_outputFolder.string() << ": " << ec.message();
		m_lastError= eTakeRecorderError::outputFolderFailed;
		return false;
	}

	// The stems start opening with the arming, each on a thread of its own, and the recording waits for every open
	// to settle and then for their first audio, so the samples before the first frame are held when it arrives. A
	// muted source opens no recorder, and with every source muted the recording begins on the next frame.
	std::vector<TakeAudioSource> sources;
	for (const TakeAudioSource& source : getTakeRecorderOutputDefinition()->getAudioSources())
	{
		if (!isAudioSourceMuted(source.label))
		{
			sources.push_back(source);
		}
	}
	m_armedTimeUs= getSteadyClockUs();
	if (!sources.empty())
	{
		m_audioStems.open(sources);
		m_bAudioSettled= false;
	}
	else
	{
		m_bAudioSettled= true;
		m_audioSettledTimeUs= m_armedTimeUs;
	}

	m_state= eTakeRecorderState::armed;
	return true;
}

bool TakeRecorderOutputComponent::stopRecording()
{
	if (m_state == eTakeRecorderState::armed)
	{
		discardArming();
		return true;
	}

	if (m_state == eTakeRecorderState::recording)
	{
		requestStop();
		return true;
	}

	return false;
}

bool TakeRecorderOutputComponent::canEditRecordingSettings() const
{
	return m_state != eTakeRecorderState::armed && m_state != eTakeRecorderState::recording;
}

bool TakeRecorderOutputComponent::setAudioSources(const std::vector<TakeAudioSource>& sources)
{
	if (!canEditRecordingSettings())
		return false;

	getTakeRecorderOutputDefinition()->setAudioSources(sources);
	pruneAudioSourceMutes();
	return true;
}

bool TakeRecorderOutputComponent::setAudioSourcesWithMutes(const std::vector<TakeAudioSource>& sources,
														   const std::vector<bool>& mutedRows)
{
	if (!canEditRecordingSettings())
		return false;

	getTakeRecorderOutputDefinition()->setAudioSources(sources);

	// The stored list keeps the rows' order and count, so a row's flag goes with the label its row was given
	const std::vector<TakeAudioSource>& storedSources= getTakeRecorderOutputDefinition()->getAudioSources();
	m_mutedAudioLabels.clear();
	for (size_t rowIndex= 0; rowIndex < storedSources.size() && rowIndex < mutedRows.size(); ++rowIndex)
	{
		if (mutedRows[rowIndex])
		{
			m_mutedAudioLabels.insert(storedSources[rowIndex].label);
		}
	}
	return true;
}

bool TakeRecorderOutputComponent::isAudioSourceMuted(const std::string& label) const
{
	return m_mutedAudioLabels.count(label) > 0;
}

bool TakeRecorderOutputComponent::setAudioSourceMuted(const std::string& label, bool bMuted)
{
	if (!canEditRecordingSettings())
		return false;

	const std::vector<TakeAudioSource>& sources= getTakeRecorderOutputDefinition()->getAudioSources();
	if (std::none_of(sources.begin(), sources.end(),
					 [&label](const TakeAudioSource& source) { return source.label == label; }))
		return false;

	if (bMuted)
	{
		m_mutedAudioLabels.insert(label);
	}
	else
	{
		m_mutedAudioLabels.erase(label);
	}
	return true;
}

std::vector<std::string> TakeRecorderOutputComponent::getMutedAudioLabels() const
{
	std::vector<std::string> labels;
	for (const TakeAudioSource& source : getTakeRecorderOutputDefinition()->getAudioSources())
	{
		if (isAudioSourceMuted(source.label))
		{
			labels.push_back(source.label);
		}
	}
	return labels;
}

void TakeRecorderOutputComponent::pruneAudioSourceMutes()
{
	std::set<std::string> keptLabels;
	for (const TakeAudioSource& source : getTakeRecorderOutputDefinition()->getAudioSources())
	{
		if (isAudioSourceMuted(source.label))
		{
			keptLabels.insert(source.label);
		}
	}
	m_mutedAudioLabels.swap(keptLabels);
}

void TakeRecorderOutputComponent::requestAudioMeters() const { m_lastAudioMeterRequestUs= getSteadyClockUs(); }

bool TakeRecorderOutputComponent::getAudioLevel(const std::string& label, TakeAudioLevel& outLevel) const
{
	return m_audioMeters.getLevel(label, outLevel);
}

bool TakeRecorderOutputComponent::setOutputFolder(const std::string& folder)
{
	if (!canEditRecordingSettings())
		return false;

	getTakeRecorderOutputDefinition()->setOutputFolder(folder);
	return true;
}

std::filesystem::path TakeRecorderOutputComponent::resolveOutputFolder() const
{
	const std::filesystem::path folder= std::filesystem::path(getTakeRecorderOutputDefinition()->getOutputFolder());
	if (folder.is_absolute())
		return folder.lexically_normal();

	const std::filesystem::path projectDir= PathUtils::getProjectDirectory();
	if (projectDir.empty())
		return std::filesystem::path();

	return (projectDir / (folder.empty() ? std::filesystem::path(k_defaultOutputFolderName) : folder))
		.lexically_normal();
}

void TakeRecorderOutputComponent::setAudioStreamOpener(TakeAudioStems::StreamOpener opener)
{
	m_audioMeters.setStreamOpener(opener);
	m_audioStems.setStreamOpener(std::move(opener));
}

void TakeRecorderOutputComponent::setAudioMeterDefaultDeviceReader(TakeAudioMeters::DefaultDeviceReader reader)
{
	m_audioMeters.setDefaultDeviceReader(std::move(reader));
}

void TakeRecorderOutputComponent::setAudioMeterRetryIntervalUs(int64_t retryIntervalUs)
{
	m_audioMeters.setRetryIntervalUs(retryIntervalUs);
}

// -- Output interface ----
void TakeRecorderOutputComponent::writeFrame(const OutputFrame& frame)
{
	if (m_state == eTakeRecorderState::armed)
	{
		// A frame that arrived before the stems hear their devices is not recorded, as one composited before the
		// arming is not. An open may have finished since the last update.
		updateAudioOpening();
		if (!isAudioReadyToBegin(frame))
			return;

		// A recording whose first shot cannot begin is refused before it leaves anything
		TakeShotSetup setup;
		ShotSetupComponents components;
		eTakeRecorderError error= eTakeRecorderError::none;
		if (!resolveShotSetup(frame, setup, components, error))
		{
			m_lastError= error;
			discardArming();
			return;
		}

		if (!beginRecording())
		{
			discardArming();
			return;
		}

		if (!beginShot(std::move(setup), components))
		{
			requestStop();
			return;
		}
	}
	else if (m_state == eTakeRecorderState::recording)
	{
		// A frame through another compositor ends the shot and begins the next
		TakeShotWriter* currentShot= m_currentShot.get();
		if (currentShot == nullptr || frame.compositorId != currentShot->getCompositorId())
		{
			drainReadback();
			endShot();

			TakeShotSetup setup;
			ShotSetupComponents components;
			eTakeRecorderError error= eTakeRecorderError::none;
			if (!resolveShotSetup(frame, setup, components, error))
			{
				m_lastError= error;
				requestStop();
				return;
			}

			if (!beginShot(std::move(setup), components))
			{
				requestStop();
				return;
			}
		}
	}
	else
	{
		return;
	}

	recordFrame(frame);
}

void TakeRecorderOutputComponent::updateAudioOpening()
{
	m_audioStems.update();
	if (m_state != eTakeRecorderState::armed || m_bAudioSettled || m_audioStems.isOpening())
		return;

	m_bAudioSettled= true;
	m_audioSettledTimeUs= getSteadyClockUs();

	auto joinLabels= [](const std::vector<std::string>& labels)
	{
		std::string joined;
		for (const std::string& label : labels)
		{
			joined+= (joined.empty() ? "" : ", ") + label;
		}
		return joined.empty() ? std::string("none") : joined;
	};
	MIKAN_LOG_INFO("TakeRecorderOutputComponent::updateAudioOpening")
		<< "The take's audio sources settled " << (m_audioSettledTimeUs - m_armedTimeUs) / 1000
		<< " ms after the arming: open " << joinLabels(m_audioStems.getOpenLabels()) << ", failed "
		<< joinLabels(m_audioStems.getFailedLabels());
}

// A source can take seconds to open, and a device delivers its first sample some tens of milliseconds after it
// opens, and a frame's arrival time is when it was queued, before the compositor held it for the clients' renders. A
// take that began with the first frame after the arming would open every stem with the silence between that frame's
// arrival and the device's first sample.
bool TakeRecorderOutputComponent::isAudioReadyToBegin(const OutputFrame& frame)
{
	if (!m_bAudioSettled)
		return false;

	int64_t latestFirstSampleUs= 0;
	const bool bAllHaveAudio= m_audioStems.getLatestFirstSampleTime(latestFirstSampleUs);
	if (bAllHaveAudio && frame.arrivalTimeUs >= latestFirstSampleUs)
		return true;

	if (getSteadyClockUs() - m_audioSettledTimeUs < k_audioStartTimeoutUs)
		return false;

	const std::vector<std::string> awaitingLabels= m_audioStems.getLabelsAwaitingAudio();
	std::ostringstream reason;
	if (awaitingLabels.empty())
	{
		reason << "with frames that arrived before the audio began, so the stems start with silence";
	}
	else
	{
		reason << "with no audio yet from";
		for (const std::string& label : awaitingLabels)
		{
			reason << " " << label;
		}
		reason << ", whose stem starts with silence";
	}
	MIKAN_LOG_WARNING("TakeRecorderOutputComponent::isAudioReadyToBegin") << "Beginning the take " << reason.str();
	return true;
}

void TakeRecorderOutputComponent::closeOutput()
{
	if (m_state == eTakeRecorderState::armed)
	{
		discardArming();
	}
	else if (m_state == eTakeRecorderState::recording)
	{
		requestStop();
	}

	m_readback.reset();
	m_sourceReadbacks.clear();
	m_shotLights.clear();
	m_shotPixelGrids.clear();
	m_shotItems.clear();
	m_shotItemComponents.clear();
	m_shotCamera.reset();
	m_pendingFrame= PendingFrame();
}

bool TakeRecorderOutputComponent::beginRecording()
{
	// Two recordings begun in the same second get folders of their own
	const std::string takeName= TakeNaming::makeTakeNameNow();
	std::filesystem::path recordingFolder= m_outputFolder / takeName;
	std::error_code ec;
	for (int suffix= 2; std::filesystem::exists(recordingFolder, ec); ++suffix)
	{
		recordingFolder= m_outputFolder / (takeName + "_" + std::to_string(suffix));
	}

	m_recording= std::make_unique<ActiveRecording>();
	m_recording->context.recordingId= makeRecordingId();
	m_recording->context.recordingFolder= recordingFolder;
	m_recording->context.producer= CaptureManifest::makeEditorProducer();
	m_recording->context.createdUtc= CaptureManifest::makeUtcTimestampNow();

	const std::filesystem::path sharedFolder= m_recording->context.getSharedFolder();
	std::filesystem::create_directories(sharedFolder, ec);
	if (ec)
	{
		MIKAN_LOG_ERROR("TakeRecorderOutputComponent::beginRecording")
			<< "Could not create " << sharedFolder.string() << ": " << ec.message();
		std::filesystem::remove_all(recordingFolder, ec);
		m_recording.reset();
		m_lastError= eTakeRecorderError::outputFolderFailed;
		return false;
	}

	m_recordingId= m_recording->context.recordingId;
	m_nextShotIndex= 0;
	m_recordingShots.clear();
	m_lastRecordingPath= PathUtils::makeStoredProjectPath(recordingFolder);
	m_state= eTakeRecorderState::recording;

	bindToOwnerSystem();
	if (TakeRecorderOutputSystemPtr ownerSystem= findOwnerSystem())
	{
		ownerSystem->notifyRecordingStarted(m_recordingId, sharedFolder);
	}

	return true;
}

bool TakeRecorderOutputComponent::beginShot(TakeShotSetup&& setup, const ShotSetupComponents& components)
{
	const std::vector<TextureSourceComponentWeakPtr>& textureSources= components.textureSources;
	std::unique_ptr<OutputFrameReadback> readback;
	std::vector<ShotSourceReadback> sourceReadbacks;
	if (!m_framePixelReader)
	{
		// The compositor's video texture holds image row 0 at v=1, so the flipped quad lands image row 0 in the
		// framebuffer's bottom row, which reads back first
		readback= std::make_unique<OutputFrameReadback>(getGraphicsContext(), "Take Recorder Frame Buffer",
														"Take Recorder Readback Scope", true);
		if (!readback->ensureFrameBuffer(setup.width, setup.height))
		{
			m_lastError= eTakeRecorderError::writerOpenFailed;
			return false;
		}

		// A quad shows texture row 0 at its top, where v=0, so the unflipped quad lands row 0 in the framebuffer's
		// bottom row, which reads back first and becomes the movie's top row
		for (size_t index= 0; index < setup.textureSources.size(); ++index)
		{
			const TakeShotTextureSource& textureSource= setup.textureSources[index];
			ShotSourceReadback sourceReadback;
			sourceReadback.source=
				index < textureSources.size() ? textureSources[index] : TextureSourceComponentWeakPtr();
			sourceReadback.readback= std::make_unique<OutputFrameReadback>(
				getGraphicsContext(), "Take Recorder Source Frame Buffer", "Take Recorder Source Readback Scope", false,
				textureSource.bColorAlpha);
			if (!sourceReadback.readback->ensureFrameBuffer(textureSource.width, textureSource.height))
			{
				// Its movie is black rather than the shot refused
				MIKAN_LOG_WARNING("TakeRecorderOutputComponent::beginShot")
					<< "Could not create the readback of the texture source " << textureSource.name
					<< ", so its movie is black";
				sourceReadback.readback.reset();
			}
			sourceReadbacks.push_back(std::move(sourceReadback));
		}
	}

	const MikanSceneID sceneId= setup.sceneId;
	const MikanCameraID cameraId= setup.cameraId;
	const float frameRate= static_cast<float>(setup.fps);
	std::vector<TakeShotItem> items= setup.getItems();
	const ShotLens lens= setup.lens;
	TakeShotWriterPtr shot= std::make_shared<TakeShotWriter>(m_recording->context, m_nextShotIndex, std::move(setup));
	std::string beginError;
	if (!shot->begin(beginError))
	{
		MIKAN_LOG_ERROR("TakeRecorderOutputComponent::beginShot") << beginError;
		m_lastError= eTakeRecorderError::writerOpenFailed;
		return false;
	}

	m_readback= std::move(readback);
	m_sourceReadbacks= std::move(sourceReadbacks);
	m_shotLights= components.lights;
	m_shotPixelGrids= components.pixelGrids;
	m_shotItems= std::move(items);
	m_shotItemComponents= components.getItemComponents();
	m_shotCamera= components.camera;
	m_shotFocusDistance= lens.focusDistance;
	m_shotApertureDiameterMM= lens.apertureDiameterMM;
	m_pendingFrame= PendingFrame();
	m_currentShot= shot;
	m_shots.push_back(shot);
	m_recordingShots.push_back(shot);
	++m_nextShotIndex;

	if (TakeRecorderOutputSystemPtr ownerSystem= findOwnerSystem())
	{
		TakeRecordingShotInfo shotInfo;
		shotInfo.recordingId= m_recordingId;
		shotInfo.shotIndex= shot->getShotIndex();
		shotInfo.sceneId= sceneId;
		shotInfo.cameraId= cameraId;
		shotInfo.frameRate= frameRate;
		shotInfo.shotFolder= shot->getShotFolder();
		ownerSystem->notifyShotStarted(shotInfo);
	}

	return true;
}

std::vector<TransformComponentWeakPtr> TakeRecorderOutputComponent::ShotSetupComponents::getItemComponents() const
{
	std::vector<TransformComponentWeakPtr> components;
	components.reserve(meshes.size() + stencils.size() + shapes.size() + lights.size() + pixelGrids.size());
	components.insert(components.end(), meshes.begin(), meshes.end());
	components.insert(components.end(), stencils.begin(), stencils.end());
	components.insert(components.end(), shapes.begin(), shapes.end());
	components.insert(components.end(), lights.begin(), lights.end());
	components.insert(components.end(), pixelGrids.begin(), pixelGrids.end());
	return components;
}

bool TakeRecorderOutputComponent::resolveShotSetup(const OutputFrame& frame, TakeShotSetup& outSetup,
												   ShotSetupComponents& outComponents,
												   eTakeRecorderError& outError) const
{
	outComponents= ShotSetupComponents();
	if (m_shotSetupResolver)
		return m_shotSetupResolver(frame, outSetup, outError);

	ProjectManagerPtr projectManager= findProjectManager();
	CompositorObjectSystemPtr compositorSystem=
		projectManager ? projectManager->getSystemOfType<CompositorObjectSystem>() : nullptr;
	CompositorComponentPtr compositor=
		compositorSystem ? compositorSystem->getCompositorById(frame.compositorId) : nullptr;
	CameraComponentPtr camera= compositor ? compositor->getCameraComponent() : nullptr;
	if (!camera)
	{
		outError= eTakeRecorderError::noCamera;
		return false;
	}

	VideoSourceComponentPtr videoSource= camera->getVideoSourceComponent();
	MikanVideoSourceIntrinsics intrinsics;
	if (!videoSource || !videoSource->areCameraIntrinsicsValid() || !videoSource->getCameraIntrinsics(intrinsics))
	{
		outError= eTakeRecorderError::uncalibrated;
		return false;
	}
	if (intrinsics.intrinsics_type != MikanIntrinsicsType::MONO_CAMERA_INTRINSICS)
	{
		outError= eTakeRecorderError::stereo;
		return false;
	}

	const int width= frame.videoTexture ? static_cast<int>(frame.videoTexture->getTextureWidth()) : 0;
	const int height= frame.videoTexture ? static_cast<int>(frame.videoTexture->getTextureHeight()) : 0;
	if (width <= 0 || height <= 0)
	{
		outError= eTakeRecorderError::noFrames;
		return false;
	}
	if (!frame.bHasAperturePose)
	{
		outError= eTakeRecorderError::noPose;
		return false;
	}

	outSetup= TakeShotSetup();
	outSetup.compositorId= frame.compositorId;
	outSetup.cameraId= camera->getCameraId();
	outSetup.width= width;
	outSetup.height= height;
	outSetup.fps= frame.frameRate > 1.f ? frame.frameRate : k_defaultFps;

	// The frames are undistorted, so the track carries the undistorted matrix (column-major: fx x0, fy y1, cx z0,
	// cy z1), scaled to the frames' own size
	const MikanMonoIntrinsics& monoIntrinsics= intrinsics.getMonoIntrinsics();
	const MikanMatrix3d& matrix= monoIntrinsics.undistorted_camera_matrix;
	const double scaleX= monoIntrinsics.pixel_width > 0.0 ? width / monoIntrinsics.pixel_width : 1.0;
	const double scaleY= monoIntrinsics.pixel_height > 0.0 ? height / monoIntrinsics.pixel_height : 1.0;
	outSetup.fx= matrix.x0 * scaleX;
	outSetup.fy= matrix.y1 * scaleY;
	outSetup.cx= matrix.z0 * scaleX;
	outSetup.cy= matrix.z1 * scaleY;

	// The poses are stage space, carried into the world through the stage as it stands at the shot's start
	outSetup.stageToWorld= camera->getStageToWorldTransform();
	outSetup.lens.focusDistance= camera->getCameraDefinition()->getFocusDistance();
	outSetup.lens.apertureDiameterMM= camera->getCameraDefinition()->getApertureDiameterMM();
	outComponents.camera= camera;

	SceneComponentPtr scene= compositor->getOwnerSceneComponent();
	if (scene)
	{
		outSetup.sceneId= scene->getSceneId();
		outSetup.sceneName= scene->getDefinition()->getComponentName();
		gatherSceneMeshes(*scene, outSetup.meshes, outComponents.meshes);
		gatherSceneStencils(*scene, outSetup.stencils, outComponents.stencils);
		gatherSceneLighting(*scene, outSetup.lighting);
		gatherStageLights(*scene, outSetup.lights, outComponents.lights, outSetup.pixelGrids, outComponents.pixelGrids);

		// Only the shapes the composite draws are in the shot
		if (CompositorNodeGraphPtr compositorGraph= compositor->getActiveCompositorNodeGraph())
		{
			CompositorGraphReferences graphReferences;
			compositorGraph->gatherReferencedSceneObjects(graphReferences);
			gatherSceneShapes(*scene, graphReferences.shapeIds, outSetup.shapes, outComponents.shapes,
							  outSetup.textureSources, outComponents.textureSources);
		}
	}
	else
	{
		outSetup.sceneId= compositor->getCompositorDefinition()->getOwnerSceneId();
	}

	return true;
}

void TakeRecorderOutputComponent::recordFrame(const OutputFrame& frame)
{
	if (!m_currentShot)
		return;

	PendingFrame thisFrame;
	thisFrame.bValid= true;
	thisFrame.frameIndex= frame.frameIndex;
	thisFrame.arrivalTimeUs= frame.arrivalTimeUs;
	thisFrame.bHasPose= frame.bHasAperturePose;
	thisFrame.cameraToStage= frame.aperturePose_StageSpace;
	thisFrame.clientFrames= frame.clientFrames;
	// The lights as they stand while this frame composites. Kept with the frame's metadata, they reach the encoder
	// with this frame's pixels a frame later.
	thisFrame.lightBytes= sampleLightBytes(frame);
	thisFrame.itemTransforms= sampleItemTransforms(frame);
	sampleLens(frame, thisFrame.focusDistance, thisFrame.apertureDiameterMM);

	if (m_framePixelReader)
	{
		cv::Mat bgr;
		if (m_framePixelReader(frame, bgr))
		{
			pushShotFrame(bgr, readSourcePixelsNow(frame), thisFrame);
		}
		return;
	}

	if (!frame.videoTexture || !m_readback || !m_readback->isValid())
		return;

	// A size change mid-shot is scaled into the movie's fixed size
	if (!m_readback->blitTexture(frame.videoTexture))
		return;

	// Each source's readback steps with the plate's, so the pictures it hands back are of the same frame
	std::vector<cv::Mat> sourcePictures= cycleSourceReadbacks(true);

	// The pixels handed back are the previous frame's, so they pair with the metadata kept from that frame
	if (m_readback->copyPreviousPixels() && m_pendingFrame.bValid)
	{
		const cv::Mat rgba(m_readback->getHeight(), m_readback->getWidth(), CV_8UC4,
						   const_cast<uint8_t*>(m_readback->getPixels()));
		cv::Mat bgr;
		cv::cvtColor(rgba, bgr, cv::COLOR_RGBA2BGR);
		pushShotFrame(bgr, std::move(sourcePictures), m_pendingFrame);
	}

	m_pendingFrame= std::move(thisFrame);
}

std::vector<cv::Mat> TakeRecorderOutputComponent::readSourcePixelsNow(const OutputFrame& frame) const
{
	std::vector<cv::Mat> pictures;
	if (!m_currentShot)
		return pictures;

	const std::vector<TakeShotTextureSource>& textureSources= m_currentShot->getTextureSources();
	for (size_t index= 0; index < textureSources.size(); ++index)
	{
		const TakeShotTextureSource& textureSource= textureSources[index];
		const cv::Size pictureSize(textureSource.width, textureSource.height);
		const int pictureType= textureSource.bColorAlpha ? CV_8UC4 : CV_8UC3;
		cv::Mat picture;
		cv::Mat bgr;
		if (pictureSize.width <= 0 || pictureSize.height <= 0)
		{
			// The encoder leaves out a movie with no size, so it takes no picture
		}
		else
		{
			if (!m_sourcePixelReader || !m_sourcePixelReader(index, textureSource.name, frame, picture)
				|| picture.empty() || picture.type() != pictureType)
			{
				picture= cv::Mat::zeros(pictureSize, pictureType);
			}
			else if (picture.size() != pictureSize)
			{
				cv::Mat scaled;
				cv::resize(picture, scaled, pictureSize);
				picture= scaled;
			}

			if (textureSource.bColorAlpha)
				ShotExport::packColorAlphaPicture(picture, bgr);
			else
				bgr= picture;
		}
		pictures.push_back(bgr);
	}
	return pictures;
}

std::vector<uint8_t> TakeRecorderOutputComponent::sampleLightBytes(const OutputFrame& frame) const
{
	std::vector<uint8_t> bytes;
	if (!m_currentShot)
		return bytes;

	const std::vector<ShotLight>& lights= m_currentShot->getLights();
	bytes.assign(lights.size() * 3, 0);
	for (size_t index= 0; index < lights.size(); ++index)
	{
		std::array<uint8_t, 3> rgb= {0, 0, 0};
		if (m_lightByteReader)
		{
			if (!m_lightByteReader(index, lights[index].name, frame, rgb))
			{
				rgb= {0, 0, 0};
			}
		}
		else if (RGBSpotLightComponentPtr light= index < m_shotLights.size() ? m_shotLights[index].lock() : nullptr)
		{
			rgb= light->getColorBytes();
		}

		bytes[index * 3]= rgb[0];
		bytes[index * 3 + 1]= rgb[1];
		bytes[index * 3 + 2]= rgb[2];
	}

	// Each grid's pixels follow, carried from the fixture's wire order into grid order here, so the bytes the shot
	// keeps are the rows of the grid's image
	std::vector<uint8_t> wireBytes;
	const std::vector<ShotPixelGrid>& grids= m_currentShot->getPixelGrids();
	for (size_t index= 0; index < grids.size(); ++index)
	{
		const ShotPixelGrid& grid= grids[index];
		const size_t firstByte= bytes.size();
		bytes.resize(firstByte + static_cast<size_t>(grid.getPixelCount()) * 3, 0);

		wireBytes.clear();
		if (m_pixelGridByteReader)
		{
			if (!m_pixelGridByteReader(index, grid.name, frame, wireBytes))
			{
				wireBytes.clear();
			}
		}
		else if (RGBPixelGridComponentPtr gridComponent=
					 index < m_shotPixelGrids.size() ? m_shotPixelGrids[index].lock() : nullptr)
		{
			wireBytes= gridComponent->getPixelData();
		}

		for (size_t pixel= 0; pixel < grid.wireIndices.size(); ++pixel)
		{
			const size_t wireByte= static_cast<size_t>(grid.wireIndices[pixel]) * 3;
			if (grid.wireIndices[pixel] < 0 || wireByte + 3 > wireBytes.size())
				continue;

			bytes[firstByte + pixel * 3]= wireBytes[wireByte];
			bytes[firstByte + pixel * 3 + 1]= wireBytes[wireByte + 1];
			bytes[firstByte + pixel * 3 + 2]= wireBytes[wireByte + 2];
		}
	}
	return bytes;
}

std::vector<glm::mat4> TakeRecorderOutputComponent::sampleItemTransforms(const OutputFrame& frame)
{
	std::vector<glm::mat4> transforms;
	transforms.reserve(m_shotItems.size());
	for (size_t index= 0; index < m_shotItems.size(); ++index)
	{
		TakeShotItem& item= m_shotItems[index];
		if (m_itemTransformReader)
		{
			glm::mat4 worldTransform= item.worldTransform;
			if (m_itemTransformReader(index, item.name, frame, worldTransform))
			{
				item.worldTransform= worldTransform;
			}
		}
		else if (TransformComponentPtr component=
					 index < m_shotItemComponents.size() ? m_shotItemComponents[index].lock() : nullptr)
		{
			item.worldTransform= component->getWorldTransform();
		}

		transforms.push_back(item.worldTransform);
	}
	return transforms;
}

void TakeRecorderOutputComponent::sampleLens(const OutputFrame& frame, float& outFocusDistance,
											 float& outApertureDiameterMM)
{
	if (m_lensReader)
	{
		float focusDistance= m_shotFocusDistance;
		float apertureDiameterMM= m_shotApertureDiameterMM;
		if (m_lensReader(frame, focusDistance, apertureDiameterMM))
		{
			m_shotFocusDistance= focusDistance;
			m_shotApertureDiameterMM= apertureDiameterMM;
		}
	}
	else if (CameraComponentPtr camera= m_shotCamera.lock())
	{
		m_shotFocusDistance= camera->getCameraDefinition()->getFocusDistance();
		m_shotApertureDiameterMM= camera->getCameraDefinition()->getApertureDiameterMM();
	}

	outFocusDistance= m_shotFocusDistance;
	outApertureDiameterMM= m_shotApertureDiameterMM;
}

std::vector<int> TakeRecorderOutputComponent::makePixelGridWireIndices(const RGBPixelGridDefinition& definition)
{
	// Row 0 is the top row and column 0 the left column, the order getPixelLocalCenter lays the panel out in
	std::vector<int> wireIndices;
	wireIndices.reserve(static_cast<size_t>(std::max(0, definition.getPixelCount())));
	for (int row= 0; row < definition.getRows(); ++row)
	{
		for (int column= 0; column < definition.getColumns(); ++column)
		{
			wireIndices.push_back(definition.getPixelWireIndex(column, row));
		}
	}
	return wireIndices;
}

// Every readback copies once a frame, blitted or not, so each hands back the picture blitted one copy before, as the
// plate's does. A source with no picture that frame is not blitted, and the flag kept with it makes its frame black.
std::vector<cv::Mat> TakeRecorderOutputComponent::cycleSourceReadbacks(bool bBlitCurrent)
{
	std::vector<cv::Mat> pictures;
	const std::vector<TakeShotTextureSource>* textureSources=
		m_currentShot ? &m_currentShot->getTextureSources() : nullptr;
	for (size_t index= 0; index < m_sourceReadbacks.size(); ++index)
	{
		ShotSourceReadback& sourceReadback= m_sourceReadbacks[index];
		OutputFrameReadback* readback=
			sourceReadback.readback && sourceReadback.readback->isValid() ? sourceReadback.readback.get() : nullptr;

		bool bHasPicture= false;
		if (bBlitCurrent && readback != nullptr)
		{
			TextureSourceComponentPtr textureSource= sourceReadback.source.lock();
			IMkTexturePtr texture=
				textureSource
					? textureSource->getClientColorSourceTexture(INVALID_MIKAN_ID, eTextureSourceColorType::colorRGBA)
					: IMkTexturePtr();
			bHasPicture= texture && texture->getTextureWidth() > 0 && texture->getTextureHeight() > 0
						 && readback->blitTexture(texture);
		}

		const bool bCopied= readback != nullptr && readback->copyPreviousPixels();
		const bool bColorAlpha=
			textureSources != nullptr && index < textureSources->size() && (*textureSources)[index].bColorAlpha;
		cv::Mat bgr;
		if (bCopied && sourceReadback.bPendingHasPicture)
		{
			const cv::Mat rgba(readback->getHeight(), readback->getWidth(), CV_8UC4,
							   const_cast<uint8_t*>(readback->getPixels()));
			// A source a surface draws keeps its alpha beside its color, which the sender premultiplied
			if (bColorAlpha)
				ShotExport::packColorAlphaPicture(rgba, bgr);
			else
				cv::cvtColor(rgba, bgr, cv::COLOR_RGBA2BGR);
		}
		else if (textureSources != nullptr && index < textureSources->size())
		{
			// Black, and for a color_alpha movie alpha 0
			bgr= cv::Mat::zeros((*textureSources)[index].height, (*textureSources)[index].getMovieWidth(), CV_8UC3);
		}

		sourceReadback.bPendingHasPicture= bHasPicture;
		pictures.push_back(bgr);
	}
	return pictures;
}

void TakeRecorderOutputComponent::pushShotFrame(const cv::Mat& bgr, std::vector<cv::Mat>&& sourcePictures,
												const PendingFrame& pending)
{
	TakeShotWriter* shot= m_currentShot.get();
	if (shot == nullptr)
		return;

	TakeFramePacket packet;
	packet.bgr= bgr;
	packet.extraBgr= std::move(sourcePictures);
	packet.captureTimestampUs= pending.arrivalTimeUs;
	packet.bHasPose= pending.bHasPose;
	packet.cameraToStage= pending.cameraToStage;
	packet.sourceFrameIndex= pending.frameIndex;
	packet.clientFrames= pending.clientFrames;
	packet.lightBytes= pending.lightBytes;
	packet.itemTransforms= pending.itemTransforms;
	packet.focusDistance= pending.focusDistance;
	packet.apertureDiameterMM= pending.apertureDiameterMM;
	// A full queue drops the frame and counts it. The queue is empty for the first frame, so the first frame taken
	// is the movie's frame 0.
	if (!shot->pushFrame(std::move(packet)))
		return;

	if (shot->getFramesPushed() == 1 && shot->getShotIndex() == 0)
	{
		MIKAN_LOG_INFO("TakeRecorderOutputComponent::pushShotFrame")
			<< "The take's first frame arrived " << (pending.arrivalTimeUs - m_armedTimeUs) / 1000
			<< " ms after the arming";
	}
	beginShotAudioAtPlateZero(*shot);
}

// Plate zero is settled by the shot's first arrivals, so the segment begins up to a few seconds after it, which the
// stems' history of past samples covers
void TakeRecorderOutputComponent::beginShotAudioAtPlateZero(TakeShotWriter& shot)
{
	int64_t plateZeroUs= 0;
	if (shot.bAudioSegmentBegun || !shot.getPlateZeroUs(plateZeroUs))
		return;

	shot.audioSegmentKey= m_audioStems.beginSegment(shot.getAudioWorkingFolder(), plateZeroUs);
	shot.bAudioSegmentBegun= true;
}

// The readback still holds the last frame blitted, and copying again without a blit hands it back
void TakeRecorderOutputComponent::drainReadback()
{
	if (m_readback && m_pendingFrame.bValid && m_readback->copyPreviousPixels())
	{
		const cv::Mat rgba(m_readback->getHeight(), m_readback->getWidth(), CV_8UC4,
						   const_cast<uint8_t*>(m_readback->getPixels()));
		cv::Mat bgr;
		cv::cvtColor(rgba, bgr, cv::COLOR_RGBA2BGR);
		pushShotFrame(bgr, cycleSourceReadbacks(false), m_pendingFrame);
	}

	m_pendingFrame= PendingFrame();
	m_readback.reset();
	m_sourceReadbacks.clear();
	m_shotLights.clear();
	m_shotPixelGrids.clear();
	m_shotItems.clear();
	m_shotItemComponents.clear();
	m_shotCamera.reset();
}

void TakeRecorderOutputComponent::endShot()
{
	TakeShotWriterPtr shot= std::move(m_currentShot);
	m_currentShot.reset();
	if (!shot)
		return;

	// The finish settles plate zero for a shot shorter than its window, so a shot with frames has its segment
	// before the segment is asked to end
	shot->requestFinish();
	beginShotAudioAtPlateZero(*shot);
	int64_t audioEndUs= 0;
	if (shot->audioSegmentKey != TakeAudioStems::k_invalidSegmentKey && shot->getAudioEndTime(audioEndUs))
	{
		m_audioStems.requestSegmentEnd(shot->audioSegmentKey, audioEndUs);
	}

	if (TakeRecorderOutputSystemPtr ownerSystem= findOwnerSystem())
	{
		ownerSystem->notifyShotStopped(m_recordingId, shot->getShotIndex());
	}
}

void TakeRecorderOutputComponent::requestStop()
{
	drainReadback();
	endShot();

	if (TakeRecorderOutputSystemPtr ownerSystem= findOwnerSystem())
	{
		ownerSystem->notifyRecordingStopped(m_recordingId);
	}

	m_state= eTakeRecorderState::finishing;
	tryCompleteRecording();
}

void TakeRecorderOutputComponent::updateShots()
{
	for (const TakeShotWriterPtr& shot : m_shots)
	{
		if (shot->isEncoderDone()
			&& (shot->audioSegmentKey == TakeAudioStems::k_invalidSegmentKey
				|| m_audioStems.isSegmentDone(shot->audioSegmentKey)))
		{
			shot->startWriting(m_audioStems.takeSegmentResult(shot->audioSegmentKey));
			shot->audioSegmentKey= TakeAudioStems::k_invalidSegmentKey;
			if (shot->isSettled())
			{
				onShotSettled(*shot);
			}
		}

		if (shot->update())
		{
			onShotSettled(*shot);
		}
	}

	// A shot that left nothing has nothing an upload could reach
	m_shots.erase(
		std::remove_if(
			m_shots.begin(), m_shots.end(), [](const TakeShotWriterPtr& shot)
			{ return shot->getState() == eTakeShotState::empty || shot->getState() == eTakeShotState::failed; }),
		m_shots.end());

	tryCompleteRecording();
}

void TakeRecorderOutputComponent::onShotSettled(TakeShotWriter& shot)
{
	if (!m_recording || shot.getRecording().recordingId != m_recording->context.recordingId)
		return;

	if (shot.getState() == eTakeShotState::finished)
	{
		m_recording->finishedShots.push_back(shot.getManifestEntry());
		std::sort(m_recording->finishedShots.begin(), m_recording->finishedShots.end(),
				  [](const RecordingManifestShot& a, const RecordingManifestShot& b)
				  { return a.shotIndex < b.shotIndex; });
		writeRecordingManifest();
	}
	else if (shot.getState() == eTakeShotState::failed)
	{
		m_lastError=
			shot.getEncoderFailed() ? toRecorderError(shot.getEncoderError()) : eTakeRecorderError::writeFailed;
	}
}

void TakeRecorderOutputComponent::writeRecordingManifest()
{
	const TakeRecordingContext& context= m_recording->context;
	std::string error;
	if (!ShotExport::writeJsonFileAtomically(context.recordingFolder / ShotExport::k_recordingFileName,
											 ShotExport::makeRecordingConfig(context.recordingId, context.producer,
																			 context.createdUtc,
																			 m_recording->finishedShots),
											 error))
	{
		MIKAN_LOG_ERROR("TakeRecorderOutputComponent::writeRecordingManifest") << error;
		m_lastError= eTakeRecorderError::writeFailed;
	}
}

void TakeRecorderOutputComponent::tryCompleteRecording()
{
	if (m_state != eTakeRecorderState::finishing)
		return;

	for (const TakeShotWriterPtr& shot : m_recordingShots)
	{
		if (!shot->isSettled())
			return;
	}

	completeRecording();
}

void TakeRecorderOutputComponent::completeRecording()
{
	m_audioStems.close();

	// A recording none of whose shots took a frame leaves nothing
	if (m_recording && m_recording->finishedShots.empty())
	{
		bool bAnyShotKept= false;
		for (const TakeShotWriterPtr& shot : m_recordingShots)
		{
			bAnyShotKept|= shot->getState() == eTakeShotState::failed;
		}
		if (!bAnyShotKept)
		{
			std::error_code ec;
			std::filesystem::remove_all(m_recording->context.recordingFolder, ec);
			m_lastRecordingPath.clear();
			if (m_lastError == eTakeRecorderError::none)
			{
				m_lastError= eTakeRecorderError::noFrames;
			}
		}
	}

	m_recording.reset();
	m_recordingId.clear();
	m_currentShot.reset();
	m_readback.reset();
	m_sourceReadbacks.clear();
	m_shotLights.clear();
	m_shotPixelGrids.clear();
	m_shotItems.clear();
	m_shotItemComponents.clear();
	m_shotCamera.reset();
	m_pendingFrame= PendingFrame();
	m_state= eTakeRecorderState::idle;
}

void TakeRecorderOutputComponent::discardArming()
{
	m_audioStems.cancel();
	m_state= eTakeRecorderState::idle;
}

void TakeRecorderOutputComponent::onAvatarTrackUploaded(const TakeRecordingShotInfo& shotInfo,
														const std::string& clientId,
														const std::filesystem::path& trackPath)
{
	for (const TakeShotWriterPtr& shot : m_shots)
	{
		if (shot->getRecording().recordingId == shotInfo.recordingId && shot->getShotIndex() == shotInfo.shotIndex)
		{
			shot->requestAvatarRefresh();
		}
	}
}

// A model lands in the recording's shared folder, so every shot of the recording may now name it
void TakeRecorderOutputComponent::onAvatarModelUploaded(const std::string& recordingId, const std::string& modelSha256,
														const std::filesystem::path& modelPath)
{
	for (const TakeShotWriterPtr& shot : m_shots)
	{
		if (shot->getRecording().recordingId == recordingId)
		{
			shot->requestAvatarRefresh();
		}
	}
}

void TakeRecorderOutputComponent::bindToOwnerSystem()
{
	if (!m_boundSystem.expired())
		return;

	TakeRecorderOutputSystemPtr ownerSystem= findOwnerSystem();
	if (!ownerSystem)
		return;

	ownerSystem->OnAvatarTrackUploaded+= MakeDelegate(this, &TakeRecorderOutputComponent::onAvatarTrackUploaded);
	ownerSystem->OnAvatarModelUploaded+= MakeDelegate(this, &TakeRecorderOutputComponent::onAvatarModelUploaded);
	m_boundSystem= ownerSystem;
}

void TakeRecorderOutputComponent::unbindFromOwnerSystem()
{
	TakeRecorderOutputSystemPtr boundSystem= m_boundSystem.lock();
	if (!boundSystem)
		return;

	boundSystem->OnAvatarTrackUploaded-= MakeDelegate(this, &TakeRecorderOutputComponent::onAvatarTrackUploaded);
	boundSystem->OnAvatarModelUploaded-= MakeDelegate(this, &TakeRecorderOutputComponent::onAvatarModelUploaded);
	m_boundSystem.reset();
}

ProjectManagerPtr TakeRecorderOutputComponent::findProjectManager() const
{
	MikanObjectPtr ownerObject= getOwnerObject();
	MikanObjectSystemPtr ownerSystem= ownerObject ? ownerObject->getOwnerSystem() : nullptr;
	return ownerSystem ? ownerSystem->getOwnerProjectManager() : nullptr;
}

TakeRecorderOutputSystemPtr TakeRecorderOutputComponent::findOwnerSystem() const
{
	if (TakeRecorderOutputSystemPtr overrideSystem= m_ownerSystemOverride.lock())
		return overrideSystem;

	ProjectManagerPtr projectManager= findProjectManager();
	return projectManager ? projectManager->getSystemOfType<TakeRecorderOutputSystem>() : nullptr;
}

eTakeRecorderError TakeRecorderOutputComponent::toRecorderError(eTakeEncoderError error)
{
	switch (error)
	{
	case eTakeEncoderError::none:
		return eTakeRecorderError::none;
	case eTakeEncoderError::noFrames:
		return eTakeRecorderError::noFrames;
	case eTakeEncoderError::writerOpenFailed:
		return eTakeRecorderError::writerOpenFailed;
	case eTakeEncoderError::writeFailed:
		return eTakeRecorderError::writeFailed;
	}
	return eTakeRecorderError::writeFailed;
}

int64_t TakeRecorderOutputComponent::getFramesWritten() const
{
	int64_t framesWritten= 0;
	for (const TakeShotWriterPtr& shot : m_recordingShots)
	{
		framesWritten+= shot->getFramesWritten();
	}
	return framesWritten;
}

int64_t TakeRecorderOutputComponent::getFramesDropped() const
{
	int64_t framesDropped= 0;
	for (const TakeShotWriterPtr& shot : m_recordingShots)
	{
		framesDropped+= shot->getFramesDropped();
	}
	return framesDropped;
}

int TakeRecorderOutputComponent::addShotTextureSource(
	const TextureSourceComponentPtr& textureSource, const SurfaceShapeComponent* surface,
	std::vector<TakeShotTextureSource>& outTextureSources,
	std::vector<TextureSourceComponentWeakPtr>& outTextureSourceComponents)
{
	auto known= std::find_if(outTextureSourceComponents.begin(), outTextureSourceComponents.end(),
							 [&textureSource](const TextureSourceComponentWeakPtr& component)
							 { return component.lock() == textureSource; });
	if (known != outTextureSourceComponents.end())
	{
		const int sourceIndex= static_cast<int>(known - outTextureSourceComponents.begin());
		if (surface != nullptr)
			outTextureSources[sourceIndex].bColorAlpha= true;
		return sourceIndex;
	}

	int pictureWidth= 0;
	int pictureHeight= 0;
	IMkTexturePtr texture=
		textureSource->getClientColorSourceTexture(INVALID_MIKAN_ID, eTextureSourceColorType::colorRGBA);
	if (texture)
	{
		pictureWidth= static_cast<int>(texture->getTextureWidth());
		pictureHeight= static_cast<int>(texture->getTextureHeight());
	}
	int nominalWidth= 0;
	int nominalHeight= 0;
	if (!textureSource->getNominalColorSize(nominalWidth, nominalHeight))
	{
		nominalWidth= 0;
		nominalHeight= 0;
	}
	const int lastWidth= surface ? static_cast<int>(surface->getLastPixelWidth()) : 0;
	const int lastHeight= surface ? static_cast<int>(surface->getLastPixelHeight()) : 0;

	TakeShotTextureSource movieSource;
	movieSource.name= textureSource->getDefinition()->getComponentName();
	movieSource.bColorAlpha= surface != nullptr;
	if (!TakeRecorderOutputComponent::pickTextureMovieSize(
			{{pictureWidth, pictureHeight}, {nominalWidth, nominalHeight}, {lastWidth, lastHeight}}, movieSource.width,
			movieSource.height))
	{
		MIKAN_LOG_WARNING("TakeRecorderOutputComponent")
			<< "Left the texture source " << movieSource.name
			<< " out of the shot: it has no picture, no size of its own and no last known size";
		return -1;
	}

	outTextureSources.push_back(movieSource);
	outTextureSourceComponents.push_back(textureSource);
	return static_cast<int>(outTextureSources.size()) - 1;
}

bool TakeRecorderOutputComponent::pickTextureMovieSize(std::initializer_list<std::pair<int, int>> candidateSizes,
													   int& outWidth, int& outHeight)
{
	for (const std::pair<int, int>& candidate : candidateSizes)
	{
		const int width= candidate.first & ~1;
		const int height= candidate.second & ~1;
		if (candidate.first > 0 && candidate.second > 0 && width > 0 && height > 0)
		{
			outWidth= width;
			outHeight= height;
			return true;
		}
	}
	return false;
}

const char* TakeRecorderOutputComponent::getErrorText(eTakeRecorderError error)
{
	switch (error)
	{
	case eTakeRecorderError::none:
		return "";
	case eTakeRecorderError::noProject:
		return "no project for the output folder";
	case eTakeRecorderError::outputFolderFailed:
		return "output folder could not be created";
	case eTakeRecorderError::noCamera:
		return "no camera";
	case eTakeRecorderError::uncalibrated:
		return "camera uncalibrated";
	case eTakeRecorderError::stereo:
		return "stereo camera";
	case eTakeRecorderError::noPose:
		return "no camera pose";
	case eTakeRecorderError::writerOpenFailed:
		return "writer failed to open";
	case eTakeRecorderError::writeFailed:
		return "write failed";
	case eTakeRecorderError::noFrames:
		return "no frames";
	}
	return "";
}

std::string TakeRecorderOutputComponent::getStatusText() const
{
	switch (m_state)
	{
	case eTakeRecorderState::idle:
		if (!getOutputDefinition()->getIsEnabled())
			return "off";
		if (m_lastError != eTakeRecorderError::none)
			return getErrorText(m_lastError);
		return "idle";
	case eTakeRecorderState::armed:
	{
		std::ostringstream ss;
		ss << "armed";
		appendAudioStatus(ss);
		return ss.str();
	}
	case eTakeRecorderState::recording:
	{
		std::ostringstream ss;
		ss << "recording " << getFramesWritten() << " frames (" << getFramesDropped() << " dropped)";
		if (m_nextShotIndex > 1)
		{
			ss << ", shot " << m_nextShotIndex;
		}
		appendAudioStatus(ss);
		return ss.str();
	}
	case eTakeRecorderState::finishing:
		return "finishing";
	}
	return "idle";
}

// ", 2 audio stems, opening desktop, room failed, mic device lost, music muted", or nothing with no sources
void TakeRecorderOutputComponent::appendAudioStatus(std::ostringstream& stream) const
{
	const std::vector<std::string> openLabels= m_audioStems.getOpenLabels();
	const std::vector<std::string> openingLabels= m_audioStems.getOpeningLabels();
	const std::vector<std::string> failedLabels= m_audioStems.getFailedLabels();
	const std::vector<std::string> mutedLabels= getMutedAudioLabels();
	if (openLabels.empty() && openingLabels.empty() && failedLabels.empty() && mutedLabels.empty())
		return;

	stream << ", " << openLabels.size() << (openLabels.size() == 1 ? " audio stem" : " audio stems");
	for (const std::string& label : openingLabels)
	{
		stream << ", opening " << label;
	}
	for (const std::string& label : failedLabels)
	{
		stream << ", " << label << " failed";
	}
	for (const std::string& label : m_audioStems.getLostLabels())
	{
		stream << ", " << label << " device lost";
	}
	for (const std::string& label : mutedLabels)
	{
		stream << ", " << label << " muted";
	}
}

// -- IEntityAccessor ----
Serialization::StructTypeHandle TakeRecorderOutputComponent::getClientAPIValuesStructType() const
{
	return &MikanTakeRecorderOutputComponentValues::staticGetArchetype();
}

// -- IPropertyInterface ----
void TakeRecorderOutputComponent::getPropertyDescriptors(std::vector<PropertyDescriptorConstPtr>& outDescriptors)
{
	OutputComponent::getPropertyDescriptors(outDescriptors);

	// Runtime state for the panel, so it is read only and stays out of the client values struct
	outDescriptors.push_back(
		std::make_shared<PropertyDescriptor>(k_takeRecorderStatusPropertyId, MikanVariantType::STRING)
			->setReadOnly()
			->setClientAPIHidden());
	outDescriptors.push_back(
		std::make_shared<PropertyDescriptor>(k_lastRecordingPathPropertyId, MikanVariantType::STRING)
			->setReadOnly()
			->setClientAPIHidden());
	// The panel draws a real list and a client has no use for the editor's sound devices, so this carries the JSON
	// only for automation and persistence
	outDescriptors.push_back(std::make_shared<PropertyDescriptor>(
								 TakeRecorderOutputDefinition::k_audioSourcesPropertyId, MikanVariantType::STRING)
								 ->setUIHidden()
								 ->setClientAPIHidden());
	// The panel draws the folder with its picker, and the folder is the editor machine's own
	outDescriptors.push_back(std::make_shared<PropertyDescriptor>(
								 TakeRecorderOutputDefinition::k_outputFolderPropertyId, MikanVariantType::STRING)
								 ->setUIHidden()
								 ->setClientAPIHidden());
	// The panel draws a mute button per source. The mutes live on the component for the session, never in the
	// definition, so a set notifies nothing and makes no undo entry.
	outDescriptors.push_back(
		std::make_shared<PropertyDescriptor>(k_mutedAudioSourcesPropertyId, MikanVariantType::STRING)
			->setUIHidden()
			->setClientAPIHidden());
	// Reading it keeps the meters running, so it is for automation alone
	outDescriptors.push_back(std::make_shared<PropertyDescriptor>(k_audioLevelsPropertyId, MikanVariantType::STRING)
								 ->setReadOnly()
								 ->setUIHidden()
								 ->setClientAPIHidden());
}

bool TakeRecorderOutputComponent::getPropertyValue(const std::string& propertyName, MikanVariant& outValue) const
{
	if (propertyName == k_takeRecorderStatusPropertyId)
	{
		outValue= getStatusText().c_str();
		return true;
	}
	else if (propertyName == k_lastRecordingPathPropertyId)
	{
		outValue= m_lastRecordingPath;
		return true;
	}
	else if (propertyName == TakeRecorderOutputDefinition::k_audioSourcesPropertyId)
	{
		outValue= getTakeRecorderOutputDefinition()->audioSourcesToJsonString();
		return true;
	}
	else if (propertyName == TakeRecorderOutputDefinition::k_outputFolderPropertyId)
	{
		outValue= getTakeRecorderOutputDefinition()->getOutputFolder();
		return true;
	}
	else if (propertyName == k_mutedAudioSourcesPropertyId)
	{
		outValue= mutedAudioSourcesToJsonString();
		return true;
	}
	else if (propertyName == k_audioLevelsPropertyId)
	{
		requestAudioMeters();
		outValue= audioLevelsToJsonString();
		return true;
	}

	return OutputComponent::getPropertyValue(propertyName, outValue);
}

bool TakeRecorderOutputComponent::setPropertyValue(const std::string& propertyName, const MikanVariant& inValue)
{
	if (propertyName == TakeRecorderOutputDefinition::k_audioSourcesPropertyId)
	{
		if (!canEditRecordingSettings())
		{
			MIKAN_LOG_WARNING("TakeRecorderOutputComponent::setPropertyValue")
				<< "The audio sources cannot change while a take is armed or recording";
			return false;
		}

		if (!getTakeRecorderOutputDefinition()->audioSourcesFromJsonString(inValue.getUtf8Value()))
			return false;

		pruneAudioSourceMutes();
		return true;
	}
	else if (propertyName == k_mutedAudioSourcesPropertyId)
	{
		if (!canEditRecordingSettings())
		{
			MIKAN_LOG_WARNING("TakeRecorderOutputComponent::setPropertyValue")
				<< "The muted audio sources cannot change while a take is armed or recording";
			return false;
		}

		return mutedAudioSourcesFromJsonString(inValue.getUtf8Value());
	}
	else if (propertyName == TakeRecorderOutputDefinition::k_outputFolderPropertyId)
	{
		if (!canEditRecordingSettings())
		{
			MIKAN_LOG_WARNING("TakeRecorderOutputComponent::setPropertyValue")
				<< "The output folder cannot change while a take is armed or recording";
			return false;
		}

		getTakeRecorderOutputDefinition()->setOutputFolder(inValue.getUtf8Value());
		return true;
	}

	return OutputComponent::setPropertyValue(propertyName, inValue);
}

void TakeRecorderOutputComponent::onDefinitionMarkedDirty(CommonConfigPtr configPtr,
														  const ConfigPropertyChangeSet& changedPropertySet)
{
	OutputComponent::onDefinitionMarkedDirty(configPtr, changedPropertySet);

	// An undo restores the list through setPropertyValue, and this catches any other writer of the definition
	if (changedPropertySet.hasPropertyName(TakeRecorderOutputDefinition::k_audioSourcesPropertyId))
	{
		pruneAudioSourceMutes();
	}
}

// An array of labels, each one in the source list, replacing every mute. Anything else changes nothing.
bool TakeRecorderOutputComponent::mutedAudioSourcesFromJsonString(const std::string& jsonText)
{
	std::set<std::string> labels;
	try
	{
		const configuru::Config rows=
			configuru::parse_string(jsonText.c_str(), configuru::JSON, "TakeRecorderOutputComponent");
		if (!rows.is_array())
			return false;

		for (const configuru::Config& row : rows.as_array())
		{
			if (!row.is_string())
				return false;
			labels.insert(row.as_string());
		}
	}
	catch (const std::exception&)
	{
		return false;
	}

	const std::vector<TakeAudioSource>& sources= getTakeRecorderOutputDefinition()->getAudioSources();
	for (const std::string& label : labels)
	{
		if (std::none_of(sources.begin(), sources.end(),
						 [&label](const TakeAudioSource& source) { return source.label == label; }))
		{
			MIKAN_LOG_WARNING("TakeRecorderOutputComponent::setPropertyValue")
				<< "There is no audio source " << label << " to mute";
			return false;
		}
	}

	m_mutedAudioLabels.swap(labels);
	return true;
}

std::string TakeRecorderOutputComponent::mutedAudioSourcesToJsonString() const
{
	configuru::Config rows= configuru::Config::array();
	for (const std::string& label : getMutedAudioLabels())
	{
		rows.push_back(label);
	}

	configuru::FormatOptions options= configuru::make_json_options();
	options.indentation= "";
	return configuru::dump_string(rows, options);
}

// [{"label", "state", "level_db", "peak_db", "muted"}, with "error" when failed] per source in the list's order
std::string TakeRecorderOutputComponent::audioLevelsToJsonString() const
{
	configuru::Config rows= configuru::Config::array();
	for (const TakeAudioSource& source : getTakeRecorderOutputDefinition()->getAudioSources())
	{
		// A source the meters have not reached yet reads as opening
		TakeAudioLevel level;
		m_audioMeters.getLevel(source.label, level);

		const char* stateName= "opening";
		switch (level.state)
		{
		case eAudioLevelMonitorState::Receiving:
			stateName= "receiving";
			break;
		case eAudioLevelMonitorState::SilentStream:
			stateName= "no_audio";
			break;
		case eAudioLevelMonitorState::Failed:
			stateName= "failed";
			break;
		default:
			break;
		}

		configuru::Config row= configuru::Config::object();
		row["label"]= source.label;
		row["state"]= std::string(stateName);
		row["level_db"]= std::round(level.levelDb * 10.f) / 10.f;
		row["peak_db"]= std::round(level.heldPeakDb * 10.f) / 10.f;
		row["muted"]= isAudioSourceMuted(source.label);
		if (level.state == eAudioLevelMonitorState::Failed)
		{
			row["error"]= level.error;
		}
		rows.push_back(row);
	}

	configuru::FormatOptions options= configuru::make_json_options();
	options.indentation= "";
	return configuru::dump_string(rows, options);
}

// -- IFunctionInterface ----
void TakeRecorderOutputComponent::getFunctionDescriptors(std::vector<FunctionDescriptorConstPtr>& outDescriptors)
{
	OutputComponent::getFunctionDescriptors(outDescriptors);

	outDescriptors.push_back(std::make_shared<FunctionDescriptor>(k_startRecordingFunctionId, "Start Recording"));
	outDescriptors.push_back(std::make_shared<FunctionDescriptor>(k_stopRecordingFunctionId, "Stop Recording"));
}

bool TakeRecorderOutputComponent::invokeFunction(const std::string& functionName)
{
	if (functionName == k_startRecordingFunctionId)
	{
		startRecording();
		return true;
	}
	else if (functionName == k_stopRecordingFunctionId)
	{
		stopRecording();
		return true;
	}

	return OutputComponent::invokeFunction(functionName);
}

// -- Lua Binding ----
void TakeRecorderOutputComponent::bindLuaFunctions(struct lua_State* L)
{
	luabridge::getGlobalNamespace(L)
		.deriveClass<TakeRecorderOutputComponent, OutputComponent>(
			TakeRecorderOutputComponent::k_componentClassName.c_str())
		.addFunction("startRecording", &TakeRecorderOutputComponent::startRecording)
		.addFunction("stopRecording", &TakeRecorderOutputComponent::stopRecording)
		.addProperty("statusText", [](TakeRecorderOutputComponent* c) -> std::string { return c->getStatusText(); })
		.addProperty("framesWritten",
					 [](TakeRecorderOutputComponent* c) -> int { return static_cast<int>(c->getFramesWritten()); })
		.addProperty("framesDropped",
					 [](TakeRecorderOutputComponent* c) -> int { return static_cast<int>(c->getFramesDropped()); })
		.addProperty("lastRecordingPath",
					 [](TakeRecorderOutputComponent* c) -> std::string { return c->getLastRecordingPath(); })
		.addProperty("recordingId", [](TakeRecorderOutputComponent* c) -> std::string { return c->getRecordingId(); })
		.endClass();
}
