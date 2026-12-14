#include "SurfaceShapeComponentTests.h"
#include "unit_test.h"

#include "AutomationVariantText.h"
#include "IMkShader.h"
#include "IMkStaticMeshInstance.h"
#include "Nodes/DrawShapeMeshNode.h"
#include "MikanVariantTypes.h"
#include "MulticastDelegate.h"
#include "ProjectConfig.h"
#include "QuadShapeComponent.h"
#include "StaticMeshComponent.h"
#include "StaticMeshKdTree.h"
#include "SurfaceShapeComponent.h"
#include "SurfaceShapeSystem.h"
#include "TextureSourceComponent.h"

#include "Graphs/NodeEvaluator.h"
#include "Graphs/ShapeNodeGraph.h"
#include "Nodes/TextureSourceNode.h"
#include "NodeEditorState.h"
#include "Pins/TexturePin.h"

#include <configuru.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace SurfaceShapeComponentTestsInternal
{
bool isNear(float a, float b) { return std::abs(a - b) <= 1.0e-5f; }

bool isNear(const glm::vec2& a, const glm::vec2& b) { return isNear(a.x, b.x) && isNear(a.y, b.y); }

// Corner anchors at `positions`, with no handles
std::vector<SurfaceProfileAnchor> makeProfile(const std::vector<glm::vec2>& positions)
{
	std::vector<SurfaceProfileAnchor> profile;
	for (const glm::vec2& position : positions)
	{
		SurfaceProfileAnchor anchor= {};
		anchor.position= position;
		profile.push_back(anchor);
	}
	return profile;
}

// Gives the anchor at `index` both handles in `mode`
void setHandles(std::vector<SurfaceProfileAnchor>& profile, size_t index, const glm::vec2& handleIn,
				const glm::vec2& handleOut, eSurfaceProfileHandleMode mode)
{
	profile[index].handleIn= handleIn;
	profile[index].handleOut= handleOut;
	profile[index].bHasHandleIn= true;
	profile[index].bHasHandleOut= true;
	profile[index].handleMode= mode;
}

bool sameProfile(const std::vector<SurfaceProfileAnchor>& a, const std::vector<SurfaceProfileAnchor>& b)
{
	if (a.size() != b.size())
		return false;

	for (size_t index= 0; index < a.size(); ++index)
	{
		if (!isNear(a[index].position, b[index].position) || a[index].bHasHandleIn != b[index].bHasHandleIn
			|| a[index].bHasHandleOut != b[index].bHasHandleOut || a[index].handleMode != b[index].handleMode
			|| (a[index].bHasHandleIn && !isNear(a[index].handleIn, b[index].handleIn))
			|| (a[index].bHasHandleOut && !isNear(a[index].handleOut, b[index].handleOut)))
			return false;
	}
	return true;
}

// Collects the names a definition notifies
class NotificationRecorder
{
public:
	void onPropertyChanged(CommonConfigPtr configPtr, const ConfigPropertyChangeSet& changedPropertySet)
	{
		for (const std::string& name : changedPropertySet.getSet())
		{
			notifiedNames.insert(name);
		}
	}

	std::set<std::string> notifiedNames;
};

// Whether the component would show a mesh: a visible status with built mesh data. A component with no owner
// object never creates the drawn mesh, so hasSurfaceMesh() stays false here and the live drive covers it.
bool hasMeshToShow(const SurfaceShapeComponent& component)
{
	return component.getSurfaceStatus() == eSurfaceShapeStatus::visible
		   && !component.getSurfaceMeshData().indices.empty();
}

// A shader that records the float uniforms set on it, standing in for a compiled program, which needs GL
class RecordingShader : public IMkShader
{
public:
	virtual IMkVertexDefinitionConstPtr getVertexDefinition() const override { return nullptr; }
	virtual IMkShaderCodeConstPtr getProgramCode() const override { return nullptr; }
	virtual IMkShaderCodePtr getProgramCodeMutable() override { return nullptr; }
	virtual bool getUniformSemantic(const std::string uniformName, eUniformSemantic& outSemantic) const override
	{
		return false;
	}
	virtual bool getUniformDataType(const std::string uniformName, eUniformDataType& outDataType) const override
	{
		return false;
	}
	virtual std::vector<std::string> getUniformNamesOfDataType(const eUniformDataType dataType) const override
	{
		return {};
	}
	virtual bool getFirstTextureUnitOfSemantic(eUniformSemantic semantic, int& outTextureUnit) const override
	{
		return false;
	}
	virtual bool getUniformTextureUnit(const std::string uniformName, int& outTextureUnit) const override
	{
		return false;
	}
	virtual MkShaderUniformIter getUniformBegin() const override { return m_uniforms.begin(); }
	virtual MkShaderUniformIter getUniformEnd() const override { return m_uniforms.end(); }
	virtual bool getFirstUniformNameOfSemantic(eUniformSemantic semantic, std::string& outUniformName) const override
	{
		return false;
	}

	virtual bool setMatrix4x4Uniform(const std::string uniformName, const glm::mat4& mat) override { return true; }
	virtual bool setIntUniform(const std::string uniformName, const int value) override { return true; }
	virtual bool setInt2Uniform(const std::string uniformName, const glm::ivec2& vec) override { return true; }
	virtual bool setInt3Uniform(const std::string uniformName, const glm::ivec3& vec) override { return true; }
	virtual bool setInt4Uniform(const std::string uniformName, const glm::ivec4& vec) override { return true; }
	virtual bool setFloatUniform(const std::string uniformName, const float value) override
	{
		floatUniforms[uniformName]= value;
		return true;
	}
	virtual bool setVector2Uniform(const std::string uniformName, const glm::vec2& vec) override { return true; }
	virtual bool setVector3Uniform(const std::string uniformName, const glm::vec3& vec) override { return true; }
	virtual bool setVector4Uniform(const std::string uniformName, const glm::vec4& vec) override { return true; }
	virtual bool setTextureUniform(const std::string uniformName) override { return true; }

	virtual bool compileProgram() override { return true; }
	virtual bool isProgramCompiled() const override { return true; }
	virtual const std::string& getCompileLog() const override { return m_compileLog; }
	virtual uint32_t getIMkShaderId() const override { return 0; }
	virtual void deleteProgram() override {}

	virtual bool bindProgram() const override { return true; }
	virtual void unbindProgram() const override {}

	std::map<std::string, float> floatUniforms;

private:
	MkShaderUniformMap m_uniforms;
	std::string m_compileLog;
};

// A mesh instance that only keeps its model matrix, standing in for a GPU mesh, which needs GL
class MatrixOnlyMeshInstance : public IMkStaticMeshInstance, public std::enable_shared_from_this<MatrixOnlyMeshInstance>
{
public:
	virtual IMkSceneRenderableConstPtr getConstSelfPointer() const override { return shared_from_this(); }
	virtual bool canCameraSee(IMkCameraConstPtr renderingCamera) const override { return true; }
	virtual bool getVisible() const override { return true; }
	virtual void setVisible(bool bNewVisible) override {}
	virtual const glm::mat4& getModelMatrix() const override { return m_modelMatrix; }
	virtual const glm::mat4& getNormalMatrix() const override { return m_modelMatrix; }
	virtual void setModelMatrix(const glm::mat4& mat) override { m_modelMatrix= mat; }
	virtual MkMaterialInstancePtr getMaterialInstance() const override { return nullptr; }
	virtual const MkMaterialInstanceConstPtr getMaterialInstanceConst() const override { return nullptr; }
	virtual void render() const override {}

	virtual const std::string& getName() const override { return m_name; }
	virtual void bindToScene(IMkScenePtr scene) override {}
	virtual void removeFromBoundScene() override {}
	virtual void setIsVisibleToCamera(const std::string& cameraName, bool bVisible) override {}
	virtual IMkMeshConstPtr getMesh() const override { return nullptr; }

private:
	std::string m_name= "matrix_only";
	glm::mat4 m_modelMatrix= glm::mat4(1.f);
};

std::shared_ptr<SurfaceShapeComponent> makeSurfaceComponent()
{
	auto component= std::make_shared<SurfaceShapeComponent>(MikanObjectWeakPtr());
	component->setDefinition(std::make_shared<SurfaceShapeDefinition>());
	return component;
}
} // namespace SurfaceShapeComponentTestsInternal

using namespace SurfaceShapeComponentTestsInternal;

bool surface_shape_test_defaults_and_round_trip()
{
	UNIT_TEST_BEGIN("a surface definition starts at its defaults and reads back what it wrote")
	SurfaceShapeDefinition defaults;
	success&= UNIT_TEST_CHECK(defaults.getCropMin().x == 0.f && defaults.getCropMin().y == 0.f);
	success&= UNIT_TEST_CHECK(defaults.getCropMax().x == 1.f && defaults.getCropMax().y == 1.f);
	success&= UNIT_TEST_CHECK(isNear(defaults.getHeight(), 1.6f));
	success&= UNIT_TEST_CHECK(defaults.getProfile().empty());
	success&= UNIT_TEST_CHECK(isNear(defaults.getHipV(), 0.5f));
	success&= UNIT_TEST_CHECK(isNear(defaults.getKneeV(), 0.75f));
	success&= UNIT_TEST_CHECK(isNear(defaults.getAlphaCutoff(), 0.5f));
	success&= UNIT_TEST_CHECK(defaults.getCastsShadow());
	success&= UNIT_TEST_CHECK(defaults.getTextureSourceId() == INVALID_MIKAN_ID);

	SurfaceShapeDefinition edited;
	success&= UNIT_TEST_CHECK(edited.setCropMin({0.1f, 0.2f}));
	success&= UNIT_TEST_CHECK(edited.setCropMax({0.6f, 0.9f}));
	success&= UNIT_TEST_CHECK(edited.setHeight(1.8f));
	std::vector<SurfaceProfileAnchor> profile=
		makeProfile({glm::vec2(0.f, 1.8f), glm::vec2(0.f, 0.7f), glm::vec2(0.3f, 0.6f)});
	setHandles(profile, 1, glm::vec2(0.f, 0.05f), glm::vec2(0.02f, -0.04f), eSurfaceProfileHandleMode::aligned);
	profile[2].handleIn= glm::vec2(-0.1f, 0.f);
	profile[2].bHasHandleIn= true;
	profile[2].handleMode= eSurfaceProfileHandleMode::free;
	success&= UNIT_TEST_CHECK(edited.setProfile(profile));
	success&= UNIT_TEST_CHECK(edited.setHipV(0.4f));
	success&= UNIT_TEST_CHECK(edited.setKneeV(0.8f));
	success&= UNIT_TEST_CHECK(edited.setAlphaCutoff(0.25f));
	edited.setCastsShadow(false);
	edited.setTextureSourceId(42);

	SurfaceShapeDefinition reloaded;
	reloaded.readFromJSON(edited.writeToJSON());
	success&= UNIT_TEST_CHECK(isNear(reloaded.getCropMin().x, 0.1f) && isNear(reloaded.getCropMin().y, 0.2f));
	success&= UNIT_TEST_CHECK(isNear(reloaded.getCropMax().x, 0.6f) && isNear(reloaded.getCropMax().y, 0.9f));
	success&= UNIT_TEST_CHECK(isNear(reloaded.getHeight(), 1.8f));
	success&= UNIT_TEST_CHECK(sameProfile(reloaded.getProfile(), profile));
	success&= UNIT_TEST_CHECK(isNear(reloaded.getHipV(), 0.4f));
	success&= UNIT_TEST_CHECK(isNear(reloaded.getKneeV(), 0.8f));
	success&= UNIT_TEST_CHECK(isNear(reloaded.getAlphaCutoff(), 0.25f));
	success&= UNIT_TEST_CHECK(!reloaded.getCastsShadow());
	success&= UNIT_TEST_CHECK(reloaded.getTextureSourceId() == 42);
	UNIT_TEST_COMPLETE()
}

bool surface_shape_test_validation()
{
	UNIT_TEST_BEGIN("a surface definition refuses values outside each property's rule and keeps the last good one")
	SurfaceShapeDefinition definition;
	success&= UNIT_TEST_CHECK(!definition.setCropMin({-0.1f, 0.f}));
	success&= UNIT_TEST_CHECK(!definition.setCropMax({1.25f, 1.f}));
	success&= UNIT_TEST_CHECK(definition.getCropMin().x == 0.f && definition.getCropMax().x == 1.f);
	success&= UNIT_TEST_CHECK(!definition.setHeight(0.f));
	success&= UNIT_TEST_CHECK(!definition.setHeight(-1.f));
	success&= UNIT_TEST_CHECK(isNear(definition.getHeight(), 1.6f));
	success&= UNIT_TEST_CHECK(!definition.setHipV(0.f));
	success&= UNIT_TEST_CHECK(!definition.setHipV(1.f));
	success&= UNIT_TEST_CHECK(!definition.setKneeV(1.25f));
	success&= UNIT_TEST_CHECK(isNear(definition.getHipV(), 0.5f) && isNear(definition.getKneeV(), 0.75f));
	success&= UNIT_TEST_CHECK(!definition.setAlphaCutoff(1.5f));
	success&= UNIT_TEST_CHECK(definition.setAlphaCutoff(1.f));
	std::vector<SurfaceProfileAnchor> infiniteHandle= makeProfile({glm::vec2(0.f, 1.f), glm::vec2(0.f, 0.f)});
	setHandles(infiniteHandle, 1, glm::vec2(0.f, INFINITY), glm::vec2(0.f, -0.1f), eSurfaceProfileHandleMode::free);
	success&= UNIT_TEST_CHECK(!definition.setProfile(infiniteHandle));
	std::vector<SurfaceProfileAnchor> unknownMode= makeProfile({glm::vec2(0.f, 1.f), glm::vec2(0.f, 0.f)});
	unknownMode[0].handleMode= eSurfaceProfileHandleMode::COUNT;
	success&= UNIT_TEST_CHECK(!definition.setProfile(unknownMode));
	success&=
		UNIT_TEST_CHECK(!definition.setProfileFromJsonString(R"([{"position":[0.0,1.0],"handle_mode":"smooth"}])"));
	success&= UNIT_TEST_CHECK(!definition.setProfileFromJsonString(R"([{"position":[0.0,1.0],"handle_in":[0.1]}])"));
	success&= UNIT_TEST_CHECK(!definition.setProfileFromJsonString("not json"));
	success&= UNIT_TEST_CHECK(definition.getProfile().empty());

	// A saved file with a value out of its rule loads the default in its place
	SurfaceShapeDefinition reloaded;
	reloaded.readFromJSON(configuru::parse_string(
		R"({ "height": -2.0, "hip_v": 1.5, "crop_min": [-0.5, 0.0], "crop_max": [0.2, 1.5],
			 "profile": [ { "position": [0.0, 1.0], "handle_out": "down" } ] })",
		configuru::JSON, "invalid"));
	success&= UNIT_TEST_CHECK(isNear(reloaded.getHeight(), 1.6f));
	success&= UNIT_TEST_CHECK(isNear(reloaded.getHipV(), 0.5f));
	success&= UNIT_TEST_CHECK(reloaded.getCropMin().x == 0.f && reloaded.getCropMax().x == 1.f);
	success&= UNIT_TEST_CHECK(reloaded.getProfile().empty());
	UNIT_TEST_COMPLETE()
}

bool surface_shape_test_old_project()
{
	UNIT_TEST_BEGIN("an old project with no casts_shadow and no surfaces loads each kind's default")
	QuadShapeDefinition quad;
	quad.readFromJSON(configuru::parse_string(R"({ "quad_width": 0.5, "quad_height": 0.25 })", configuru::JSON, "q"));
	success&= UNIT_TEST_CHECK(!quad.getCastsShadow());

	SurfaceShapeDefinition surface;
	surface.readFromJSON(configuru::parse_string(R"({ "height": 1.7 })", configuru::JSON, "s"));
	success&= UNIT_TEST_CHECK(surface.getCastsShadow());
	success&= UNIT_TEST_CHECK(isNear(surface.getHeight(), 1.7f));
	// A surface saved before it had a texture source of its own loads with none
	success&= UNIT_TEST_CHECK(surface.getTextureSourceId() == INVALID_MIKAN_ID);

	ProjectConfig projectConfig;
	projectConfig.readFromJSON(
		configuru::parse_string(R"({ "persistentIDAllocator": { "next_id": 1000 } })", configuru::JSON, "old"));
	success&= UNIT_TEST_CHECK(projectConfig.surfaceShapeSystemDefinition != nullptr);
	success&= UNIT_TEST_CHECK(projectConfig.surfaceShapeSystemDefinition->getAllDefinitions().empty());

	// A project holding a surface saves it and reads it back
	// Allocating only hands out an id, so the definition joins the pool as a created object's would
	SurfaceShapeDefinitionPtr allocated= projectConfig.surfaceShapeSystemDefinition->allocateNewDefinition();
	success&= UNIT_TEST_CHECK(allocated != nullptr);
	success&= UNIT_TEST_CHECK(allocated && projectConfig.surfaceShapeSystemDefinition->addDefinition(allocated));
	if (allocated)
	{
		allocated->setHeight(1.9f);
		allocated->setTextureSourceId(7);
		ProjectConfig reloadedConfig;
		reloadedConfig.readFromJSON(projectConfig.writeToJSON());
		const auto& definitions= reloadedConfig.surfaceShapeSystemDefinition->getAllDefinitions();
		success&= UNIT_TEST_CHECK(definitions.size() == 1);
		success&= UNIT_TEST_CHECK(definitions.size() == 1 && isNear(definitions[0]->getHeight(), 1.9f));
		success&= UNIT_TEST_CHECK(definitions.size() == 1 && definitions[0]->getTextureSourceId() == 7);
	}
	UNIT_TEST_COMPLETE()
}

bool surface_shape_test_profile_json_form()
{
	UNIT_TEST_BEGIN("a profile anchor saves its handle keys only when it has them, an entry with none reads as a "
					"corner anchor, and a point profile's radius key is passed over")
	std::vector<SurfaceProfileAnchor> profile= makeProfile({glm::vec2(0.f, 1.6f), glm::vec2(0.1f, 0.6f)});
	profile[1].handleIn= glm::vec2(0.f, 0.2f);
	profile[1].bHasHandleIn= true;
	profile[1].handleMode= eSurfaceProfileHandleMode::free;
	const configuru::Config written= SurfaceShapeDefinition::writeProfileToJSON(profile);
	success&= UNIT_TEST_CHECK(written.is_array() && written.array_size() == 2);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	success&= UNIT_TEST_CHECK(written[0].object_size() == 1 && written[0].has_key("position"));
	success&= UNIT_TEST_CHECK(written[1].has_key("handle_in") && !written[1].has_key("handle_out"));
	success&= UNIT_TEST_CHECK(written[1].has_key("handle_mode") && written[1]["handle_mode"].as_string() == "free");

	// A profile saved as points with radii loads as corner anchors at the same places
	SurfaceShapeDefinition definition;
	success&= UNIT_TEST_CHECK(definition.setProfileFromJsonString(
		R"([{"position":[0.0,1.6],"radius":0.0},{"position":[0.1,0.6],"radius":0.05},{"position":[0.2,0.0]}])"));
	const std::vector<SurfaceProfileAnchor> expected=
		makeProfile({glm::vec2(0.f, 1.6f), glm::vec2(0.1f, 0.6f), glm::vec2(0.2f, 0.f)});
	success&= UNIT_TEST_CHECK(sameProfile(definition.getProfile(), expected));
	for (const SurfaceProfileAnchor& anchor : definition.getProfile())
	{
		success&= UNIT_TEST_CHECK(!anchor.bHasHandleIn && !anchor.bHasHandleOut);
		success&= UNIT_TEST_CHECK(anchor.handleMode == eSurfaceProfileHandleMode::corner);
	}

	// The radius is not written back
	success&= UNIT_TEST_CHECK(definition.profileToJsonString().find("radius") == std::string::npos);
	UNIT_TEST_COMPLETE()
}

bool surface_shape_test_profile_undo()
{
	UNIT_TEST_BEGIN("a profile edit undoes and redoes through the text the transaction recorder keeps")
	std::shared_ptr<SurfaceShapeComponent> component= makeSurfaceComponent();
	SurfaceShapeDefinitionPtr definition= component->getSurfaceShapeDefinition();

	const std::vector<SurfaceProfileAnchor> before= makeProfile({glm::vec2(0.f, 1.6f), glm::vec2(0.f, 0.6f)});
	std::vector<SurfaceProfileAnchor> after=
		makeProfile({glm::vec2(0.f, 1.6f), glm::vec2(0.05f, 0.6f), glm::vec2(0.2f, 0.f)});
	setHandles(after, 1, glm::vec2(-0.02f, 0.1f), glm::vec2(0.02f, -0.1f), eSurfaceProfileHandleMode::mirrored);
	success&= UNIT_TEST_CHECK(definition->setProfile(before));

	// The recorder keeps the value before and after the edit as text
	MikanVariant beforeValue;
	success&= UNIT_TEST_CHECK(component->getPropertyValue(SurfaceShapeDefinition::k_profilePropertyId, beforeValue));
	const std::string beforeText= AutomationVariantText::variantToText(beforeValue);
	success&= UNIT_TEST_CHECK(definition->setProfile(after));
	MikanVariant afterValue;
	success&= UNIT_TEST_CHECK(component->getPropertyValue(SurfaceShapeDefinition::k_profilePropertyId, afterValue));
	const std::string afterText= AutomationVariantText::variantToText(afterValue);

	// Undo and redo re-apply that text through the property interface
	std::string error;
	MikanVariant undoValue;
	success&=
		UNIT_TEST_CHECK(AutomationVariantText::textToVariant(MikanVariantType::STRING, {beforeText}, undoValue, error));
	success&= UNIT_TEST_CHECK(component->setPropertyValue(SurfaceShapeDefinition::k_profilePropertyId, undoValue));
	success&= UNIT_TEST_CHECK(sameProfile(definition->getProfile(), before));

	MikanVariant redoValue;
	success&=
		UNIT_TEST_CHECK(AutomationVariantText::textToVariant(MikanVariantType::STRING, {afterText}, redoValue, error));
	success&= UNIT_TEST_CHECK(component->setPropertyValue(SurfaceShapeDefinition::k_profilePropertyId, redoValue));
	success&= UNIT_TEST_CHECK(sameProfile(definition->getProfile(), after));
	UNIT_TEST_COMPLETE()
}

bool surface_shape_test_rebuild_rule()
{
	UNIT_TEST_BEGIN("the mesh rebuilds when the picture size or a mesh property changes, and only then")
	std::shared_ptr<SurfaceShapeComponent> component= makeSurfaceComponent();
	SurfaceShapeDefinitionPtr definition= component->getSurfaceShapeDefinition();

	component->applyPictureState(eSurfaceShapeStatus::visible, 1920, 1080);
	success&= UNIT_TEST_CHECK(component->getSurfaceMeshBuildCount() == 1);
	success&= UNIT_TEST_CHECK(hasMeshToShow(*component));

	// The flat strip stands the height tall and keeps the picture's aspect
	const SurfaceProfileMeshData& mesh= component->getSurfaceMeshData();
	success&= UNIT_TEST_CHECK(mesh.positions.size() == 4);
	float minX= 0.f, maxX= 0.f, maxY= 0.f;
	for (const glm::vec3& position : mesh.positions)
	{
		minX= std::min(minX, position.x);
		maxX= std::max(maxX, position.x);
		maxY= std::max(maxY, position.y);
	}
	success&= UNIT_TEST_CHECK(isNear(maxY, 1.6f));
	success&= UNIT_TEST_CHECK(isNear(maxX - minX, 1.6f * 1920.f / 1080.f));

	// The same picture and properties again build nothing
	component->applyPictureState(eSurfaceShapeStatus::visible, 1920, 1080);
	success&= UNIT_TEST_CHECK(component->getSurfaceMeshBuildCount() == 1);

	// A property the mesh does not use builds nothing
	definition->setAlphaCutoff(0.1f);
	definition->setCastsShadow(false);
	component->applyPictureState(eSurfaceShapeStatus::visible, 1920, 1080);
	success&= UNIT_TEST_CHECK(component->getSurfaceMeshBuildCount() == 1);

	// A new picture size rebuilds
	component->applyPictureState(eSurfaceShapeStatus::visible, 1280, 720);
	success&= UNIT_TEST_CHECK(component->getSurfaceMeshBuildCount() == 2);

	// A mesh property rebuilds
	definition->setHeight(1.2f);
	component->applyPictureState(eSurfaceShapeStatus::visible, 1280, 720);
	success&= UNIT_TEST_CHECK(component->getSurfaceMeshBuildCount() == 3);
	definition->setProfile(makeProfile({glm::vec2(0.f, 1.2f), glm::vec2(0.1f, 0.5f), glm::vec2(0.1f, 0.f)}));
	component->applyPictureState(eSurfaceShapeStatus::visible, 1280, 720);
	success&= UNIT_TEST_CHECK(component->getSurfaceMeshBuildCount() == 4);
	definition->setKneeV(0.7f);
	component->applyPictureState(eSurfaceShapeStatus::visible, 1280, 720);
	success&= UNIT_TEST_CHECK(component->getSurfaceMeshBuildCount() == 5);

	// Swapped corners build the same rectangle as ordered ones
	definition->setCropMin({0.75f, 0.f});
	definition->setCropMax({0.25f, 1.f});
	component->applyPictureState(eSurfaceShapeStatus::visible, 1280, 720);
	success&= UNIT_TEST_CHECK(component->getSurfaceMeshBuildCount() == 6);
	const SurfaceProfileMeshData& swapped= component->getSurfaceMeshData();
	success&=
		UNIT_TEST_CHECK(!swapped.uvs.empty() && isNear(swapped.uvs[0].x, 0.25f) && isNear(swapped.uvs[1].x, 0.75f));
	definition->setCropMin({0.25f, 0.f});
	definition->setCropMax({0.75f, 1.f});
	component->applyPictureState(eSurfaceShapeStatus::visible, 1280, 720);
	success&= UNIT_TEST_CHECK(component->getSurfaceMeshBuildCount() == 6);
	UNIT_TEST_COMPLETE()
}

bool surface_shape_test_hide_rule()
{
	UNIT_TEST_BEGIN("a surface with no picture has no mesh, says why, and keeps the last known size")
	std::shared_ptr<SurfaceShapeComponent> component= makeSurfaceComponent();

	// Never seen a picture
	component->applyPictureState(eSurfaceShapeStatus::noTextureSourceBinding, 0, 0);
	success&= UNIT_TEST_CHECK(!hasMeshToShow(*component));
	success&= UNIT_TEST_CHECK(!component->hasSurfaceMesh());
	success&= UNIT_TEST_CHECK(component->getSurfaceMeshComponent() == nullptr);
	success&= UNIT_TEST_CHECK(component->getSurfaceStatus() == eSurfaceShapeStatus::noTextureSourceBinding);
	success&= UNIT_TEST_CHECK(component->getSurfaceMeshBuildCount() == 0);

	// A visible status with no size counts as no picture
	component->applyPictureState(eSurfaceShapeStatus::visible, 0, 0);
	success&= UNIT_TEST_CHECK(!hasMeshToShow(*component));
	success&= UNIT_TEST_CHECK(component->getSurfaceStatus() == eSurfaceShapeStatus::noPicture);

	component->applyPictureState(eSurfaceShapeStatus::visible, 1920, 1080);
	success&= UNIT_TEST_CHECK(hasMeshToShow(*component));

	// The sender goes away: hidden, the size kept
	component->applyPictureState(eSurfaceShapeStatus::senderAbsent, 0, 0);
	success&= UNIT_TEST_CHECK(!hasMeshToShow(*component));
	success&= UNIT_TEST_CHECK(component->getSurfaceMeshComponent() == nullptr);
	success&= UNIT_TEST_CHECK(component->getSurfaceStatus() == eSurfaceShapeStatus::senderAbsent);
	success&= UNIT_TEST_CHECK(component->getLastPixelWidth() == 1920 && component->getLastPixelHeight() == 1080);

	// It returns at the same size without a rebuild
	component->applyPictureState(eSurfaceShapeStatus::visible, 1920, 1080);
	success&= UNIT_TEST_CHECK(hasMeshToShow(*component));
	success&= UNIT_TEST_CHECK(component->getSurfaceMeshBuildCount() == 1);

	// A crop with no area on an axis hides the mesh with its own status
	SurfaceShapeDefinitionPtr definition= component->getSurfaceShapeDefinition();
	success&= UNIT_TEST_CHECK(definition->setCropMin({0.5f, 0.f}));
	success&= UNIT_TEST_CHECK(definition->setCropMax({0.5f, 1.f}));
	component->applyPictureState(eSurfaceShapeStatus::visible, 1920, 1080);
	success&= UNIT_TEST_CHECK(component->getSurfaceStatus() == eSurfaceShapeStatus::emptyCrop);
	success&= UNIT_TEST_CHECK(!component->hasSurfaceMesh());
	success&= UNIT_TEST_CHECK(component->getLastPixelWidth() == 1920);

	for (int status= 0; status < (int)eSurfaceShapeStatus::COUNT; ++status)
	{
		const char* key= SurfaceShapeComponent::getSurfaceStatusLocKey((eSurfaceShapeStatus)status);
		success&= UNIT_TEST_CHECK(key != nullptr && std::string(key).rfind("surfaceShape.", 0) == 0);
	}
	UNIT_TEST_COMPLETE()
}

bool surface_shape_test_sets_notify()
{
	UNIT_TEST_BEGIN("a valid set of each writable surface property notifies that property's name")
	std::shared_ptr<SurfaceShapeComponent> component= makeSurfaceComponent();
	SurfaceShapeDefinitionPtr definition= component->getSurfaceShapeDefinition();

	NotificationRecorder recorder;
	definition->OnPropertyChanged+= MakeDelegate(&recorder, &NotificationRecorder::onPropertyChanged);

	struct ValidSet
	{
		const std::string& propertyName;
		MikanVariant value;
	};
	std::vector<ValidSet> sets;
	auto addSet= [&sets](const std::string& propertyName, auto value)
	{
		MikanVariant variant;
		variant.setValue(value);
		sets.push_back({propertyName, variant});
	};
	addSet(SurfaceShapeDefinition::k_cropMinPropertyId, MikanVector2f{0.2f, 0.1f});
	addSet(SurfaceShapeDefinition::k_cropMaxPropertyId, MikanVector2f{0.8f, 0.9f});
	addSet(SurfaceShapeDefinition::k_heightPropertyId, 1.9f);
	addSet(SurfaceShapeDefinition::k_hipVPropertyId, 0.4f);
	addSet(SurfaceShapeDefinition::k_kneeVPropertyId, 0.8f);
	addSet(SurfaceShapeDefinition::k_alphaCutoffPropertyId, 0.2f);
	addSet(
		SurfaceShapeDefinition::k_profilePropertyId,
		std::string(R"([{"position":[0.0,1.9]},{"position":[0.1,0.5],"handle_in":[0.0,0.1],"handle_mode":"free"}])"));
	addSet(ShapeComponentDefinition::k_castsShadowPropertyId, false);
	addSet(SurfaceShapeDefinition::k_textureSourceIdPropertyId, 12);

	for (const ValidSet& set : sets)
	{
		recorder.notifiedNames.clear();
		const bool bSet= component->setPropertyValue(set.propertyName, set.value);
		success&= UNIT_TEST_CHECK(bSet);
		success&= UNIT_TEST_CHECK(recorder.notifiedNames.count(set.propertyName) == 1);
		if (!bSet || recorder.notifiedNames.count(set.propertyName) != 1)
			std::printf("  surface property %s set or notify failed\n", set.propertyName.c_str());
	}

	definition->OnPropertyChanged-= MakeDelegate(&recorder, &NotificationRecorder::onPropertyChanged);
	UNIT_TEST_COMPLETE()
}

bool surface_shape_test_draw_binds_cutoff()
{
	UNIT_TEST_BEGIN("the shape draw binds a surface's alpha cutoff and leaves a quad's to the material default")

	auto shader= std::make_shared<RecordingShader>();
	const std::string uniformName= "alphaCutoff";

	auto surface= makeSurfaceComponent();
	success&= UNIT_TEST_CHECK(surface->getSurfaceShapeDefinition()->setAlphaCutoff(0.3f));
	BindUniformCallback surfaceCallback= DrawShapeMeshNode::makeShapeDrawUniformCallback(glm::mat4(1.f), surface);
	success&= UNIT_TEST_CHECK(
		surfaceCallback(shader, eUniformDataType::datatype_float, eUniformSemantic::alphaCutoff, uniformName)
		== eUniformBindResult::bound);
	success&= UNIT_TEST_CHECK(shader->floatUniforms.count(uniformName) == 1
							  && isNear(shader->floatUniforms[uniformName], 0.3f));

	// A float parameter of another semantic is not the draw's to fill
	success&=
		UNIT_TEST_CHECK(surfaceCallback(shader, eUniformDataType::datatype_float, eUniformSemantic::floatParam, "time")
						== eUniformBindResult::unbound);

	shader->floatUniforms.clear();
	auto quad= std::make_shared<QuadShapeComponent>(MikanObjectWeakPtr());
	quad->setDefinition(std::make_shared<QuadShapeDefinition>());
	BindUniformCallback quadCallback= DrawShapeMeshNode::makeShapeDrawUniformCallback(glm::mat4(1.f), quad);
	success&= UNIT_TEST_CHECK(
		quadCallback(shader, eUniformDataType::datatype_float, eUniformSemantic::alphaCutoff, uniformName)
		== eUniformBindResult::unbound);
	success&= UNIT_TEST_CHECK(shader->floatUniforms.empty());

	// No shape at all, as a draw with nothing bound, also leaves the default
	BindUniformCallback noShapeCallback= DrawShapeMeshNode::makeShapeDrawUniformCallback(glm::mat4(1.f), nullptr);
	success&= UNIT_TEST_CHECK(
		noShapeCallback(shader, eUniformDataType::datatype_float, eUniformSemantic::alphaCutoff, uniformName)
		== eUniformBindResult::unbound);

	UNIT_TEST_COMPLETE()
}

bool surface_shape_test_texture_binding_rule()
{
	UNIT_TEST_BEGIN("a surface shows its own texture source, else its graph's, and says why when it has neither")
	auto graphSource= std::make_shared<TextureSourceComponent>(MikanObjectWeakPtr());
	auto ownSource= std::make_shared<TextureSourceComponent>(MikanObjectWeakPtr());

	// The bundled graph's shape: one draw node, one texture pin fed by a texture source node
	auto makeBindings= [](TextureSourceComponentPtr nodeSource, bool bFedByTextureSourceNode)
	{
		ShapeDrawTextureBinding textureBinding;
		textureBinding.uniformName= "rgbaTexture";
		textureBinding.textureSource= nodeSource;
		textureBinding.bFedByTextureSourceNode= bFedByTextureSourceNode;
		ShapeDrawBinding drawBinding;
		drawBinding.materialName= "surfaceCutout";
		drawBinding.textures.push_back(textureBinding);
		return std::vector<ShapeDrawBinding>{drawBinding};
	};

	SurfaceTextureBinding binding;
	eSurfaceShapeStatus status= eSurfaceShapeStatus::visible;

	// The surface's own source wins over the one the node picks
	success&= UNIT_TEST_CHECK(SurfaceShapeComponent::resolveTextureBinding(
		ownSource, true, makeBindings(graphSource, true), binding, status));
	success&= UNIT_TEST_CHECK(binding.textureSource == ownSource && binding.bOwnSource);
	success&= UNIT_TEST_CHECK(binding.samplerName == "rgbaTexture" && binding.materialName == "surfaceCutout");
	success&= UNIT_TEST_CHECK(status == eSurfaceShapeStatus::visible);

	// With none of its own, the node's pick applies
	success&= UNIT_TEST_CHECK(
		SurfaceShapeComponent::resolveTextureBinding(nullptr, true, makeBindings(graphSource, true), binding, status));
	success&= UNIT_TEST_CHECK(binding.textureSource == graphSource && !binding.bOwnSource);

	// Its own source fills a node with nothing picked
	success&= UNIT_TEST_CHECK(
		SurfaceShapeComponent::resolveTextureBinding(ownSource, true, makeBindings(nullptr, true), binding, status));
	success&= UNIT_TEST_CHECK(binding.textureSource == ownSource && binding.bOwnSource);

	// Neither source gives the status that points at the picker
	success&= UNIT_TEST_CHECK(
		!SurfaceShapeComponent::resolveTextureBinding(nullptr, true, makeBindings(nullptr, true), binding, status));
	success&= UNIT_TEST_CHECK(status == eSurfaceShapeStatus::noTextureSourcePicked && !binding.textureSource);

	// A pin fed by anything but a texture source node is not the pattern, own source or not
	success&= UNIT_TEST_CHECK(
		!SurfaceShapeComponent::resolveTextureBinding(ownSource, true, makeBindings(nullptr, false), binding, status));
	success&= UNIT_TEST_CHECK(status == eSurfaceShapeStatus::noTextureSourceBinding);
	success&= UNIT_TEST_CHECK(!SurfaceShapeComponent::resolveTextureBinding(ownSource, true, {}, binding, status));
	success&= UNIT_TEST_CHECK(status == eSurfaceShapeStatus::noTextureSourceBinding);

	// No graph at all
	success&= UNIT_TEST_CHECK(!SurfaceShapeComponent::resolveTextureBinding(ownSource, false, {}, binding, status));
	success&= UNIT_TEST_CHECK(status == eSurfaceShapeStatus::noShapeGraph);

	// A component with no project finds no source of its own, so its id leaves the graph's pick in place
	std::shared_ptr<SurfaceShapeComponent> component= makeSurfaceComponent();
	component->getSurfaceShapeDefinition()->setTextureSourceId(5);
	success&= UNIT_TEST_CHECK(component->getOwnTextureSource() == nullptr);
	IMkTexturePtr overrideTexture;
	success&= UNIT_TEST_CHECK(!component->getShapeTextureOverride("rgbaTexture", overrideTexture));
	UNIT_TEST_COMPLETE()
}

bool surface_shape_test_returns_at_new_size()
{
	UNIT_TEST_BEGIN("a surface whose picture goes away and returns at another size shows a mesh of the new aspect")
	std::shared_ptr<SurfaceShapeComponent> component= makeSurfaceComponent();

	component->applyPictureState(eSurfaceShapeStatus::visible, 640, 360);
	success&= UNIT_TEST_CHECK(hasMeshToShow(*component));

	component->applyPictureState(eSurfaceShapeStatus::senderAbsent, 0, 0);
	success&= UNIT_TEST_CHECK(!hasMeshToShow(*component));

	component->applyPictureState(eSurfaceShapeStatus::visible, 360, 360);
	success&= UNIT_TEST_CHECK(hasMeshToShow(*component));
	success&= UNIT_TEST_CHECK(component->getSurfaceMeshBuildCount() == 2);
	float minX= 0.f, maxX= 0.f;
	for (const glm::vec3& position : component->getSurfaceMeshData().positions)
	{
		minX= std::min(minX, position.x);
		maxX= std::max(maxX, position.x);
	}
	success&= UNIT_TEST_CHECK(isNear(maxX - minX, 1.6f));
	UNIT_TEST_COMPLETE()
}

bool surface_shape_test_new_mesh_takes_transform()
{
	UNIT_TEST_BEGIN("a mesh set on a mesh component already placed takes the component's transform at once")
	auto meshComponent= std::make_shared<StaticMeshComponent>(MikanObjectWeakPtr());
	const glm::mat4 placed=
		glm::mat4(1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, -0.9f, 0.f, 0.6f, 1.f);
	meshComponent->setWorldTransform(placed);

	// A rebuilt surface mesh arrives on a component that does not move
	auto meshInstance= std::make_shared<MatrixOnlyMeshInstance>();
	meshComponent->setStaticMesh(meshInstance);
	success&= UNIT_TEST_CHECK(meshInstance->getModelMatrix() == placed);
	UNIT_TEST_COMPLETE()
}

bool surface_shape_test_export_mesh_rule()
{
	UNIT_TEST_BEGIN("a recording carries a surface's shown mesh, or while its picture is away the mesh its last size "
					"and current properties build, and none when it never had a picture")
	std::shared_ptr<SurfaceShapeComponent> component= makeSurfaceComponent();
	SurfaceProfileMeshData meshData;

	// Never seen a picture
	component->applyPictureState(eSurfaceShapeStatus::senderAbsent, 0, 0);
	success&= UNIT_TEST_CHECK(!component->getExportMeshData(meshData));

	component->applyPictureState(eSurfaceShapeStatus::visible, 640, 360);
	success&= UNIT_TEST_CHECK(component->getExportMeshData(meshData));
	success&= UNIT_TEST_CHECK(meshData.positions.size() == component->getSurfaceMeshData().positions.size());

	// The sender goes away and the crop is edited while it is away: the mesh takes the edit at the last size
	component->applyPictureState(eSurfaceShapeStatus::senderAbsent, 0, 0);
	success&= UNIT_TEST_CHECK(component->getSurfaceShapeDefinition()->setCropMax({0.5f, 1.f}));
	success&= UNIT_TEST_CHECK(component->getExportMeshData(meshData));
	float minX= 0.f, maxX= 0.f, maxU= 0.f;
	for (size_t index= 0; index < meshData.positions.size(); ++index)
	{
		minX= std::min(minX, meshData.positions[index].x);
		maxX= std::max(maxX, meshData.positions[index].x);
		maxU= std::max(maxU, meshData.uvs[index].x);
	}
	success&= UNIT_TEST_CHECK(isNear(maxX - minX, 0.5f * 1.6f * 640.f / 360.f));
	success&= UNIT_TEST_CHECK(isNear(maxU, 0.5f));

	// A hidden surface for any other reason carries none
	component->applyPictureState(eSurfaceShapeStatus::noTextureSourcePicked, 0, 0);
	success&= UNIT_TEST_CHECK(!component->getExportMeshData(meshData));
	UNIT_TEST_COMPLETE()
}

// A shape that shows a texture of its own on the rgbaTexture sampler, as a surface with its own source does
class OverridingTestShape : public ShapeComponent
{
public:
	OverridingTestShape()
		: ShapeComponent(MikanObjectWeakPtr())
	{
	}

	virtual bool getShapeTextureOverride(const std::string& samplerName, IMkTexturePtr& outTexture) const override
	{
		outTexture= nullptr;
		return samplerName == "rgbaTexture";
	}
};

// Exposes the draw node's input evaluation, which its evaluateNode runs after its material check
class DrawShapeMeshNodeUnderTest : public DrawShapeMeshNode
{
public:
	using DrawShapeMeshNode::evaluateInputs;
};

bool surface_shape_test_hidden_collider_takes_a_ray()
{
	UNIT_TEST_BEGIN("a ray against a collider tree with no mesh, as a hidden surface leaves it, hits nothing")
	StaticMeshKdTree tree;
	tree.dispose();

	KdTreeRaycastRequest request;
	request.origin= glm::vec3(0.f, 0.f, 1.f);
	request.direction= glm::vec3(0.f, 0.f, -1.f);
	KdTreeRaycastResult result;
	success&= UNIT_TEST_CHECK(!tree.computeRayIntersection(request, result));
	success&= UNIT_TEST_CHECK(!result.hit);
	UNIT_TEST_COMPLETE()
}

bool surface_shape_test_draw_skips_overridden_source()
{
	UNIT_TEST_BEGIN("a draw whose shape overrides a sampler leaves the texture source node feeding it unevaluated, so "
					"an empty node reports nothing, and a shape that does not override it keeps the node's error")
	auto graph= std::make_shared<ShapeNodeGraph>();
	NodeEditorState editorState;
	editorState.nodeGraph= graph;
	std::shared_ptr<TextureSourceNode> sourceNode= graph->createTypedNode<TextureSourceNode>(editorState);

	auto drawNode= std::make_shared<DrawShapeMeshNodeUnderTest>();
	drawNode->setId(graph->allocateId());
	drawNode->setOwnerGraph(graph);
	graph->addNode(drawNode);
	TexturePinPtr samplerPin= drawNode->addPin<TexturePin>("rgbaTexture", eNodePinDirection::INPUT);
	samplerPin->setIsDynamicPin(true);
	TexturePinPtr sourceOutput=
		sourceNode ? sourceNode->getFirstPinOfType<TexturePin>(eNodePinDirection::OUTPUT) : TexturePinPtr();
	success&= UNIT_TEST_CHECK(sourceOutput && graph->createLink(sourceOutput->getId(), samplerPin->getId()));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	auto overridingShape= std::make_shared<OverridingTestShape>();
	graph->bindToShapeComponent(overridingShape);
	success&= UNIT_TEST_CHECK(!drawNode->shouldEvaluateInputPin(samplerPin));
	NodeEvaluator overriddenEvaluator;
	success&= UNIT_TEST_CHECK(drawNode->evaluateInputs(overriddenEvaluator));
	success&= UNIT_TEST_CHECK(!overriddenEvaluator.hasErrors() && overriddenEvaluator.getErrors().empty());

	// A quad draws what the node feeds, so the empty node still says so
	auto quad= std::make_shared<QuadShapeComponent>(MikanObjectWeakPtr());
	quad->setDefinition(std::make_shared<QuadShapeDefinition>());
	graph->unbindFromShapeComponent(overridingShape);
	graph->bindToShapeComponent(quad);
	success&= UNIT_TEST_CHECK(drawNode->shouldEvaluateInputPin(samplerPin));
	NodeEvaluator quadEvaluator;
	drawNode->evaluateInputs(quadEvaluator);
	success&= UNIT_TEST_CHECK(quadEvaluator.hasErrors());

	graph->unbindFromShapeComponent(quad);
	UNIT_TEST_COMPLETE()
}

bool run_surface_shape_component_tests()
{
	UNIT_TEST_MODULE_BEGIN("surface_shape_component")
	UNIT_TEST_MODULE_CALL_TEST(surface_shape_test_defaults_and_round_trip);
	UNIT_TEST_MODULE_CALL_TEST(surface_shape_test_validation);
	UNIT_TEST_MODULE_CALL_TEST(surface_shape_test_old_project);
	UNIT_TEST_MODULE_CALL_TEST(surface_shape_test_profile_json_form);
	UNIT_TEST_MODULE_CALL_TEST(surface_shape_test_profile_undo);
	UNIT_TEST_MODULE_CALL_TEST(surface_shape_test_rebuild_rule);
	UNIT_TEST_MODULE_CALL_TEST(surface_shape_test_hide_rule);
	UNIT_TEST_MODULE_CALL_TEST(surface_shape_test_sets_notify);
	UNIT_TEST_MODULE_CALL_TEST(surface_shape_test_draw_binds_cutoff);
	UNIT_TEST_MODULE_CALL_TEST(surface_shape_test_texture_binding_rule);
	UNIT_TEST_MODULE_CALL_TEST(surface_shape_test_returns_at_new_size);
	UNIT_TEST_MODULE_CALL_TEST(surface_shape_test_new_mesh_takes_transform);
	UNIT_TEST_MODULE_CALL_TEST(surface_shape_test_export_mesh_rule);
	UNIT_TEST_MODULE_CALL_TEST(surface_shape_test_draw_skips_overridden_source);
	UNIT_TEST_MODULE_CALL_TEST(surface_shape_test_hidden_collider_takes_a_ray);
	UNIT_TEST_MODULE_END()
}
