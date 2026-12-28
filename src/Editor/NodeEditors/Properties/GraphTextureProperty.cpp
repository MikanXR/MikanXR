// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#include "GraphTextureProperty.h"
#include "IMkTexture.h"
#include "Graphs/NodeGraph.h"
#include "Logger.h"
#include "LocText.h"
#include "MkGuiDrawUtils.h"
#include "MkGuiStyleManager.h"
#include "NodeEditorState.h"
#include "Nodes/TextureNode.h"
#include "TextureAssetReference.h"

#include "imgui.h"
#include "IconsForkAwesome.h"

// -- TextureAssetComboDataSource ---
class TextureAssetComboDataSource : public MkGui::ComboBoxDataSource
{
public:
	TextureAssetComboDataSource(GraphTexturePropertyPtr ownerProperty)
	{
		auto ownerGraph= ownerProperty->getOwnerGraph();
		int listIndex= 0;

		currentAssetRef= ownerProperty->getTextureAssetReference();

		for (AssetReferencePtr assetRef : ownerGraph->getAssetReferences())
		{
			auto textureAssetRef= std::dynamic_pointer_cast<TextureAssetReference>(assetRef);

			if (textureAssetRef)
			{
				if (textureAssetRef == currentAssetRef)
				{
					selectedAssetRefIndex= listIndex;
				}

				const std::string entryString=
					textureAssetRef ? assetRef->getShortName() : locText("graphProperties.noAssetRef");
				ComboEntry entry= {textureAssetRef, entryString};

				comboEntries.push_back(entry);
				listIndex++;
			}
		}
	}

	inline int getCurrentAssetIndex() const { return selectedAssetRefIndex; }

	inline TextureAssetReferencePtr getEntryAssetRef(int index) { return comboEntries[index].assetReference; }

	virtual int getEntryCount() const override { return (int)comboEntries.size(); }

	virtual const std::string& getEntryDisplayString(int index) const override
	{
		return comboEntries[index].entryString;
	}

private:
	struct ComboEntry
	{
		TextureAssetReferencePtr assetReference;
		std::string entryString;
	};

	TextureAssetReferencePtr currentAssetRef;
	std::vector<ComboEntry> comboEntries;
	int selectedAssetRefIndex= -1;
};

// -- GraphTexturePropertyConfig -----
configuru::Config GraphTexturePropertyConfig::writeToJSON()
{
	configuru::Config pt= GraphPropertyConfig::writeToJSON();

	pt["asset_ref_index"]= assetRefIndex;

	return pt;
}

void GraphTexturePropertyConfig::readFromJSON(const configuru::Config& pt)
{
	assetRefIndex= pt.get_or<int>("asset_ref_index", -1);

	GraphPropertyConfig::readFromJSON(pt);
}

// -- GraphModelProperty -----
bool GraphTextureProperty::loadFromConfig(GraphPropertyConfigConstPtr propConfig, const NodeGraphConfig& graphConfig)
{
	if (GraphProperty::loadFromConfig(propConfig, graphConfig))
	{
		const auto texturePropConfig= std::static_pointer_cast<const GraphTexturePropertyConfig>(propConfig);
		if (texturePropConfig->assetRefIndex != -1)
		{
			auto assetRef= getOwnerGraph()->getAssetReferenceByIndex(texturePropConfig->assetRefIndex);
			auto textureAssetRef= std::dynamic_pointer_cast<TextureAssetReference>(assetRef);
			if (textureAssetRef)
			{
				setTextureAssetReference(textureAssetRef);
				return true;
			}
			else
			{
				MIKAN_LOG_ERROR("GraphTextureProperty::loadFromConfig")
					<< "Invalid texture asset reference: " << texturePropConfig->assetRefIndex;
				setTextureAssetReference(TextureAssetReferencePtr());
			}
		}
		else
		{
			// Config says the property had an empty asset reference
			setTextureAssetReference(TextureAssetReferencePtr());
			return true;
		}
	}

	return false;
}

void GraphTextureProperty::saveToConfig(GraphPropertyConfigPtr config) const
{
	auto propConfig= std::static_pointer_cast<GraphTexturePropertyConfig>(config);

	// Default asset ref to invalid
	propConfig->assetRefIndex= -1;

	// If we have a valid asset ref, look up the index in the graph
	if (m_textureAssetRef)
	{
		propConfig->assetRefIndex= getOwnerGraph()->getAssetReferenceIndex(m_textureAssetRef);

		if (propConfig->assetRefIndex == -1)
		{
			MIKAN_LOG_ERROR("GraphTextureProperty::saveToConfig")
				<< "Texture property has orphaned asset reference: " << m_textureAssetRef->getInternalAssetPath();
		}
	}

	GraphProperty::saveToConfig(config);
}

void GraphTextureProperty::setTextureAssetReference(TextureAssetReferencePtr inAssetRef)
{
	if (m_textureAssetRef != inAssetRef)
	{
		m_textureAssetRef= inAssetRef;

		// re-create a texture from the asset reference
		auto resolvedAssetPath= m_textureAssetRef->getResolvedAssetPath();
		if (!resolvedAssetPath.empty())
		{

			m_texture= CreateMkTexture();
			m_texture->setImagePath(resolvedAssetPath);
			m_texture->reloadTextureFromImagePath();
		}
		else
		{
			m_texture= IMkTexturePtr();
		}
	}
}

void GraphTextureProperty::editorHandleMainFrameDragDrop(const NodeEditorState& editorState)
{
	auto textureNode= m_ownerGraph->createTypedNode<TextureNode>(editorState);

	// Set this as the source texture property for the new node
	auto self= std::static_pointer_cast<GraphTextureProperty>(shared_from_this());
	textureNode->setTextureSource(self);
}

void GraphTextureProperty::editorRenderPropertySheet(const NodeEditorState& editorState)
{
	MkGuiStyleConstPtr propertyStyle= editorState.styleManager->getStyle("node_editor_property_value");

	if (MkGui::drawPropertySheetHeader(editorState.styleManager->getStyle("node_editor_panel_header"),
									   locLabel("graphProperties.textureHeader")))
	{
		// Name
		std::string name= m_textureAssetRef ? m_textureAssetRef->getShortName() : locText("graphProperties.noTexture");
		MkGui::drawStaticTextProperty(propertyStyle, locText("graphProperties.name"), name);

		// Texture Asset
		TextureAssetComboDataSource dataSource(std::static_pointer_cast<GraphTextureProperty>(shared_from_this()));
		int selectedIndex= dataSource.getCurrentAssetIndex();
		if (MkGui::drawComboBoxProperty(propertyStyle, "textureSelection", locText("graphProperties.texture"),
										&dataSource, selectedIndex))
		{
			setTextureAssetReference(dataSource.getEntryAssetRef(selectedIndex));
		}

		// Drag-Drop Handling: the payload carries the project catalog's instance,
		// while this property binds to the graph's own reference by index
		auto droppedAssetRef=
			MkGui::receiveTypedDragDropPayload<TextureAssetReference>(TextureAssetReference::k_assetClassName);
		NodeGraphPtr ownerGraph= getOwnerGraph();
		if (droppedAssetRef && ownerGraph)
		{
			AssetReferencePtr graphAssetRef= ownerGraph->findOrAddAssetReference(
				TextureAssetReference::k_assetClassName, droppedAssetRef->getInternalAssetPath());
			if (graphAssetRef)
			{
				setTextureAssetReference(std::static_pointer_cast<TextureAssetReference>(graphAssetRef));
			}
		}

		// Texture
		IMkTexturePtr texture= getTextureResource();
		MkGui::drawImageProperty(propertyStyle, locText("graphProperties.preview"), texture);
	}
}

const ImVec4 GraphTextureProperty::editorGetIconColor() const { return MkGui::getTextureColor(); }