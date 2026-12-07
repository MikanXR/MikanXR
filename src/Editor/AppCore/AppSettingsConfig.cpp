// -- includes -----
#include "AppSettingsConfig.h"
#include "ComponentNaming.h"

#include <algorithm>

// -- Profile Config
const std::string AppSettingsConfig::k_lastProjectPathPropertyId= "lastProjectFilePath";
const std::string AppSettingsConfig::k_appLanguagePropertyId= "appLanguage";
const std::string AppSettingsConfig::k_uiScalePropertyId= "uiScale";
const std::string AppSettingsConfig::k_scriptEditorCommandPropertyId= "scriptEditorCommand";
const std::string AppSettingsConfig::k_defaultScriptEditorCommand= "code --reuse-window {project} --goto {file}:{line}";
const std::string AppSettingsConfig::k_legacyScriptEditorCommand= "code --reuse-window";
const std::string AppSettingsConfig::k_httpServerPortPropertyId= "httpServerPort";
const std::string AppSettingsConfig::k_httpServerAllowRemotePropertyId= "httpServerAllowRemote";
const std::string AppSettingsConfig::k_automationServerEnabledPropertyId= "automationServerEnabled";
const std::string AppSettingsConfig::k_automationServerPortPropertyId= "automationServerPort";
const std::string AppSettingsConfig::k_spoutLogEnabledPropertyId= "spoutLogEnabled";
const std::string AppSettingsConfig::k_trackingRuntimeSetupModePropertyId= "trackingRuntimeSetupMode";

namespace
{
const std::string k_trackingRuntimeSetupModeStrings[(int)AppSettingsConfig::eTrackingRuntimeSetupMode::COUNT]= {
	"ask", "leave"};
} // namespace
const std::string AppSettingsConfig::k_editBundledResourcesPropertyId= "editBundledResources";
const std::string AppSettingsConfig::k_arkitDebugChannelEnabledPropertyId= "arkitDebugChannelEnabled";
const std::string AppSettingsConfig::k_arkitDebugChannelPortPropertyId= "arkitDebugChannelPort";
const std::string AppSettingsConfig::k_remoteClientRelayUrlPropertyId= "remoteClientRelayUrl";
const std::string AppSettingsConfig::k_remoteClientMaxBitrateKbpsPropertyId= "remoteClientMaxBitrateKbps";
const std::string AppSettingsConfig::k_componentNamePrefixesPropertyId= "componentNamePrefixes";

AppSettingsConfig::AppSettingsConfig(const std::string& fnamebase)
	: CommonConfig(fnamebase) {};

configuru::Config AppSettingsConfig::writeToJSON()
{
	configuru::Config pt= CommonConfig::writeToJSON();

	pt[k_lastProjectPathPropertyId]= m_lastProjectPath.string();
	pt[k_appLanguagePropertyId]= m_appLanguage;
	pt[k_uiScalePropertyId]= m_uiScale;
	pt[k_scriptEditorCommandPropertyId]= m_scriptEditorCommand;
	pt[k_httpServerPortPropertyId]= m_httpServerPort;
	pt[k_httpServerAllowRemotePropertyId]= m_bHttpServerAllowRemote;
	pt[k_automationServerEnabledPropertyId]= m_bAutomationServerEnabled;
	pt[k_automationServerPortPropertyId]= m_automationServerPort;
	pt[k_spoutLogEnabledPropertyId]= m_bSpoutLogEnabled;
	pt[k_trackingRuntimeSetupModePropertyId]= k_trackingRuntimeSetupModeStrings[(int)m_trackingRuntimeSetupMode];
	pt[k_editBundledResourcesPropertyId]= m_bEditBundledResources;
	pt[k_arkitDebugChannelEnabledPropertyId]= m_bARKitDebugChannelEnabled;
	pt[k_arkitDebugChannelPortPropertyId]= m_arkitDebugChannelPort;
	pt[k_remoteClientRelayUrlPropertyId]= m_remoteClientRelayUrl;
	pt[k_remoteClientMaxBitrateKbpsPropertyId]= m_remoteClientMaxBitrateKbps;
	writeStdMap(pt, k_componentNamePrefixesPropertyId, m_componentNamePrefixes);

	return pt;
}

void AppSettingsConfig::readFromJSON(const configuru::Config& pt)
{
	CommonConfig::readFromJSON(pt);

	m_lastProjectPath= pt.get_or<std::string>(k_lastProjectPathPropertyId, m_lastProjectPath.string());
	m_appLanguage= pt.get_or<std::string>(k_appLanguagePropertyId, m_appLanguage);
	m_uiScale= std::clamp(pt.get_or<float>(k_uiScalePropertyId, m_uiScale), k_minUiScale, k_maxUiScale);
	m_scriptEditorCommand= pt.get_or<std::string>(k_scriptEditorCommandPropertyId, m_scriptEditorCommand);
	// The old default predates the {project}/{file}/{line} placeholders, so a
	// stored copy of it upgrades to the new default rather than sticking on it
	if (m_scriptEditorCommand == k_legacyScriptEditorCommand)
		m_scriptEditorCommand= k_defaultScriptEditorCommand;
	m_httpServerPort= pt.get_or<int>(k_httpServerPortPropertyId, m_httpServerPort);
	m_bHttpServerAllowRemote= pt.get_or<bool>(k_httpServerAllowRemotePropertyId, m_bHttpServerAllowRemote);
	m_bAutomationServerEnabled= pt.get_or<bool>(k_automationServerEnabledPropertyId, m_bAutomationServerEnabled);
	m_automationServerPort= pt.get_or<int>(k_automationServerPortPropertyId, m_automationServerPort);
	m_bSpoutLogEnabled= pt.get_or<bool>(k_spoutLogEnabledPropertyId, m_bSpoutLogEnabled);
	{
		const std::string modeString= pt.get_or<std::string>(k_trackingRuntimeSetupModePropertyId, "");
		for (int modeIndex= 0; modeIndex < (int)eTrackingRuntimeSetupMode::COUNT; ++modeIndex)
		{
			if (modeString == k_trackingRuntimeSetupModeStrings[modeIndex])
			{
				m_trackingRuntimeSetupMode= (eTrackingRuntimeSetupMode)modeIndex;
			}
		}
	}
	m_bEditBundledResources= pt.get_or<bool>(k_editBundledResourcesPropertyId, m_bEditBundledResources);
	m_bARKitDebugChannelEnabled= pt.get_or<bool>(k_arkitDebugChannelEnabledPropertyId, m_bARKitDebugChannelEnabled);
	m_arkitDebugChannelPort= pt.get_or<int>(k_arkitDebugChannelPortPropertyId, m_arkitDebugChannelPort);
	m_remoteClientRelayUrl= pt.get_or<std::string>(k_remoteClientRelayUrlPropertyId, m_remoteClientRelayUrl);
	m_remoteClientMaxBitrateKbps= pt.get_or<int>(k_remoteClientMaxBitrateKbpsPropertyId, m_remoteClientMaxBitrateKbps);
	readStdMap(pt, k_componentNamePrefixesPropertyId, m_componentNamePrefixes);
}

void AppSettingsConfig::setLastProjectPath(const std::filesystem::path& projectPath)
{
	if (m_lastProjectPath != projectPath)
	{
		m_lastProjectPath= projectPath;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_lastProjectPathPropertyId));
	}
}

void AppSettingsConfig::setAppLanguage(const std::string& appLanguage)
{
	if (m_appLanguage != appLanguage)
	{
		m_appLanguage= appLanguage;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_appLanguagePropertyId));
	}
}

void AppSettingsConfig::setUiScale(float scale)
{
	const float clampedScale= std::clamp(scale, k_minUiScale, k_maxUiScale);

	if (m_uiScale != clampedScale)
	{
		m_uiScale= clampedScale;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_uiScalePropertyId));
	}
}

void AppSettingsConfig::setScriptEditorCommand(const std::string& command)
{
	if (m_scriptEditorCommand != command)
	{
		m_scriptEditorCommand= command;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_scriptEditorCommandPropertyId));
	}
}

void AppSettingsConfig::setHttpServerPort(int port)
{
	if (m_httpServerPort != port)
	{
		m_httpServerPort= port;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_httpServerPortPropertyId));
	}
}

void AppSettingsConfig::setHttpServerAllowRemote(bool bAllow)
{
	if (m_bHttpServerAllowRemote != bAllow)
	{
		m_bHttpServerAllowRemote= bAllow;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_httpServerAllowRemotePropertyId));
	}
}

void AppSettingsConfig::setAutomationServerEnabled(bool bEnabled)
{
	if (m_bAutomationServerEnabled != bEnabled)
	{
		m_bAutomationServerEnabled= bEnabled;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_automationServerEnabledPropertyId));
	}
}

void AppSettingsConfig::setAutomationServerPort(int port)
{
	if (m_automationServerPort != port)
	{
		m_automationServerPort= port;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_automationServerPortPropertyId));
	}
}

void AppSettingsConfig::setTrackingRuntimeSetupMode(eTrackingRuntimeSetupMode mode)
{
	if (m_trackingRuntimeSetupMode != mode)
	{
		m_trackingRuntimeSetupMode= mode;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_trackingRuntimeSetupModePropertyId));
	}
}

void AppSettingsConfig::setSpoutLogEnabled(bool bEnabled)
{
	if (m_bSpoutLogEnabled != bEnabled)
	{
		m_bSpoutLogEnabled= bEnabled;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_spoutLogEnabledPropertyId));
	}
}

void AppSettingsConfig::setEditBundledResources(bool bEditable)
{
	if (m_bEditBundledResources != bEditable)
	{
		m_bEditBundledResources= bEditable;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_editBundledResourcesPropertyId));
	}
}

void AppSettingsConfig::setARKitDebugChannelEnabled(bool bEnabled)
{
	if (m_bARKitDebugChannelEnabled != bEnabled)
	{
		m_bARKitDebugChannelEnabled= bEnabled;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_arkitDebugChannelEnabledPropertyId));
	}
}

void AppSettingsConfig::setARKitDebugChannelPort(int port)
{
	if (m_arkitDebugChannelPort != port)
	{
		m_arkitDebugChannelPort= port;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_arkitDebugChannelPortPropertyId));
	}
}

void AppSettingsConfig::setRemoteClientRelayUrl(const std::string& relayUrl)
{
	if (m_remoteClientRelayUrl != relayUrl)
	{
		m_remoteClientRelayUrl= relayUrl;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_remoteClientRelayUrlPropertyId));
	}
}

void AppSettingsConfig::setRemoteClientMaxBitrateKbps(int bitrateKbps)
{
	if (m_remoteClientMaxBitrateKbps != bitrateKbps)
	{
		m_remoteClientMaxBitrateKbps= bitrateKbps;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_remoteClientMaxBitrateKbpsPropertyId));
	}
}

bool AppSettingsConfig::scriptEditorCommandHasPlaceholders(const std::string& command)
{
	return command.find("{file}") != std::string::npos;
}

std::string AppSettingsConfig::getComponentNamePrefix(const std::string& componentClassName) const
{
	auto it= m_componentNamePrefixes.find(componentClassName);
	if (it != m_componentNamePrefixes.end())
		return it->second;

	return getDefaultComponentNamePrefix(componentClassName);
}

void AppSettingsConfig::setComponentNamePrefix(const std::string& componentClassName, const std::string& prefix)
{
	if (getComponentNamePrefix(componentClassName) == prefix)
		return;

	if (prefix == getDefaultComponentNamePrefix(componentClassName))
		m_componentNamePrefixes.erase(componentClassName);
	else
		m_componentNamePrefixes[componentClassName]= prefix;

	notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_componentNamePrefixesPropertyId));
}

void AppSettingsConfig::resetComponentNamePrefixes()
{
	if (m_componentNamePrefixes.empty())
		return;

	m_componentNamePrefixes.clear();
	notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_componentNamePrefixesPropertyId));
}
