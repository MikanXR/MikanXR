// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#include "GraphStencilProperty.h"
#include "MkMaterial.h"
#include "IMkVertexDefinition.h"
#include "Logger.h"
#include "LocText.h"
#include "MkGuiDrawUtils.h"
#include "MkGuiStyleManager.h"
#include "NodeEditorState.h"
#include "ProjectConfigConstants.h"
#include "StringUtils.h"

#include "Graphs/NodeGraph.h"

#include "Nodes/StencilNode.h"

#include "BoxStencilComponent.h"
#include "ModelStencilComponent.h"
#include "QuadStencilComponent.h"
#include "QuadStencilSystem.h"
#include "BoxStencilSystem.h"
#include "ModelStencilSystem.h"
#include "StencilUtils.h"

#include "imgui.h"
#include "IconsForkAwesome.h"

// -- MaterialAssetComboDataSource ---
class StencilComboDataSource : public MkGui::ComboBoxDataSource
{
public:
	StencilComboDataSource(NodeGraphPtr ownerGraph, StencilComponentPtr stencilComponent, eStencilType stencilType)
	{
		if (!ownerGraph)
		{
			return;
		}

		int listIndex= 0;

		switch (stencilType)
		{
		case eStencilType::box:
		{
			auto boxStencilSystem= ownerGraph->getObjectSystemOfType<BoxStencilSystem>();
			for (auto it= boxStencilSystem->getComponentMap().begin(); it != boxStencilSystem->getComponentMap().end();
				 it++)
			{
				auto stencilPtr= it->second.lock();
				if (stencilPtr == stencilComponent)
				{
					stencilSourceIndex= listIndex;
				}
				comboEntries.push_back({stencilPtr, stencilPtr->getName()});
				listIndex++;
			}
		}
		break;
		case eStencilType::quad:
		{
			auto quadStencilSystem= ownerGraph->getObjectSystemOfType<QuadStencilSystem>();
			for (auto it= quadStencilSystem->getComponentMap().begin();
				 it != quadStencilSystem->getComponentMap().end(); it++)
			{
				auto stencilPtr= it->second.lock();
				if (stencilPtr == stencilComponent)
				{
					stencilSourceIndex= listIndex;
				}
				comboEntries.push_back({stencilPtr, stencilPtr->getName()});
				listIndex++;
			}
		}
		break;
		case eStencilType::model:
		{
			auto modelStencilSystem= ownerGraph->getObjectSystemOfType<ModelStencilSystem>();
			for (auto it= modelStencilSystem->getComponentMap().begin();
				 it != modelStencilSystem->getComponentMap().end(); it++)
			{
				auto stencilPtr= it->second.lock();
				if (stencilPtr == stencilComponent)
				{
					stencilSourceIndex= listIndex;
				}
				comboEntries.push_back({stencilPtr, stencilPtr->getName()});
				listIndex++;
			}
		}
		break;
		default:
			break;
		}
	}

	inline int getCurrentStencilIndex() const { return stencilSourceIndex; }

	inline StencilComponentPtr getEntryStencil(int index)
	{
		assert(index >= 0 && index < (int)comboEntries.size());

		return comboEntries[index].stencil;
	}

	virtual int getEntryCount() const override { return (int)comboEntries.size(); }

	virtual const std::string& getEntryDisplayString(int index) const override
	{
		assert(index >= 0 && index < (int)comboEntries.size());
		return comboEntries[index].entryString;
	}

private:
	struct ComboEntry
	{
		StencilComponentPtr stencil;
		std::string entryString;
	};

	std::vector<ComboEntry> comboEntries;
	int stencilSourceIndex= -1;
};

// -- GraphStencilPropertyConfig -----
configuru::Config GraphStencilPropertyConfig::writeToJSON()
{
	configuru::Config pt= GraphPropertyConfig::writeToJSON();

	pt["stencil_type"]= (stencilType != eStencilType::INVALID) ? k_stencilTypeStrings[(int)stencilType]
															   : k_stencilTypeStrings[(int)eStencilType::quad];
	pt["stencil_name"]= stencilName;

	return pt;
}

void GraphStencilPropertyConfig::readFromJSON(const configuru::Config& pt)
{
	const std::string stencilTypeString=
		pt.get_or<std::string>("stencil_type", k_stencilTypeStrings[(int)eStencilType::quad]);
	stencilType= StringUtils::FindEnumValue<eStencilType>(stencilTypeString, k_stencilTypeStrings);
	stencilName= pt.get_or<std::string>("stencil_name", "");

	GraphPropertyConfig::readFromJSON(pt);
}

// -- GraphStencilProperty -----
bool GraphStencilProperty::loadFromConfig(GraphPropertyConfigConstPtr propConfig, const NodeGraphConfig& graphConfig)
{
	if (GraphProperty::loadFromConfig(propConfig, graphConfig))
	{
		const auto& stencilPropConfig= std::static_pointer_cast<const GraphStencilPropertyConfig>(propConfig);
		if (!stencilPropConfig->stencilName.empty() && stencilPropConfig->stencilType != eStencilType::INVALID)
		{
			switch (stencilPropConfig->stencilType)
			{
			case eStencilType::box:
			{
				auto boxStencilSystem= getOwnerGraph()->getObjectSystemOfType<BoxStencilSystem>();
				setStencilComponent(boxStencilSystem->getBoxStencilByName(stencilPropConfig->stencilName));
				m_stencilType= eStencilType::box;
			}
			break;
			case eStencilType::model:
			{
				auto modelStencilSystem= getOwnerGraph()->getObjectSystemOfType<ModelStencilSystem>();
				setStencilComponent(modelStencilSystem->getModelStencilByName(stencilPropConfig->stencilName));
				m_stencilType= eStencilType::model;
			}
			break;
			case eStencilType::quad:
			{
				auto quadStencilSystem= getOwnerGraph()->getObjectSystemOfType<QuadStencilSystem>();
				setStencilComponent(quadStencilSystem->getQuadStencilByName(stencilPropConfig->stencilName));
				m_stencilType= eStencilType::quad;
			}
			break;
			default:
				MIKAN_LOG_ERROR("GraphStencilProperty::loadFromConfig")
					<< "Invalid stencil name: " << stencilPropConfig->stencilName;
				setStencilComponent(StencilComponentPtr());
				m_stencilType= eStencilType::INVALID;
			}

			return m_stencilType != eStencilType::INVALID;
		}
		else
		{
			// Config says the property had an empty stencil reference
			setStencilComponent(StencilComponentPtr());
			return true;
		}
	}

	return false;
}

void GraphStencilProperty::saveToConfig(GraphPropertyConfigPtr config) const
{
	auto stencilPropConfig= std::static_pointer_cast<GraphStencilPropertyConfig>(config);

	if (m_stencilComponent != nullptr)
	{
		StencilComponentConfigPtr definition= m_stencilComponent->getStencilComponentDefinition();

		stencilPropConfig->stencilName= definition->getComponentName();
		stencilPropConfig->id= definition->getComponentId();
		stencilPropConfig->stencilType=
			StencilUtils::getStencilType(getOwnerGraph()->getOwnerProject(), definition->getComponentId());
	}
	else
	{
		stencilPropConfig->stencilName= "";
		stencilPropConfig->id= -1;
		stencilPropConfig->stencilType= eStencilType::INVALID;
	}

	GraphProperty::saveToConfig(config);
}

void GraphStencilProperty::editorHandleMainFrameDragDrop(const class NodeEditorState& editorState)
{
	auto stencilNode= m_ownerGraph->createTypedNode<StencilNode>(editorState);

	// Set this as the source model property for the new node
	auto self= std::static_pointer_cast<GraphStencilProperty>(shared_from_this());
	stencilNode->setStencilSource(self);
}

void GraphStencilProperty::editorRenderPropertySheet(const class NodeEditorState& editorState)
{
	MkGuiStyleConstPtr propertyStyle= editorState.styleManager->getStyle("node_editor_property_value");

	if (MkGui::drawPropertySheetHeader(editorState.styleManager->getStyle("node_editor_panel_header"),
									   locLabel("graphProperties.stencilHeader")))
	{
		// Name
		std::string name= m_stencilComponent ? m_stencilComponent->getName() : locText("graphProperties.noStencil");
		MkGui::drawStaticTextProperty(propertyStyle, locText("graphProperties.name"), name);

		// Stencil Type
		int stencilTypeIdex= (int)m_stencilType;
		if (ImGui::Combo(locLabel("graphProperties.type"), &stencilTypeIdex, k_szStencilTypeStrings,
						 (int)eStencilType::COUNT))
		{
			setStencilComponent(StencilComponentPtr());
			m_stencilType= (eStencilType)stencilTypeIdex;
		}

		// Stencil
		StencilComboDataSource dataSource(m_ownerGraph, m_stencilComponent, m_stencilType);
		int selectedIndex= dataSource.getCurrentStencilIndex();
		if (MkGui::drawComboBoxProperty(propertyStyle, "stencilSelection", locText("graphProperties.source"),
										&dataSource, selectedIndex))
		{
			setStencilComponent(dataSource.getEntryStencil(selectedIndex));
		}
	}
}

const ImVec4 GraphStencilProperty::editorGetIconColor() const { return MkGui::getComponentColor(); }