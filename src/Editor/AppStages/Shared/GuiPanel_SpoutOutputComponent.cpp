// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "AppStage.h"
#include "Shared/GuiPanel_SpoutOutputComponent.h"
#include "Shared/OutputHeightPropertyGui.h"
#include "SpoutOutputComponent.h"

bool GuiPanel_SpoutOutputComponent::init() { return initTypedPropertyInterface<SpoutOutputComponent>(); }

void GuiPanel_SpoutOutputComponent::onConstruct()
{
	GuiPanel_MikanComponent::onConstruct();

	m_entityAccessor->setPropertyRenderer(
		SpoutOutputDefinition::k_spoutOutputHeightPropertyId,
		[this](const PropertyDescriptorConstPtr& /*desc*/) -> bool
		{
			auto outputComp= std::static_pointer_cast<SpoutOutputComponent>(m_component.lock());
			if (!outputComp)
				return false;

			int height= outputComp->getSpoutOutputDefinition()->getSpoutOutputHeight();
			if (OutputHeightPropertyGui::drawOutputHeightProperty(
					m_defaultGuiStyle,
					outputComp->makePropertyUIIdentifier(SpoutOutputDefinition::k_spoutOutputHeightPropertyId),
					"SpoutOutputComponent.spout_output_height", height))
			{
				addDeferredGuiEvent([outputComp, height]()
									{ outputComp->getSpoutOutputDefinition()->setSpoutOutputHeight(height); });
			}
			return true;
		});
}
