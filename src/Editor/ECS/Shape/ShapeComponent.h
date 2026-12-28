// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "AssetFwd.h"
#include "ComponentFwd.h"
#include "Graphs/NodeError.h"
#include "MikanCoreTypes.h"
#include "MikanTypeFwd.h"
#include "MkRendererFwd.h"
#include "NodeFwd.h"
#include "ObjectSystemConfigFwd.h"
#include "TransformComponent.h"

#include <filesystem>
#include <string>
#include <vector>

#include "glm/ext/matrix_float4x4.hpp"

class ShapeComponentDefinition : public TransformComponentDefinition
{
public:
	ShapeComponentDefinition();
	ShapeComponentDefinition(MikanShapeID shapeId);

	virtual configuru::Config writeToJSON() override;
	virtual void readFromJSON(const configuru::Config& pt) override;

	static const std::string k_shapeGraphPathPropertyId;
	bool hasShapeGraphPath() const;
	std::filesystem::path getShapeGraphPath() const;
	void setShapeGraphPath(const std::filesystem::path& graphPath);

	// Whether the shape is drawn into the shadow maps of the compositor's shadow pass. The
	// default is the kind's: a subclass sets it in its constructor, before a project reads it.
	static const std::string k_castsShadowPropertyId;
	bool getCastsShadow() const { return m_bCastsShadow; }
	void setCastsShadow(bool bCastsShadow);

	// A disabled shape draws nowhere: not in the compositor, the shadow pass, the project viewport or a shot
	static const std::string k_shapeDisabledPropertyId;
	bool getIsDisabled() const { return m_bIsDisabled; }
	void setIsDisabled(bool bIsDisabled);

protected:
	AssetReferenceConfigPtr m_nodeGraphAssetRef;
	bool m_bCastsShadow= false;
	bool m_bIsDisabled= false;
};

class ShapeComponent : public TransformComponent
{
public:
	ShapeComponent(MikanObjectWeakPtr owner);

	inline ShapeComponentDefinitionPtr getShapeComponentDefinition() const
	{
		return std::static_pointer_cast<ShapeComponentDefinition>(m_definition);
	}

	inline static const std::string k_componentClassName= "ShapeComponent";
	virtual std::string getComponentClassName() const override { return k_componentClassName; }

	// -- TransformComponent ----
	virtual bool canAttachToParent(TransformComponentConstPtr newParentComponent) const override;

	virtual void init() override;
	virtual void postInit() override;
	virtual void dispose() override;

	// Returns the missing texture from the texture cache (used as fallback when no ShapeGraph is set)
	IMkTexturePtr getColorTexture() const;

	// The cutoff a cutout shape material tests the opacity mask against for this shape. A shape kind
	// with no cutoff of its own answers false, and the material's default applies.
	virtual bool getShapeAlphaCutoff(float& outAlphaCutoff) const { return false; }

	// The texture source the shape's active graph draws when it is one draw node sampling one texture source, null
	// otherwise. A shape kind with a source of its own answers by its own rule.
	virtual TextureSourceComponentPtr getShapeTextureSource() const;
	// The texture a draw node's texture pin of the sampler binds in place of the pin's own value. A shape kind with
	// no source of its own answers false, and the pin's value applies.
	virtual bool getShapeTextureOverride(const std::string& samplerName, IMkTexturePtr& outTexture) const
	{
		return false;
	}

	// -- Shape Node Graph ----
	bool hasValidShapeGraph() const;
	void setEditorShapeNodeGraph(ShapeNodeGraphPtr editorNodeGraph);
	// The graph the shape renders with: an open editor window's ahead of the saved one
	ShapeNodeGraphPtr getActiveShapeNodeGraph() const;
	// The graph loaded from the shape's graph asset, without an open editor window's edits
	ShapeNodeGraphPtr getSavedShapeNodeGraph() const { return m_nodeGraph; }
	void addNewShapeGraph();
	void editShapeGraph();
	void removeShapeGraph();
	// Draws with the caller's blend and depth state
	void renderShapeGraph(const glm::mat4& vpMatrix, class IMkGraphicsContext* graphicsContext);
	const std::vector<NodeEvaluationError>& getLastNodeEvalErrors() const { return m_lastNodeEvalErrors; }

	std::filesystem::path getShapeGraphAssetResolvedPath() const;
	void setShapeGraphAssetPath(const std::filesystem::path& assetRefPath);
	// Raised each time the graph path is set, the same path included, once the
	// shape has loaded the graph it names. One path change can raise it twice.
	MulticastDelegate<void()> OnShapeGraphPathSet;

	// Function ID constants for GUI button identifiers
	static const std::string k_addNewShapeGraphFunctionId;
	static const std::string k_editShapeGraphFunctionId;
	static const std::string k_removeShapeGraphFunctionId;

	// -- IPropertyInterface ----
	static void getPropertyDescriptors(std::vector<PropertyDescriptorConstPtr>& outDescriptors);
	virtual bool getPropertyValue(const std::string& propertyName, MikanVariant& outValue) const override;
	virtual bool setPropertyValue(const std::string& propertyName, const MikanVariant& inValue) override;

	// -- IFunctionInterface ----
	static void getFunctionDescriptors(std::vector<FunctionDescriptorConstPtr>& outDescriptors);
	virtual bool invokeFunction(const std::string& functionName) override;

	// -- Lua Binding ----
	static void bindLuaFunctions(struct lua_State* L);

protected:
	virtual void onDefinitionMarkedDirty(CommonConfigPtr configPtr,
										 const ConfigPropertyChangeSet& changedPropertySet) override;

	void onDefinitionChanged(CommonConfigPtr configPtr, const ConfigPropertyChangeSet& changedPropertySet);
	void handleShapeNodeGraphChanged(const std::filesystem::path& newAssetRefPath);

	// Shape Node Graph
	ShapeGraphAssetReferencePtr m_nodeGraphAssetRef;
	ShapeNodeGraphPtr m_nodeGraph;           // asset-based (runtime default)
	ShapeNodeGraphWeakPtr m_editorNodeGraph; // editor override (priority)
	std::vector<NodeEvaluationError> m_lastNodeEvalErrors;
};
