// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "AppStage.h"
#include "Shared/GuiPanel_RTPOutputComponent.h"
#include "Shared/OutputHeightPropertyGui.h"
#include "RTPOutputComponent.h"

bool GuiPanel_RTPOutputComponent::init() { return initTypedPropertyInterface<RTPOutputComponent>(); }

void GuiPanel_RTPOutputComponent::onConstruct()
{
	GuiPanel_MikanComponent::onConstruct();

	m_entityAccessor->setPropertyRenderer(
		RTPOutputDefinition::k_rtpOutputHeightPropertyId,
		[this](const PropertyDescriptorConstPtr& /*desc*/) -> bool
		{
			auto outputComp= std::static_pointer_cast<RTPOutputComponent>(m_component.lock());
			if (!outputComp)
				return false;

			int height= outputComp->getRTPOutputDefinition()->getRtpOutputHeight();
			if (OutputHeightPropertyGui::drawOutputHeightProperty(
					m_defaultGuiStyle,
					outputComp->makePropertyUIIdentifier(RTPOutputDefinition::k_rtpOutputHeightPropertyId),
					"properties.rtp_output_height", height))
			{
				addDeferredGuiEvent([outputComp, height]()
									{ outputComp->getRTPOutputDefinition()->setRtpOutputHeight(height); });
			}
			return true;
		});
}
