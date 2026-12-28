// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "SurfaceShapeComponent.h"

#include "MikanShapeTypes.h"

#include "lua.hpp"
#include "LuaBridge/LuaBridge.h"

#include "Colors.h"
#include "EditorObjectSystem.h"
#include "IEditorWindow.h"
#include "IMkGraphicsContext.h"
#include "IMkShaderCache.h"
#include "IMkStaticMeshInstance.h"
#include "IMkTexture.h"
#include "IMkTriangulatedMesh.h"
#include "Logger.h"
#include "MeshColliderComponent.h"
#include "MikanLineRenderer.h"
#include "MikanObject.h"
#include "MikanObjectSystem.h"
#include "MikanVariantTypes.h"
#include "MkShaderConstants.h"
#include "PropertyInterface.h"
#include "SelectionComponent.h"
#include "SpoutTextureSourceComponent.h"
#include "StaticMeshComponent.h"
#include "TextureSourceComponent.h"
#include "TextureSourceQueries.h"

#include "Graphs/ShapeNodeGraph.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <exception>

namespace
{
const char* k_profilePositionKey= "position";
const char* k_profileHandleInKey= "handle_in";
const char* k_profileHandleOutKey= "handle_out";
const char* k_profileHandleModeKey= "handle_mode";

// The saved spelling of each handle mode, in the enum's order
const char* k_profileHandleModeNames[(int)eSurfaceProfileHandleMode::COUNT]= {"corner", "mirrored", "aligned", "free"};

configuru::FormatOptions makeSingleLineJsonFormat()
{
	configuru::FormatOptions options= configuru::make_json_options();
	options.indentation= "";
	return options;
}

bool isInUnitRange(float value) { return std::isfinite(value) && value >= 0.f && value <= 1.f; }

bool sameVector2f(const MikanVector2f& a, const MikanVector2f& b) { return a.x == b.x && a.y == b.y; }

bool sameProfile(const std::vector<SurfaceProfileAnchor>& a, const std::vector<SurfaceProfileAnchor>& b)
{
	if (a.size() != b.size())
		return false;

	for (size_t index= 0; index < a.size(); ++index)
	{
		const SurfaceProfileAnchor& anchorA= a[index];
		const SurfaceProfileAnchor& anchorB= b[index];
		if (anchorA.position != anchorB.position || anchorA.handleIn != anchorB.handleIn
			|| anchorA.handleOut != anchorB.handleOut || anchorA.bHasHandleIn != anchorB.bHasHandleIn
			|| anchorA.bHasHandleOut != anchorB.bHasHandleOut || anchorA.handleMode != anchorB.handleMode)
			return false;
	}

	return true;
}

bool isFiniteVector(const glm::vec2& vector) { return std::isfinite(vector.x) && std::isfinite(vector.y); }

configuru::Config writeProfileVector(const glm::vec2& vector) { return configuru::Config::array({vector.x, vector.y}); }

// Reads the two number list at `key` of a profile entry, false when it is not one
bool readProfileVector(const configuru::Config& entry, const char* key, glm::vec2& outVector)
{
	if (!entry[key].is_array() || entry[key].array_size() != 2 || !entry[key][0].is_number()
		|| !entry[key][1].is_number())
		return false;

	outVector.x= static_cast<float>(entry[key][0].as_double());
	outVector.y= static_cast<float>(entry[key][1].as_double());
	return true;
}

// Reads a float from a config, keeping the fallback when the key is absent or the value breaks the rule
float readCheckedFloat(const configuru::Config& pt, const std::string& key, float fallback, bool (*isValid)(float))
{
	if (!pt.has_key(key))
		return fallback;

	const float value= pt.get_or<float>(key, fallback);
	if (isValid(value))
		return value;

	MIKAN_LOG_WARNING("SurfaceShapeDefinition::readFromJSON") << "Ignored the invalid " << key << " " << value;
	return fallback;
}
} // namespace

// -- SurfaceShapeDefinition ------
const std::string SurfaceShapeDefinition::k_cropMinPropertyId= "crop_min";
const std::string SurfaceShapeDefinition::k_cropMaxPropertyId= "crop_max";
const std::string SurfaceShapeDefinition::k_heightPropertyId= "height";
const std::string SurfaceShapeDefinition::k_profilePropertyId= "profile";
const std::string SurfaceShapeDefinition::k_hipVPropertyId= "hip_v";
const std::string SurfaceShapeDefinition::k_kneeVPropertyId= "knee_v";
const std::string SurfaceShapeDefinition::k_alphaCutoffPropertyId= "alpha_cutoff";
const std::string SurfaceShapeDefinition::k_textureSourceIdPropertyId= "texture_source_id";

SurfaceShapeDefinition::SurfaceShapeDefinition()
	: ShapeComponentDefinition()
{
	m_bCastsShadow= true;
}

SurfaceShapeDefinition::SurfaceShapeDefinition(MikanShapeID shapeId)
	: ShapeComponentDefinition(shapeId)
{
	m_bCastsShadow= true;
}

configuru::Config SurfaceShapeDefinition::writeToJSON()
{
	configuru::Config pt= ShapeComponentDefinition::writeToJSON();

	writeVector2f(pt, k_cropMinPropertyId.c_str(), m_cropMin);
	writeVector2f(pt, k_cropMaxPropertyId.c_str(), m_cropMax);
	pt[k_heightPropertyId]= m_height;
	pt[k_profilePropertyId]= writeProfileToJSON(m_profile);
	pt[k_hipVPropertyId]= m_hipV;
	pt[k_kneeVPropertyId]= m_kneeV;
	pt[k_alphaCutoffPropertyId]= m_alphaCutoff;
	pt[k_textureSourceIdPropertyId]= m_textureSourceId;

	return pt;
}

void SurfaceShapeDefinition::readFromJSON(const configuru::Config& pt)
{
	ShapeComponentDefinition::readFromJSON(pt);

	// readVector2f zeroes its output when the key is missing, so each corner is read only when present
	if (pt.has_key(k_cropMinPropertyId))
	{
		MikanVector2f cropMin= m_cropMin;
		readVector2f(pt, k_cropMinPropertyId.c_str(), cropMin);
		if (isValidCropCorner(cropMin))
			m_cropMin= cropMin;
		else
			MIKAN_LOG_WARNING("SurfaceShapeDefinition::readFromJSON") << "Ignored an invalid crop_min";
	}
	if (pt.has_key(k_cropMaxPropertyId))
	{
		MikanVector2f cropMax= m_cropMax;
		readVector2f(pt, k_cropMaxPropertyId.c_str(), cropMax);
		if (isValidCropCorner(cropMax))
			m_cropMax= cropMax;
		else
			MIKAN_LOG_WARNING("SurfaceShapeDefinition::readFromJSON") << "Ignored an invalid crop_max";
	}

	m_height= readCheckedFloat(pt, k_heightPropertyId, m_height, &SurfaceShapeDefinition::isValidHeight);
	m_hipV= readCheckedFloat(pt, k_hipVPropertyId, m_hipV, &SurfaceShapeDefinition::isValidBendV);
	m_kneeV= readCheckedFloat(pt, k_kneeVPropertyId, m_kneeV, &SurfaceShapeDefinition::isValidBendV);
	m_alphaCutoff=
		readCheckedFloat(pt, k_alphaCutoffPropertyId, m_alphaCutoff, &SurfaceShapeDefinition::isValidAlphaCutoff);
	m_textureSourceId= pt.get_or<int>(k_textureSourceIdPropertyId, INVALID_MIKAN_ID);

	if (pt.has_key(k_profilePropertyId))
	{
		std::vector<SurfaceProfileAnchor> profile;
		if (readProfileFromJSON(pt[k_profilePropertyId], profile))
			m_profile= profile;
		else
			MIKAN_LOG_WARNING("SurfaceShapeDefinition::readFromJSON") << "Ignored an invalid profile";
	}
}

bool SurfaceShapeDefinition::setCropMin(const MikanVector2f& cropMin)
{
	if (!isValidCropCorner(cropMin))
		return false;

	if (!sameVector2f(m_cropMin, cropMin))
	{
		m_cropMin= cropMin;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_cropMinPropertyId));
	}
	return true;
}

bool SurfaceShapeDefinition::setCropMax(const MikanVector2f& cropMax)
{
	if (!isValidCropCorner(cropMax))
		return false;

	if (!sameVector2f(m_cropMax, cropMax))
	{
		m_cropMax= cropMax;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_cropMaxPropertyId));
	}
	return true;
}

bool SurfaceShapeDefinition::setHeight(float height)
{
	if (!isValidHeight(height))
		return false;

	if (m_height != height)
	{
		m_height= height;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_heightPropertyId));
	}
	return true;
}

bool SurfaceShapeDefinition::setProfile(const std::vector<SurfaceProfileAnchor>& profile)
{
	if (!isValidProfile(profile))
		return false;

	if (!sameProfile(m_profile, profile))
	{
		m_profile= profile;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_profilePropertyId));
	}
	return true;
}

std::string SurfaceShapeDefinition::profileToJsonString() const
{
	return configuru::dump_string(writeProfileToJSON(m_profile), makeSingleLineJsonFormat());
}

bool SurfaceShapeDefinition::setProfileFromJsonString(const std::string& jsonText)
{
	std::vector<SurfaceProfileAnchor> profile;
	try
	{
		configuru::Config pt= configuru::parse_string(jsonText.c_str(), configuru::JSON, "SurfaceShapeDefinition");
		if (!readProfileFromJSON(pt, profile))
			return false;
	}
	catch (const std::exception&)
	{
		return false;
	}

	return setProfile(profile);
}

bool SurfaceShapeDefinition::setHipV(float hipV)
{
	if (!isValidBendV(hipV))
		return false;

	if (m_hipV != hipV)
	{
		m_hipV= hipV;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_hipVPropertyId));
	}
	return true;
}

bool SurfaceShapeDefinition::setKneeV(float kneeV)
{
	if (!isValidBendV(kneeV))
		return false;

	if (m_kneeV != kneeV)
	{
		m_kneeV= kneeV;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_kneeVPropertyId));
	}
	return true;
}

bool SurfaceShapeDefinition::setAlphaCutoff(float alphaCutoff)
{
	if (!isValidAlphaCutoff(alphaCutoff))
		return false;

	if (m_alphaCutoff != alphaCutoff)
	{
		m_alphaCutoff= alphaCutoff;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_alphaCutoffPropertyId));
	}
	return true;
}

void SurfaceShapeDefinition::setTextureSourceId(MikanTextureSourceID textureSourceId)
{
	if (m_textureSourceId != textureSourceId)
	{
		m_textureSourceId= textureSourceId;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_textureSourceIdPropertyId));
	}
}

void SurfaceShapeDefinition::getOrderedCrop(MikanVector2f& outCropMin, MikanVector2f& outCropMax) const
{
	outCropMin= {std::min(m_cropMin.x, m_cropMax.x), std::min(m_cropMin.y, m_cropMax.y)};
	outCropMax= {std::max(m_cropMin.x, m_cropMax.x), std::max(m_cropMin.y, m_cropMax.y)};
}

bool SurfaceShapeDefinition::isValidCropCorner(const MikanVector2f& cropCorner)
{
	return isInUnitRange(cropCorner.x) && isInUnitRange(cropCorner.y);
}

bool SurfaceShapeDefinition::isValidHeight(float height) { return std::isfinite(height) && height > 0.f; }

bool SurfaceShapeDefinition::isValidProfile(const std::vector<SurfaceProfileAnchor>& profile)
{
	for (const SurfaceProfileAnchor& anchor : profile)
	{
		if (!isFiniteVector(anchor.position) || !isFiniteVector(anchor.handleIn) || !isFiniteVector(anchor.handleOut)
			|| anchor.handleMode < eSurfaceProfileHandleMode::corner
			|| anchor.handleMode >= eSurfaceProfileHandleMode::COUNT)
			return false;
	}

	return true;
}

bool SurfaceShapeDefinition::isValidBendV(float bendV) { return std::isfinite(bendV) && bendV > 0.f && bendV < 1.f; }

bool SurfaceShapeDefinition::isValidAlphaCutoff(float alphaCutoff) { return isInUnitRange(alphaCutoff); }

configuru::Config SurfaceShapeDefinition::writeProfileToJSON(const std::vector<SurfaceProfileAnchor>& profile)
{
	configuru::Config anchors= configuru::Config::array();
	for (const SurfaceProfileAnchor& anchor : profile)
	{
		// A corner anchor is its position alone
		configuru::Config entry= configuru::Config::object();
		entry[k_profilePositionKey]= writeProfileVector(anchor.position);
		if (anchor.bHasHandleIn)
			entry[k_profileHandleInKey]= writeProfileVector(anchor.handleIn);
		if (anchor.bHasHandleOut)
			entry[k_profileHandleOutKey]= writeProfileVector(anchor.handleOut);
		if (anchor.handleMode != eSurfaceProfileHandleMode::corner)
			entry[k_profileHandleModeKey]= k_profileHandleModeNames[(int)anchor.handleMode];
		anchors.push_back(entry);
	}

	return anchors;
}

bool SurfaceShapeDefinition::readProfileFromJSON(const configuru::Config& pt,
												 std::vector<SurfaceProfileAnchor>& outProfile)
{
	outProfile.clear();

	if (!pt.is_array())
		return false;

	// An entry with no handle keys is a corner anchor, and keys the form does not name, as a point
	// profile's radius, are passed over
	for (const configuru::Config& entry : pt.as_array())
	{
		SurfaceProfileAnchor anchor;
		if (!entry.is_object() || !entry.has_key(k_profilePositionKey)
			|| !readProfileVector(entry, k_profilePositionKey, anchor.position))
			return false;

		if (entry.has_key(k_profileHandleInKey))
		{
			if (!readProfileVector(entry, k_profileHandleInKey, anchor.handleIn))
				return false;
			anchor.bHasHandleIn= true;
		}

		if (entry.has_key(k_profileHandleOutKey))
		{
			if (!readProfileVector(entry, k_profileHandleOutKey, anchor.handleOut))
				return false;
			anchor.bHasHandleOut= true;
		}

		if (entry.has_key(k_profileHandleModeKey))
		{
			if (!entry[k_profileHandleModeKey].is_string())
				return false;

			const std::string modeName= entry[k_profileHandleModeKey].as_string();
			int modeIndex= 0;
			while (modeIndex < (int)eSurfaceProfileHandleMode::COUNT && modeName != k_profileHandleModeNames[modeIndex])
				++modeIndex;
			if (modeIndex == (int)eSurfaceProfileHandleMode::COUNT)
				return false;
			anchor.handleMode= (eSurfaceProfileHandleMode)modeIndex;
		}

		outProfile.push_back(anchor);
	}

	return isValidProfile(outProfile);
}

// -- SurfaceShapeComponent ------
SurfaceShapeComponent::SurfaceShapeComponent(MikanObjectWeakPtr owner)
	: ShapeComponent(owner)
{
}

bool SurfaceShapeComponent::MeshInputs::operator==(const MeshInputs& other) const
{
	return pixelWidth == other.pixelWidth && pixelHeight == other.pixelHeight && sameVector2f(cropMin, other.cropMin)
		   && sameVector2f(cropMax, other.cropMax) && height == other.height && sameProfile(profile, other.profile)
		   && hipV == other.hipV && kneeV == other.kneeV;
}

// -- IEntityAccessor ----
Serialization::StructTypeHandle SurfaceShapeComponent::getClientAPIValuesStructType() const
{
	return &MikanSurfaceShapeComponentValues::staticGetArchetype();
}

void SurfaceShapeComponent::update(float deltaSeconds)
{
	ShapeComponent::update(deltaSeconds);

	eSurfaceShapeStatus status= eSurfaceShapeStatus::noShapeGraph;
	uint32_t pixelWidth= 0;
	uint32_t pixelHeight= 0;
	resolvePictureState(status, pixelWidth, pixelHeight, m_pictureTexture);

	applyPictureState(status, pixelWidth, pixelHeight);
}

void SurfaceShapeComponent::dispose()
{
	// The mesh and collider components belong to the object, which disposes them after this one
	m_colliderComponent= nullptr;
	m_meshComponent= nullptr;
	m_meshInstance= nullptr;
	m_pictureTexture= nullptr;
	m_bMeshShown= false;

	ShapeComponent::dispose();
}

void SurfaceShapeComponent::resolvePictureState(eSurfaceShapeStatus& outStatus, uint32_t& outPixelWidth,
												uint32_t& outPixelHeight, IMkTexturePtr& outTexture) const
{
	outPixelWidth= 0;
	outPixelHeight= 0;
	outTexture= nullptr;

	SurfaceTextureBinding binding;
	if (!findTextureBinding(getActiveShapeNodeGraph(), binding, outStatus))
		return;

	TextureSourceComponentPtr textureSource= binding.textureSource;
	IMkTexturePtr texture=
		textureSource->getClientColorSourceTexture(INVALID_MIKAN_ID, eTextureSourceColorType::colorRGBA);
	if (texture && texture->getTextureWidth() > 0 && texture->getTextureHeight() > 0)
	{
		outStatus= eSurfaceShapeStatus::visible;
		outPixelWidth= texture->getTextureWidth();
		outPixelHeight= texture->getTextureHeight();
		outTexture= texture;
		return;
	}

	outStatus= std::dynamic_pointer_cast<SpoutTextureSourceComponent>(textureSource) ? eSurfaceShapeStatus::senderAbsent
																					 : eSurfaceShapeStatus::noPicture;
}

void SurfaceShapeComponent::applyPictureState(eSurfaceShapeStatus status, uint32_t pixelWidth, uint32_t pixelHeight)
{
	if (status == eSurfaceShapeStatus::visible && (pixelWidth == 0 || pixelHeight == 0))
		status= eSurfaceShapeStatus::noPicture;

	m_status= status;
	if (status != eSurfaceShapeStatus::visible)
	{
		hideSurfaceMesh();
		return;
	}

	m_lastPixelWidth= pixelWidth;
	m_lastPixelHeight= pixelHeight;

	MeshInputs inputs= makeMeshInputs();
	if (inputs.cropMin.x >= inputs.cropMax.x || inputs.cropMin.y >= inputs.cropMax.y)
	{
		m_status= eSurfaceShapeStatus::emptyCrop;
		hideSurfaceMesh();
		return;
	}

	if (!m_bHasMeshData || !(inputs == m_meshInputs))
	{
		hideSurfaceMesh();
		m_meshInstance= nullptr;

		m_meshData= buildMeshData(inputs);
		m_meshInputs= inputs;
		m_bHasMeshData= true;
		++m_meshBuildCount;
	}

	showSurfaceMesh();
}

const char* SurfaceShapeComponent::getSurfaceStatusLocKey(eSurfaceShapeStatus status)
{
	switch (status)
	{
	case eSurfaceShapeStatus::visible:
		return "surfaceShape.statusVisible";
	case eSurfaceShapeStatus::noShapeGraph:
		return "surfaceShape.statusNoShapeGraph";
	case eSurfaceShapeStatus::noTextureSourceBinding:
		return "surfaceShape.statusNoTextureSource";
	case eSurfaceShapeStatus::noTextureSourcePicked:
		return "surfaceShape.statusNoTextureSourcePicked";
	case eSurfaceShapeStatus::senderAbsent:
		return "surfaceShape.statusSenderAbsent";
	case eSurfaceShapeStatus::emptyCrop:
		return "surfaceShape.statusEmptyCrop";
	case eSurfaceShapeStatus::noPicture:
	default:
		return "surfaceShape.statusNoPicture";
	}
}

SurfaceProfileMeshData SurfaceShapeComponent::buildMeshData(const MeshInputs& inputs)
{
	const glm::vec2 cropMin(inputs.cropMin.x, inputs.cropMin.y);
	const glm::vec2 cropMax(inputs.cropMax.x, inputs.cropMax.y);
	const float width= computeSurfaceWidth(inputs.height, inputs.pixelWidth, inputs.pixelHeight, cropMin, cropMax);
	return buildSurfaceProfileMesh(inputs.profile, width, cropMin, cropMax, inputs.hipV, inputs.kneeV, inputs.height);
}

bool SurfaceShapeComponent::getExportMeshData(SurfaceProfileMeshData& outMeshData) const
{
	if (m_status == eSurfaceShapeStatus::visible && m_bHasMeshData)
	{
		outMeshData= m_meshData;
		return true;
	}

	// A surface waiting for its picture is still in the scene, at the size it last had
	const bool bWaitingForPicture=
		m_status == eSurfaceShapeStatus::senderAbsent || m_status == eSurfaceShapeStatus::noPicture;
	if (!bWaitingForPicture || m_lastPixelWidth == 0 || m_lastPixelHeight == 0)
		return false;

	const MeshInputs inputs= makeMeshInputs();
	if (inputs.cropMin.x >= inputs.cropMax.x || inputs.cropMin.y >= inputs.cropMax.y)
		return false;

	outMeshData= buildMeshData(inputs);
	return !outMeshData.indices.empty();
}

SurfaceShapeComponent::MeshInputs SurfaceShapeComponent::makeMeshInputs() const
{
	const SurfaceShapeDefinitionPtr definition= getSurfaceShapeDefinition();

	MeshInputs inputs;
	inputs.pixelWidth= m_lastPixelWidth;
	inputs.pixelHeight= m_lastPixelHeight;
	// The corners are set independently, so the mesh orders them per axis
	definition->getOrderedCrop(inputs.cropMin, inputs.cropMax);
	inputs.height= definition->getHeight();
	inputs.profile= definition->getProfile();
	inputs.hipV= definition->getHipV();
	inputs.kneeV= definition->getKneeV();
	return inputs;
}

void SurfaceShapeComponent::showSurfaceMesh()
{
	if (m_bMeshShown || m_meshData.indices.empty())
		return;

	// Retried each frame until the mesh exists, since the graphics context can arrive after the picture
	MikanObjectPtr ownerObject= getOwnerObject();
	if (!ownerObject)
		return;

	if (!m_meshInstance)
		m_meshInstance= createSurfaceMeshInstance();
	if (!m_meshInstance)
		return;

	// Made once and kept, emptied while hidden, so a picture that comes and goes adds no components
	if (!m_meshComponent)
	{
		ShapeComponentPtr selfPtr= getSelfPtr<ShapeComponent>();

		// The size is in the vertices, so the mesh sits at the shape's own transform
		m_meshComponent= ownerObject->addComponent<StaticMeshComponent>();
		m_meshComponent->setName("surface_mesh");
		m_meshComponent->attachToComponent(selfPtr);

		// The collider follows the mesh component's mesh changes, so it stays linked while hidden
		m_colliderComponent= ownerObject->addComponent<MeshColliderComponent>();
		m_colliderComponent->setName("surface_mesh");
		m_colliderComponent->attachToComponent(selfPtr);
		m_colliderComponent->setStaticMeshComponent(m_meshComponent);
	}

	m_meshComponent->setStaticMesh(m_meshInstance);
	m_bMeshShown= true;
}

void SurfaceShapeComponent::hideSurfaceMesh()
{
	m_bMeshShown= false;

	// The collider rebuilds from no mesh, leaving nothing to hit
	if (m_meshComponent)
		m_meshComponent->setStaticMesh(nullptr);
}

IMkStaticMeshInstancePtr SurfaceShapeComponent::createSurfaceMeshInstance() const
{
	IEditorWindow* ownerWindow= getOwnerEditorWindow();
	if (!ownerWindow)
		return nullptr;

	IMkGraphicsContextPtr graphicsContext= ownerWindow->getGraphicsContext();
	if (!graphicsContext)
		return nullptr;

	MkMaterialConstPtr material= graphicsContext->getShaderCache()->getMaterialByName(INTERNAL_MATERIAL_PT_TEXTURED);
	if (!material)
		return nullptr;

	// Vertex layout: position (xyz) + texcoord (uv)
	struct PTVertex
	{
		float x, y, z, u, v;
	};

	const size_t vertexCount= m_meshData.positions.size();
	const size_t indexCount= m_meshData.indices.size();

	// The mesh owns both buffers and keeps them, since the mesh collider builds its kd-tree from them
	uint8_t* vertexBytes= new uint8_t[vertexCount * sizeof(PTVertex)];
	for (size_t index= 0; index < vertexCount; ++index)
	{
		const glm::vec3& position= m_meshData.positions[index];
		const glm::vec2& uv= m_meshData.uvs[index];
		const PTVertex vertex= {position.x, position.y, position.z, uv.x, uv.y};
		std::memcpy(vertexBytes + index * sizeof(PTVertex), &vertex, sizeof(PTVertex));
	}

	uint8_t* indexBytes= new uint8_t[indexCount * sizeof(uint32_t)];
	std::memcpy(indexBytes, m_meshData.indices.data(), indexCount * sizeof(uint32_t));

	IMkTriangulatedMeshPtr mesh= createMkTriangulatedMesh(
		graphicsContext.get(), "surface_shape", vertexBytes, sizeof(PTVertex), static_cast<uint32_t>(vertexCount),
		indexBytes, sizeof(uint32_t), static_cast<uint32_t>(indexCount / 3), true);
	if (!mesh)
		return nullptr;

	mesh->setMaterial(material);
	if (!mesh->createResources())
	{
		MIKAN_LOG_ERROR("SurfaceShapeComponent") << "Failed to create the GPU mesh of " << getName();
		return nullptr;
	}

	IMkStaticMeshInstancePtr meshInstance= createMkStaticMeshInstance("surface_shape", mesh);
	meshInstance->setVisible(true);
	return meshInstance;
}

bool SurfaceShapeComponent::getShapeAlphaCutoff(float& outAlphaCutoff) const
{
	outAlphaCutoff= getSurfaceShapeDefinition()->getAlphaCutoff();
	return true;
}

bool SurfaceShapeComponent::resolveTextureBinding(const TextureSourceComponentPtr& ownSource, bool bHasShapeGraph,
												  const std::vector<ShapeDrawBinding>& bindings,
												  SurfaceTextureBinding& outBinding, eSurfaceShapeStatus& outStatus)
{
	outBinding= SurfaceTextureBinding();
	if (!bHasShapeGraph)
	{
		outStatus= eSurfaceShapeStatus::noShapeGraph;
		return false;
	}

	if (bindings.size() != 1 || bindings.front().textures.size() != 1
		|| !bindings.front().textures.front().bFedByTextureSourceNode)
	{
		outStatus= eSurfaceShapeStatus::noTextureSourceBinding;
		return false;
	}

	const ShapeDrawBinding& drawBinding= bindings.front();
	const ShapeDrawTextureBinding& textureBinding= drawBinding.textures.front();
	outBinding.textureSource= ownSource ? ownSource : textureBinding.textureSource;
	if (!outBinding.textureSource)
	{
		outStatus= eSurfaceShapeStatus::noTextureSourcePicked;
		return false;
	}

	outBinding.materialName= drawBinding.materialName;
	outBinding.samplerName= textureBinding.uniformName;
	outBinding.bOwnSource= ownSource != nullptr;
	outStatus= eSurfaceShapeStatus::visible;
	return true;
}

bool SurfaceShapeComponent::findTextureBinding(ShapeNodeGraphPtr shapeGraph, SurfaceTextureBinding& outBinding,
											   eSurfaceShapeStatus& outStatus) const
{
	std::vector<ShapeDrawBinding> bindings;
	if (shapeGraph)
		shapeGraph->gatherDrawBindings(bindings);

	return resolveTextureBinding(getOwnTextureSource(), shapeGraph != nullptr, bindings, outBinding, outStatus);
}

TextureSourceComponentPtr SurfaceShapeComponent::getOwnTextureSource() const
{
	const MikanTextureSourceID textureSourceId= getSurfaceShapeDefinition()->getTextureSourceId();
	if (textureSourceId == INVALID_MIKAN_ID)
		return TextureSourceComponentPtr();

	// A component with no owner object, as in a test, has no project to look the source up in
	MikanObjectPtr ownerObject= getOwnerObject();
	MikanObjectSystemPtr ownerSystem= ownerObject ? ownerObject->getOwnerSystem() : MikanObjectSystemPtr();
	ProjectManagerPtr projectManager= ownerSystem ? ownerSystem->getOwnerProjectManager() : ProjectManagerPtr();
	return projectManager ? TextureSourceQueries::getTextureSourceById(projectManager, textureSourceId)
						  : TextureSourceComponentPtr();
}

TextureSourceComponentPtr SurfaceShapeComponent::getShapeTextureSource() const
{
	SurfaceTextureBinding binding;
	eSurfaceShapeStatus status;
	return findTextureBinding(getActiveShapeNodeGraph(), binding, status) ? binding.textureSource
																		  : TextureSourceComponentPtr();
}

bool SurfaceShapeComponent::getShapeTextureOverride(const std::string& samplerName, IMkTexturePtr& outTexture) const
{
	SurfaceTextureBinding binding;
	eSurfaceShapeStatus status;
	if (!findTextureBinding(getActiveShapeNodeGraph(), binding, status) || !binding.bOwnSource
		|| binding.samplerName != samplerName)
		return false;

	outTexture=
		binding.textureSource->getClientColorSourceTexture(INVALID_MIKAN_ID, eTextureSourceColorType::colorRGBA);
	return true;
}

void SurfaceShapeComponent::customRender(IMkGraphicsContext* graphicsContext, MikanCameraPtr viewportCamera) const
{
	const SurfaceShapeDefinitionPtr definition= getSurfaceShapeDefinition();
	const glm::mat4 xform= getWorldTransform();

	glm::vec3 color= Colors::DarkGray;
	MikanObjectPtr ownerObject= getOwnerObject();
	SelectionComponentPtr selectionComponent=
		ownerObject ? ownerObject->getComponentOfType<SelectionComponent>() : SelectionComponentPtr();
	if (selectionComponent)
	{
		if (selectionComponent->getIsSelected())
			color= Colors::Yellow;
		else if (selectionComponent->getIsHovered())
			color= Colors::LightGray;
	}

	// The profile's center line
	const std::vector<glm::vec3> line= buildSurfaceProfileLocalLine(definition->getProfile(), definition->getHeight());
	for (size_t index= 1; index < line.size(); ++index)
	{
		drawSegment(graphicsContext, xform, line[index - 1], line[index], color);
	}

	// The mesh outline: the two side edges down the strip rows, and the top and bottom rows
	if (m_bMeshShown)
	{
		const std::vector<glm::vec3>& positions= m_meshData.positions;
		const size_t rowCount= positions.size() / 2;
		for (size_t row= 1; row < rowCount; ++row)
		{
			drawSegment(graphicsContext, xform, positions[2 * (row - 1)], positions[2 * row], color);
			drawSegment(graphicsContext, xform, positions[2 * (row - 1) + 1], positions[2 * row + 1], color);
		}
		if (rowCount > 0)
		{
			drawSegment(graphicsContext, xform, positions[0], positions[1], color);
			drawSegment(graphicsContext, xform, positions[2 * (rowCount - 1)], positions[2 * (rowCount - 1) + 1],
						color);
		}
	}
}

// -- IPropertyInterface ----
void SurfaceShapeComponent::getPropertyDescriptors(std::vector<PropertyDescriptorConstPtr>& outDescriptors)
{
	ShapeComponent::getPropertyDescriptors(outDescriptors);

	// The panel draws it as a texture source picker, ahead of the status line that points at it
	outDescriptors.push_back(
		std::make_shared<PropertyDescriptor>(SurfaceShapeDefinition::k_textureSourceIdPropertyId, MikanVariantType::INT)
			->setDefaultValue(-1)
			->setUIHidden());
	outDescriptors.push_back(
		std::make_shared<PropertyDescriptor>(SurfaceShapeDefinition::k_cropMinPropertyId, MikanVariantType::VECTOR2F)
			->setDefaultValue(SurfaceShapeDefinition::k_defaultCropMin));
	outDescriptors.push_back(
		std::make_shared<PropertyDescriptor>(SurfaceShapeDefinition::k_cropMaxPropertyId, MikanVariantType::VECTOR2F)
			->setDefaultValue(SurfaceShapeDefinition::k_defaultCropMax));
	outDescriptors.push_back(
		std::make_shared<PropertyDescriptor>(SurfaceShapeDefinition::k_heightPropertyId, MikanVariantType::FLOAT)
			->setDefaultValue(SurfaceShapeDefinition::k_defaultHeight));
	outDescriptors.push_back(
		std::make_shared<PropertyDescriptor>(SurfaceShapeDefinition::k_hipVPropertyId, MikanVariantType::FLOAT)
			->setDefaultValue(SurfaceShapeDefinition::k_defaultHipV));
	outDescriptors.push_back(
		std::make_shared<PropertyDescriptor>(SurfaceShapeDefinition::k_kneeVPropertyId, MikanVariantType::FLOAT)
			->setDefaultValue(SurfaceShapeDefinition::k_defaultKneeV));
	outDescriptors.push_back(
		std::make_shared<PropertyDescriptor>(SurfaceShapeDefinition::k_alphaCutoffPropertyId, MikanVariantType::FLOAT)
			->setDefaultValue(SurfaceShapeDefinition::k_defaultAlphaCutoff));
	// The point list as JSON: the panel draws the points itself, and the string form is what undo re-applies.
	// The property contract carries no list of structs, so the profile stays off the wire.
	outDescriptors.push_back(
		std::make_shared<PropertyDescriptor>(SurfaceShapeDefinition::k_profilePropertyId, MikanVariantType::STRING)
			->setUIHidden()
			->setClientAPIHidden());
}

bool SurfaceShapeComponent::getPropertyValue(const std::string& propertyName, MikanVariant& outValue) const
{
	const auto def= getSurfaceShapeDefinition();

	if (propertyName == SurfaceShapeDefinition::k_cropMinPropertyId)
	{
		outValue= def->getCropMin();
		return true;
	}
	else if (propertyName == SurfaceShapeDefinition::k_cropMaxPropertyId)
	{
		outValue= def->getCropMax();
		return true;
	}
	else if (propertyName == SurfaceShapeDefinition::k_heightPropertyId)
	{
		outValue= def->getHeight();
		return true;
	}
	else if (propertyName == SurfaceShapeDefinition::k_profilePropertyId)
	{
		outValue= def->profileToJsonString();
		return true;
	}
	else if (propertyName == SurfaceShapeDefinition::k_hipVPropertyId)
	{
		outValue= def->getHipV();
		return true;
	}
	else if (propertyName == SurfaceShapeDefinition::k_kneeVPropertyId)
	{
		outValue= def->getKneeV();
		return true;
	}
	else if (propertyName == SurfaceShapeDefinition::k_alphaCutoffPropertyId)
	{
		outValue= def->getAlphaCutoff();
		return true;
	}
	else if (propertyName == SurfaceShapeDefinition::k_textureSourceIdPropertyId)
	{
		outValue= (int)def->getTextureSourceId();
		return true;
	}

	return ShapeComponent::getPropertyValue(propertyName, outValue);
}

bool SurfaceShapeComponent::setPropertyValue(const std::string& propertyName, const MikanVariant& inValue)
{
	const auto def= getSurfaceShapeDefinition();

	if (propertyName == SurfaceShapeDefinition::k_cropMinPropertyId)
	{
		return inValue.value_type == MikanVariantType::VECTOR2F && def->setCropMin(inValue.getVector2fValue());
	}
	else if (propertyName == SurfaceShapeDefinition::k_cropMaxPropertyId)
	{
		return inValue.value_type == MikanVariantType::VECTOR2F && def->setCropMax(inValue.getVector2fValue());
	}
	else if (propertyName == SurfaceShapeDefinition::k_heightPropertyId)
	{
		return inValue.value_type == MikanVariantType::FLOAT && def->setHeight(inValue.getFloatValue());
	}
	else if (propertyName == SurfaceShapeDefinition::k_profilePropertyId)
	{
		// Malformed text is refused without touching the profile
		return inValue.value_type == MikanVariantType::STRING && def->setProfileFromJsonString(inValue.getUtf8Value());
	}
	else if (propertyName == SurfaceShapeDefinition::k_hipVPropertyId)
	{
		return inValue.value_type == MikanVariantType::FLOAT && def->setHipV(inValue.getFloatValue());
	}
	else if (propertyName == SurfaceShapeDefinition::k_kneeVPropertyId)
	{
		return inValue.value_type == MikanVariantType::FLOAT && def->setKneeV(inValue.getFloatValue());
	}
	else if (propertyName == SurfaceShapeDefinition::k_alphaCutoffPropertyId)
	{
		return inValue.value_type == MikanVariantType::FLOAT && def->setAlphaCutoff(inValue.getFloatValue());
	}
	else if (propertyName == SurfaceShapeDefinition::k_textureSourceIdPropertyId)
	{
		if (inValue.value_type != MikanVariantType::INT)
			return false;

		def->setTextureSourceId((MikanTextureSourceID)inValue.getIntValue());
		return true;
	}

	return ShapeComponent::setPropertyValue(propertyName, inValue);
}

// -- Lua Binding ----
void SurfaceShapeComponent::bindLuaFunctions(lua_State* L)
{
	luabridge::getGlobalNamespace(L)
		.deriveClass<SurfaceShapeComponent, ShapeComponent>(SurfaceShapeComponent::k_componentClassName.c_str())
		.addProperty(
			"height", [](SurfaceShapeComponent* component) -> float
			{ return component->getSurfaceShapeDefinition()->getHeight(); },
			[](SurfaceShapeComponent* component, float value)
			{ component->getSurfaceShapeDefinition()->setHeight(value); })
		.addProperty(
			"hipV",
			[](SurfaceShapeComponent* component) -> float { return component->getSurfaceShapeDefinition()->getHipV(); },
			[](SurfaceShapeComponent* component, float value)
			{ component->getSurfaceShapeDefinition()->setHipV(value); })
		.addProperty(
			"kneeV", [](SurfaceShapeComponent* component) -> float
			{ return component->getSurfaceShapeDefinition()->getKneeV(); },
			[](SurfaceShapeComponent* component, float value)
			{ component->getSurfaceShapeDefinition()->setKneeV(value); })
		.addProperty(
			"alphaCutoff", [](SurfaceShapeComponent* component) -> float
			{ return component->getSurfaceShapeDefinition()->getAlphaCutoff(); },
			[](SurfaceShapeComponent* component, float value)
			{ component->getSurfaceShapeDefinition()->setAlphaCutoff(value); })
		.addProperty(
			"textureSourceId", [](SurfaceShapeComponent* component) -> int
			{ return component->getSurfaceShapeDefinition()->getTextureSourceId(); },
			[](SurfaceShapeComponent* component, int value)
			{ component->getSurfaceShapeDefinition()->setTextureSourceId(value); })
		.addProperty("hasMesh", [](SurfaceShapeComponent* component) -> bool { return component->hasSurfaceMesh(); })
		.endClass();
}
