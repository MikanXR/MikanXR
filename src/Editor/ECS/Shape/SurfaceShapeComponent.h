// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "ComponentFwd.h"
#include "MikanMathTypes.h"
#include "MikanRendererFwd.h"
#include "MikanShapeTypes.h"
#include "MikanTypeFwd.h"
#include "MkRendererFwd.h"
#include "ObjectSystemConfigFwd.h"
#include "ShapeComponent.h"
#include "SurfaceProfileMesh.h"

#include <cstdint>
#include <string>
#include <vector>

struct ShapeDrawBinding;

class SurfaceShapeDefinition : public ShapeComponentDefinition
{
public:
	SurfaceShapeDefinition();
	SurfaceShapeDefinition(MikanShapeID shapeId);

	virtual configuru::Config writeToJSON() override;
	virtual void readFromJSON(const configuru::Config& pt) override;

	inline static const MikanVector2f k_defaultCropMin= {0.f, 0.f};
	inline static const MikanVector2f k_defaultCropMax= {1.f, 1.f};
	inline static const float k_defaultHeight= 1.6f;
	inline static const float k_defaultHipV= 0.5f;
	inline static const float k_defaultKneeV= 0.75f;
	inline static const float k_defaultAlphaCutoff= 0.5f;
	// The bundled shape graph a surface created in the outliner starts with: the picture drawn through the
	// cutout material, its texture source left for the user to pick
	inline static const std::string k_bundledShapeGraphPath= "shapes/surface_cutout.shapegraph";

	// Each setter refuses a value its rule does not allow, returning false and changing nothing

	// The crop's corners in the picture's UV space, v= 0 at the top, each component in [0, 1]. The two are set
	// independently, and the mesh orders them per axis.
	static const std::string k_cropMinPropertyId;
	const MikanVector2f& getCropMin() const { return m_cropMin; }
	bool setCropMin(const MikanVector2f& cropMin);

	static const std::string k_cropMaxPropertyId;
	const MikanVector2f& getCropMax() const { return m_cropMax; }
	bool setCropMax(const MikanVector2f& cropMax);
	// The crop with its corners ordered per axis, the rectangle the mesh samples
	void getOrderedCrop(MikanVector2f& outCropMin, MikanVector2f& outCropMax) const;

	// Meters, above 0
	static const std::string k_heightPropertyId;
	float getHeight() const { return m_height; }
	bool setHeight(float height);

	// The side profile's anchors, top first, as SurfaceProfileMesh.h describes them. Fewer than two is the flat
	// strip.
	static const std::string k_profilePropertyId;
	const std::vector<SurfaceProfileAnchor>& getProfile() const { return m_profile; }
	bool setProfile(const std::vector<SurfaceProfileAnchor>& profile);
	// The profile as single line JSON, the form the property carries and undo re-applies
	std::string profileToJsonString() const;
	bool setProfileFromJsonString(const std::string& jsonText);

	// How far down the crop the first and the second bends sit, each in (0, 1)
	static const std::string k_hipVPropertyId;
	float getHipV() const { return m_hipV; }
	bool setHipV(float hipV);

	static const std::string k_kneeVPropertyId;
	float getKneeV() const { return m_kneeV; }
	bool setKneeV(float kneeV);

	// The picture alpha below which a pixel is cut out, in [0, 1]
	static const std::string k_alphaCutoffPropertyId;
	float getAlphaCutoff() const { return m_alphaCutoff; }
	bool setAlphaCutoff(float alphaCutoff);

	// The texture source the surface shows in place of the one its graph's texture source node picks, -1 for none
	static const std::string k_textureSourceIdPropertyId;
	MikanTextureSourceID getTextureSourceId() const { return m_textureSourceId; }
	void setTextureSourceId(MikanTextureSourceID textureSourceId);

	static bool isValidCropCorner(const MikanVector2f& cropCorner);
	static bool isValidHeight(float height);
	static bool isValidProfile(const std::vector<SurfaceProfileAnchor>& profile);
	static bool isValidBendV(float bendV);
	static bool isValidAlphaCutoff(float alphaCutoff);

	static configuru::Config writeProfileToJSON(const std::vector<SurfaceProfileAnchor>& profile);
	// False when the JSON is not a list of anchors or an anchor breaks the profile's rule
	static bool readProfileFromJSON(const configuru::Config& pt, std::vector<SurfaceProfileAnchor>& outProfile);

protected:
	MikanVector2f m_cropMin= k_defaultCropMin;
	MikanVector2f m_cropMax= k_defaultCropMax;
	float m_height= k_defaultHeight;
	std::vector<SurfaceProfileAnchor> m_profile;
	float m_hipV= k_defaultHipV;
	float m_kneeV= k_defaultKneeV;
	float m_alphaCutoff= k_defaultAlphaCutoff;
	MikanTextureSourceID m_textureSourceId= INVALID_MIKAN_ID;
};

// Why a surface shows its mesh or not
enum class eSurfaceShapeStatus : int
{
	visible,
	noShapeGraph,
	noTextureSourceBinding,
	noTextureSourcePicked,
	senderAbsent,
	noPicture,
	emptyCrop,

	COUNT
};

// What a surface draws: the material and sampler of its graph's one texture pin, and the texture source that pin
// shows
struct SurfaceTextureBinding
{
	TextureSourceComponentPtr textureSource;
	std::string materialName;
	std::string samplerName;
	// Whether the source is the surface's own rather than the one the graph's texture source node picks
	bool bOwnSource= false;
};

class SurfaceShapeComponent : public ShapeComponent
{
public:
	SurfaceShapeComponent(MikanObjectWeakPtr owner);

	inline SurfaceShapeDefinitionPtr getSurfaceShapeDefinition() const
	{
		return std::static_pointer_cast<SurfaceShapeDefinition>(m_definition);
	}

	inline static const std::string k_componentClassName= "SurfaceShapeComponent";
	virtual std::string getComponentClassName() const override { return k_componentClassName; }

	virtual void update(float deltaSeconds) override;
	virtual void dispose() override;
	virtual void customRender(IMkGraphicsContext* graphicsContext, MikanCameraPtr viewportCamera) const override;

	// -- ShapeComponent ----
	virtual bool getShapeAlphaCutoff(float& outAlphaCutoff) const override;
	virtual TextureSourceComponentPtr getShapeTextureSource() const override;
	virtual bool getShapeTextureOverride(const std::string& samplerName, IMkTexturePtr& outTexture) const override;

	// The rule every reader of a surface's picture follows. The graph must be one draw node with one connected texture
	// pin fed by a texture source node. That pin shows the surface's own texture source when it has one, else the
	// source the node picks. False with the status that hides the surface otherwise: noShapeGraph with no graph,
	// noTextureSourceBinding for any other graph, noTextureSourcePicked with neither source.
	static bool resolveTextureBinding(const TextureSourceComponentPtr& ownSource, bool bHasShapeGraph,
									  const std::vector<ShapeDrawBinding>& bindings, SurfaceTextureBinding& outBinding,
									  eSurfaceShapeStatus& outStatus);
	// The rule over the given graph, the active one for the live surface or the saved one for a recording
	bool findTextureBinding(ShapeNodeGraphPtr shapeGraph, SurfaceTextureBinding& outBinding,
							eSurfaceShapeStatus& outStatus) const;
	// The texture source the definition names, null with none set or when it names no texture source of the project
	TextureSourceComponentPtr getOwnTextureSource() const;

	// Applies the picture state update() resolves from the shape graph each frame. While the status is not visible
	// the surface has no mesh, so it is neither drawn nor picked. A visible status with a pixel size rebuilds the
	// mesh when the size or a mesh property differs from the last build, and only then.
	void applyPictureState(eSurfaceShapeStatus status, uint32_t pixelWidth, uint32_t pixelHeight);

	eSurfaceShapeStatus getSurfaceStatus() const { return m_status; }
	// The localization key of the status line the panel shows
	static const char* getSurfaceStatusLocKey(eSurfaceShapeStatus status);

	// The picture's size the mesh was last built for, kept while the picture is absent. 0 when never known.
	uint32_t getLastPixelWidth() const { return m_lastPixelWidth; }
	uint32_t getLastPixelHeight() const { return m_lastPixelHeight; }
	// The bound texture source's picture as of the last update, null while it has none
	IMkTexturePtr getSurfacePictureTexture() const { return m_pictureTexture; }

	// True only while the drawn mesh exists, which needs an owner object and a graphics context
	bool hasSurfaceMesh() const { return m_bMeshShown; }
	const SurfaceProfileMeshData& getSurfaceMeshData() const { return m_meshData; }
	// The mesh a recording carries: the one shown, else while the picture is away the one the last known picture size
	// and the current properties build. False when the surface shows nothing and no picture size was ever known.
	bool getExportMeshData(SurfaceProfileMeshData& outMeshData) const;
	int getSurfaceMeshBuildCount() const { return m_meshBuildCount; }
	// The drawn mesh, null while the surface is hidden or has no graphics context
	StaticMeshComponentPtr getSurfaceMeshComponent() const
	{
		return m_bMeshShown ? m_meshComponent : StaticMeshComponentPtr();
	}

	// -- IEntityAccessor ----
	virtual Serialization::StructTypeHandle getClientAPIValuesStructType() const override;

	// -- IPropertyInterface ----
	static void getPropertyDescriptors(std::vector<PropertyDescriptorConstPtr>& outDescriptors);
	virtual bool getPropertyValue(const std::string& propertyName, MikanVariant& outValue) const override;
	virtual bool setPropertyValue(const std::string& propertyName, const MikanVariant& inValue) override;

	// -- IFunctionInterface ----
	static void getFunctionDescriptors(std::vector<FunctionDescriptorConstPtr>& outDescriptors)
	{
		ShapeComponent::getFunctionDescriptors(outDescriptors);
	}

	// -- Lua Binding ----
	static void bindLuaFunctions(struct lua_State* L);

protected:
	struct MeshInputs
	{
		uint32_t pixelWidth= 0;
		uint32_t pixelHeight= 0;
		MikanVector2f cropMin= {0.f, 0.f};
		MikanVector2f cropMax= {0.f, 0.f};
		float height= 0.f;
		std::vector<SurfaceProfileAnchor> profile;
		float hipV= 0.f;
		float kneeV= 0.f;

		bool operator==(const MeshInputs& other) const;
	};

	void resolvePictureState(eSurfaceShapeStatus& outStatus, uint32_t& outPixelWidth, uint32_t& outPixelHeight,
							 IMkTexturePtr& outTexture) const;
	MeshInputs makeMeshInputs() const;
	static SurfaceProfileMeshData buildMeshData(const MeshInputs& inputs);
	void showSurfaceMesh();
	void hideSurfaceMesh();
	IMkStaticMeshInstancePtr createSurfaceMeshInstance() const;

	eSurfaceShapeStatus m_status= eSurfaceShapeStatus::noShapeGraph;
	IMkTexturePtr m_pictureTexture;
	uint32_t m_lastPixelWidth= 0;
	uint32_t m_lastPixelHeight= 0;

	SurfaceProfileMeshData m_meshData;
	MeshInputs m_meshInputs;
	bool m_bHasMeshData= false;
	bool m_bMeshShown= false;
	int m_meshBuildCount= 0;

	// The GPU mesh of the last build, kept while hidden so the surface returns without rebuilding
	IMkStaticMeshInstancePtr m_meshInstance;
	StaticMeshComponentPtr m_meshComponent;
	MeshColliderComponentPtr m_colliderComponent;
};
