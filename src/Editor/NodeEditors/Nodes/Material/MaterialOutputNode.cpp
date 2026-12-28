// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "MaterialOutputNode.h"
#include "IconsForkAwesome.h"
#include "NodeEditorState.h"
#include "Graphs/MaterialNodeGraph.h"
#include "Graphs/NodeGraph.h"

void MaterialOutputNode::rebuildPinsForDomain(eMaterialDomain domain)
{
	// Keep the color pin and its link across a domain change; only the
	// domain-specific pins come and go
	if (!getColorPin())
	{
		addShaderInputPin(k_colorPinName, eShaderValueType::float4, {0.f, 0.f, 0.f, 1.f});
	}

	const bool bIsShape= (domain == eMaterialDomain::shape);
	syncDomainPin(k_positionOffsetPinName, bIsShape, eShaderValueType::float3, {0.f, 0.f, 0.f, 0.f});
	syncDomainPin(k_opacityMaskPinName, bIsShape, eShaderValueType::float1, {1.f, 0.f, 0.f, 0.f});
}

void MaterialOutputNode::syncDomainPin(const std::string& pinName, bool bWanted, eShaderValueType type,
									   const ShaderValueDefault& defaultValue)
{
	ShaderValuePinPtr pin= getShaderInputPin(pinName);
	if (pin && !bWanted)
	{
		// The graph deletes the pin's links and detaches it from this node
		if (m_ownerGraph)
		{
			m_ownerGraph->deletePinById(pin->getId());
		}
	}
	else if (!pin && bWanted)
	{
		addShaderInputPin(pinName, type, defaultValue);
	}
}

const char* MaterialOutputNode::editorGetHeaderIcon() const { return ICON_FK_PAINT_BRUSH; }

ImVec4 MaterialOutputNode::editorGetHeaderColor() const
{
	return ImVec4(150.f / 255.f, 96.f / 255.f, 110.f / 255.f, 225.f / 255.f);
}

// -- MaterialOutputNodeFactory -----
NodePtr MaterialOutputNodeFactory::createNode(const NodeEditorState& editorState) const
{
	auto node= std::static_pointer_cast<MaterialOutputNode>(NodeFactory::createNode(editorState));

	auto materialGraph= std::dynamic_pointer_cast<MaterialNodeGraph>(editorState.nodeGraph);
	const eMaterialDomain domain= materialGraph ? materialGraph->getDomain() : eMaterialDomain::compositor;

	node->rebuildPinsForDomain(domain);

	return node;
}
