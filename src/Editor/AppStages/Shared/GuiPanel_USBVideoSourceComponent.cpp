// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "AppStage.h"
#include "Shared/GuiPanel_USBVideoSourceComponent.h"
#include "IEditorWindow.h"
#include "LocText.h"
#include "TransactionHistory.h"
#include "USBVideoSourceComponent.h"
#include "USBVideoSourceSystem.h"
#include "Shared/VideoSourceStatusGui.h"

#include "imgui.h"

#include <algorithm>
#include <cctype>

bool GuiPanel_USBVideoSourceComponent::init()
{
	m_usbVideoSourceSystem= getOwnerAppStage()->getObjectSystemOfType<USBVideoSourceSystem>();
	return initTypedPropertyInterface<USBVideoSourceComponent>();
}

void GuiPanel_USBVideoSourceComponent::onConstruct()
{
	GuiPanel_MikanComponent::onConstruct();

	// USB device path dropdown
	m_entityAccessor->setPropertyRenderer(
		USBVideoSourceDefinition::k_desiredDevicePathPropertyId,
		[this](const PropertyDescriptorConstPtr& /*desc*/) -> bool
		{
			auto usbComp= getUSBVideoSourceComponent();
			if (!usbComp)
				return false;

			// The dropdown reads as friendly names; the device path is the value
			// behind each entry and the tooltip on the row.
			auto usbSystem= getUSBVideoSourceSystem();
			USBVideoSourcePathMap devicePathMap;
			if (usbSystem)
				usbSystem->getConnectedUSBVideoSourcePathMap(devicePathMap);

			m_connectedDevicePaths.clear();
			std::vector<std::string> friendlyNames;
			for (const auto& [devicePath, friendlyName] : devicePathMap)
			{
				m_connectedDevicePaths.push_back(devicePath);
				friendlyNames.push_back(friendlyName);
			}
			m_deviceDataSource.setEntries(friendlyNames);

			const std::string& currentPath= usbComp->getUSBVideoSourceDefinition()->getDevicePath();
			auto currentIt= std::find(m_connectedDevicePaths.begin(), m_connectedDevicePaths.end(), currentPath);
			int selectedIndex=
				(currentIt != m_connectedDevicePaths.end()) ? (int)(currentIt - m_connectedDevicePaths.begin()) : -1;

			const bool bSelectionChanged= MkGui::drawComboBoxProperty(
				m_defaultGuiStyle,
				usbComp->makePropertyUIIdentifier(USBVideoSourceDefinition::k_desiredDevicePathPropertyId),
				locText("componentPanel.usbDevice"), &m_deviceDataSource, selectedIndex);

			if (selectedIndex >= 0 && selectedIndex < (int)m_connectedDevicePaths.size())
			{
				ImGui::SetItemTooltip("%s", m_connectedDevicePaths[selectedIndex].c_str());

				if (bSelectionChanged)
				{
					const std::string newPath= m_connectedDevicePaths[selectedIndex];
					addDeferredGuiEvent([usbComp, newPath]()
										{ usbComp->getUSBVideoSourceDefinition()->setDevicePath(newPath); });
				}
			}
			return true;
		});

	// Video resolution dropdown
	m_entityAccessor->setPropertyRenderer(
		USBVideoSourceDefinition::k_videoResolutionPropertyId,
		[this](const PropertyDescriptorConstPtr& /*desc*/) -> bool
		{
			auto usbComp= getUSBVideoSourceComponent();
			if (!usbComp)
				return false;

			std::vector<std::string> resolutions;
			usbComp->getVideoResolutionNames(resolutions);
			m_resolutionDataSource.setEntries(resolutions);

			std::string currentResolution;
			usbComp->getVideoModeResolutionName(currentResolution);
			int selectedIndex= m_resolutionDataSource.getEntryIndexByString(currentResolution);

			if (MkGui::drawComboBoxProperty(
					m_defaultGuiStyle,
					usbComp->makePropertyUIIdentifier(USBVideoSourceDefinition::k_videoResolutionPropertyId),
					locText("componentPanel.resolution"), &m_resolutionDataSource, selectedIndex))
			{
				if (selectedIndex >= 0)
				{
					const std::string newResolution= m_resolutionDataSource.getEntryDisplayString(selectedIndex);
					addDeferredGuiEvent(
						[usbComp, newResolution]()
						{
							std::string frameRate, format;
							usbComp->getVideoModeFrameRateName(frameRate);
							usbComp->getVideoModeFormatName(format);
							usbComp->setVideoModeToBestMatch(newResolution, frameRate, format);
						});
				}
			}
			return true;
		});

	// Video frame rate dropdown
	m_entityAccessor->setPropertyRenderer(
		USBVideoSourceDefinition::k_videoFrameRatePropertyId,
		[this](const PropertyDescriptorConstPtr& /*desc*/) -> bool
		{
			auto usbComp= getUSBVideoSourceComponent();
			if (!usbComp)
				return false;

			std::vector<std::string> frameRates;
			usbComp->getVideoFrameRateNames(frameRates);
			m_frameRateDataSource.setEntries(frameRates);

			std::string currentFrameRate;
			usbComp->getVideoModeFrameRateName(currentFrameRate);
			int selectedIndex= m_frameRateDataSource.getEntryIndexByString(currentFrameRate);

			if (MkGui::drawComboBoxProperty(
					m_defaultGuiStyle,
					usbComp->makePropertyUIIdentifier(USBVideoSourceDefinition::k_videoFrameRatePropertyId),
					locText("componentPanel.frameRate"), &m_frameRateDataSource, selectedIndex))
			{
				if (selectedIndex >= 0)
				{
					const std::string newFrameRate= m_frameRateDataSource.getEntryDisplayString(selectedIndex);
					addDeferredGuiEvent(
						[usbComp, newFrameRate]()
						{
							std::string resolution, format;
							usbComp->getVideoModeResolutionName(resolution);
							usbComp->getVideoModeFormatName(format);
							usbComp->setVideoModeToBestMatch(resolution, newFrameRate, format);
						});
				}
			}
			return true;
		});

	// Video format dropdown
	m_entityAccessor->setPropertyRenderer(
		USBVideoSourceDefinition::k_videoFormatPropertyId,
		[this](const PropertyDescriptorConstPtr& /*desc*/) -> bool
		{
			auto usbComp= getUSBVideoSourceComponent();
			if (!usbComp)
				return false;

			std::vector<std::string> formats;
			usbComp->getVideoFormatNames(formats);
			m_formatDataSource.setEntries(formats);

			std::string currentFormat;
			usbComp->getVideoModeFormatName(currentFormat);
			int selectedIndex= m_formatDataSource.getEntryIndexByString(currentFormat);

			if (MkGui::drawComboBoxProperty(
					m_defaultGuiStyle,
					usbComp->makePropertyUIIdentifier(USBVideoSourceDefinition::k_videoFormatPropertyId),
					locText("componentPanel.format"), &m_formatDataSource, selectedIndex))
			{
				if (selectedIndex >= 0)
				{
					const std::string newFormat= m_formatDataSource.getEntryDisplayString(selectedIndex);
					addDeferredGuiEvent(
						[usbComp, newFormat]()
						{
							std::string resolution, frameRate;
							usbComp->getVideoModeResolutionName(resolution);
							usbComp->getVideoModeFrameRateName(frameRate);
							usbComp->setVideoModeToBestMatch(resolution, frameRate, newFormat);
						});
				}
			}
			return true;
		});
}

void GuiPanel_USBVideoSourceComponent::onGui()
{
	GuiPanel_MikanComponent::onGui();

	auto usbComp= getUSBVideoSourceComponent();
	if (!usbComp)
		return;

	// Draw a slider for each supported video setting
	bool anySettingSupported= false;
	for (int settingIndex= 0; settingIndex < (int)eVideoSettingType::COUNT; ++settingIndex)
	{
		const eVideoSettingType settingType= (eVideoSettingType)settingIndex;
		if (!usbComp->isVideoSettingSupported(settingType))
			continue;

		float fraction= 0.0f;
		if (!usbComp->getVideoSettingAsFloatFraction(settingType, fraction))
			continue;

		if (!anySettingSupported)
		{
			ImGui::Separator();
			anySettingSupported= true;
		}

		// Build display label: capitalize first char, replace '_' with ' '
		const std::string& prefix= USBVideoSourceComponent::k_videoSettingPropertyPrefixes[settingIndex];
		std::string label= prefix;
		if (!label.empty())
			label[0]= (char)std::toupper((unsigned char)label[0]);
		std::replace(label.begin(), label.end(), '_', ' ');

		const std::string fieldName= prefix + "_slider";
		if (MkGui::drawFloatSliderProperty(m_defaultGuiStyle, fieldName, label, fraction, 0.0f, 1.0f, 0.0f, 100.0f))
		{
			addDeferredGuiEvent([usbComp, settingType, fraction]()
								{ usbComp->setVideoSettingAsFloatFraction(settingType, fraction); });
		}

		// Bracket the slider drag as one transaction gesture while keeping
		// the per-frame writes flowing for live camera preview
		TransactionHistory* transactionHistory= getOwnerAppStage()->getOwnerWindow()->getTransactionHistory();
		if (transactionHistory != nullptr)
		{
			if (ImGui::IsItemActive())
			{
				transactionHistory->beginGesture("gui:" + fieldName);
			}
			else if (ImGui::IsItemDeactivated())
			{
				transactionHistory->endGesture();
			}
		}
	}
}

USBVideoSourceSystemPtr GuiPanel_USBVideoSourceComponent::getUSBVideoSourceSystem() const
{
	return m_usbVideoSourceSystem.lock();
}

USBVideoSourceComponentPtr GuiPanel_USBVideoSourceComponent::getUSBVideoSourceComponent() const
{
	MikanComponentPtr component= m_component.lock();
	if (component)
	{
		return std::static_pointer_cast<USBVideoSourceComponent>(component);
	}
	return nullptr;
}

void GuiPanel_USBVideoSourceComponent::drawCompactGui()
{
	GuiPanel_EntityAccessorPtr entityAccessor= getPropertyInterface();

	static const std::set<std::string> compactProperties= {MikanComponentDefinition::k_componentNamePropertyId,
														   USBVideoSourceDefinition::k_desiredDevicePathPropertyId,
														   USBVideoSourceComponent::k_currentFriendlyNamePropertyId,
														   USBVideoSourceDefinition::k_videoResolutionPropertyId,
														   USBVideoSourceDefinition::k_videoFrameRatePropertyId,
														   USBVideoSourceDefinition::k_videoFormatPropertyId};
	static const std::set<std::string> compactFunctions= {USBVideoSourceComponent::k_showVideoSourceSettingsFunctionId};
	entityAccessor->drawPropertiesGui(compactProperties);
	VideoSourceStatusGui::drawIntrinsicsWarning(getUSBVideoSourceComponent());
	entityAccessor->drawFunctionsGui(compactFunctions);
}