// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "LocText.h"
#include "ShaderNode.h"
#include "MaterialCompiler/MaterialDomain.h"

// The single root of a material graph. Its input pins are the material's
// outputs: every domain has a color, the shape domain adds an object-space
// position offset that compiles into the vertex stage and an opacity mask
// that discards fragments below the material's alpha cutoff.
class MaterialOutputNode : public ShaderNode
{
public:
	MaterialOutputNode()= default;

	inline static const std::string k_nodeClassName= "MaterialOutputNode";
	inline static const std::string k_colorPinName= "color";
	inline static const std::string k_positionOffsetPinName= "positionOffset";
	inline static const std::string k_opacityMaskPinName= "opacityMask";

	virtual std::string getClassName() const override { return k_nodeClassName; }

	// Compiled through its pins by MaterialCompiler, never as a node
	virtual bool compileNode(MaterialCompileContext& context) override { return true; }

	// Add the pins a domain has and this node lacks, and delete the ones it
	// does not have along with their links
	void rebuildPinsForDomain(eMaterialDomain domain);

	ShaderValuePinPtr getColorPin() const { return getShaderInputPin(k_colorPinName); }
	ShaderValuePinPtr getPositionOffsetPin() const { return getShaderInputPin(k_positionOffsetPinName); }
	ShaderValuePinPtr getOpacityMaskPin() const { return getShaderInputPin(k_opacityMaskPinName); }

	virtual bool editorCanDelete() const override { return false; }
	virtual std::string editorGetTitle() const override { return locText("nodes.materialOutputTitle"); }
	virtual const char* editorGetHeaderIcon() const override;

protected:
	virtual ImVec4 editorGetHeaderColor() const override;

private:
	void syncDomainPin(const std::string& pinName, bool bWanted, eShaderValueType type,
					   const ShaderValueDefault& defaultValue);
};
using MaterialOutputNodePtr= std::shared_ptr<MaterialOutputNode>;

class MaterialOutputNodeFactory : public TypedNodeFactory<MaterialOutputNode, NodeConfig>
{
public:
	MaterialOutputNodeFactory()= default;

	// Created once by the graph factory, never from the create menu
	virtual bool editorCanCreate() const override { return false; }
	virtual NodePtr createNode(const NodeEditorState& editorState) const override;
};
