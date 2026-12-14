#include "AppStage.h"
#include "LocText.h"
#include "MkGuiDrawUtils.h"
#include "Shared/GuiPanel_TakeRecorderOutputComponent.h"
#include "StringUtils.h"
#include "TakeRecorderOutputComponent.h"

#include "imgui.h"
#include "tinyfiledialogs.h"

#include <algorithm>
#include <string>

bool GuiPanel_TakeRecorderOutputComponent::init() { return initTypedPropertyInterface<TakeRecorderOutputComponent>(); }

void GuiPanel_TakeRecorderOutputComponent::onConstruct()
{
	GuiPanel_MikanComponent::onConstruct();

	refreshDevices();
}

void GuiPanel_TakeRecorderOutputComponent::onGui()
{
	GuiPanel_MikanComponent::onGui();

	drawOutputFolder();
	drawAudioSources();
}

void GuiPanel_TakeRecorderOutputComponent::drawOutputFolder()
{
	TakeRecorderOutputComponentPtr component= getTakeRecorderOutputComponent();
	if (!component)
		return;

	ImGui::Separator();
	ImGui::TextUnformatted(locText("componentPanel.outputFolder"));

	const std::string& storedFolder= component->getTakeRecorderOutputDefinition()->getOutputFolder();
	ImGui::TextWrapped("%s",
					   storedFolder.empty() ? locText("componentPanel.outputFolderDefault") : storedFolder.c_str());

	ImGui::BeginDisabled(!component->canEditRecordingSettings());
	if (ImGui::Button(locLabel("componentPanel.outputFolderBrowse")))
	{
		addDeferredGuiEvent(
			[this]()
			{
				TakeRecorderOutputComponentPtr takeRecorder= getTakeRecorderOutputComponent();
				if (!takeRecorder)
					return;

				const std::string defaultPath= (takeRecorder->resolveOutputFolder() / "").string();
				const char* picked=
					tinyfd_selectFolderDialog(locText("componentPanel.outputFolderDialogTitle"), defaultPath.c_str());
				if (picked != nullptr && picked[0] != '\0')
				{
					takeRecorder->setOutputFolder(picked);
				}
			});
	}
	ImGui::SameLine();
	if (ImGui::Button(locLabel("componentPanel.outputFolderReset")))
	{
		addDeferredGuiEvent(
			[this]()
			{
				if (TakeRecorderOutputComponentPtr takeRecorder= getTakeRecorderOutputComponent())
				{
					takeRecorder->setOutputFolder(std::string());
				}
			});
	}
	ImGui::EndDisabled();
}

void GuiPanel_TakeRecorderOutputComponent::drawAudioSources()
{
	TakeRecorderOutputComponentPtr component= getTakeRecorderOutputComponent();
	if (!component)
		return;

	ImGui::Separator();
	ImGui::TextUnformatted(locText("componentPanel.audioSources"));

	const bool bEditable= component->canEditRecordingSettings();
	if (!bEditable)
	{
		ImGui::TextUnformatted(locText("componentPanel.audioSourcesLocked"));
	}
	ImGui::BeginDisabled(!bEditable);

	// Edited as a copy and written back whole, which sanitizes and dedupes the labels
	std::vector<TakeAudioSource> sources= component->getTakeRecorderOutputDefinition()->getAudioSources();
	bool bChanged= false;

	for (size_t sourceIndex= 0; sourceIndex < sources.size(); ++sourceIndex)
	{
		ImGui::PushID((int)sourceIndex);
		TakeAudioSource& source= sources[sourceIndex];

		// Applied when the field is left, so a label being typed is not rewritten under the cursor
		char labelBuffer[64];
		StringUtils::copyString(labelBuffer, sizeof(labelBuffer), source.label.c_str());
		ImGui::SetNextItemWidth(160.f * MkGui::getUiScale());
		ImGui::InputText(locLabel("componentPanel.audioLabel"), labelBuffer, sizeof(labelBuffer));
		if (ImGui::IsItemDeactivatedAfterEdit())
		{
			source.label= labelBuffer;
			bChanged= true;
		}

		int kindIndex= source.kind == eAudioStemKind::Loopback ? 1 : 0;
		const char* kindNames[]= {locText("componentPanel.audioKindInput"),
								  locText("componentPanel.audioKindLoopback")};
		ImGui::SetNextItemWidth(160.f * MkGui::getUiScale());
		if (ImGui::Combo(locLabel("componentPanel.audioKind"), &kindIndex, kindNames, IM_ARRAYSIZE(kindNames)))
		{
			const eAudioStemKind kind= kindIndex == 1 ? eAudioStemKind::Loopback : eAudioStemKind::Input;
			if (kind != source.kind)
			{
				// A device id names a device of one kind only
				source.kind= kind;
				source.deviceId.clear();
				bChanged= true;
			}
		}

		bChanged|= drawDevicePicker(source);

		if (ImGui::Button(locLabel("componentPanel.audioRemoveSource")))
		{
			sources.erase(sources.begin() + sourceIndex);
			bChanged= true;
			ImGui::PopID();
			break;
		}

		ImGui::Separator();
		ImGui::PopID();
	}

	if (ImGui::Button(locLabel("componentPanel.audioAddSource")))
	{
		TakeAudioSource source;
		source.kind= eAudioStemKind::Input;
		source.label= audioStemKindToString(source.kind);
		sources.push_back(source);
		bChanged= true;
	}
	ImGui::SameLine();
	if (ImGui::Button(locLabel("componentPanel.audioRefreshDevices")))
	{
		refreshDevices();
	}

	ImGui::EndDisabled();

	if (bChanged)
	{
		addDeferredGuiEvent(
			[this, sources]()
			{
				if (TakeRecorderOutputComponentPtr takeRecorder= getTakeRecorderOutputComponent())
				{
					takeRecorder->setAudioSources(sources);
				}
			});
	}
}

bool GuiPanel_TakeRecorderOutputComponent::drawDevicePicker(TakeAudioSource& source)
{
	const std::vector<AudioDeviceInfo>& devices=
		source.kind == eAudioStemKind::Loopback ? m_loopbackDevices : m_inputDevices;

	// A stored device that is not plugged in stays stored, and says so
	std::string preview= locText("componentPanel.audioDefaultDevice");
	if (!source.deviceId.empty())
	{
		auto deviceIt= std::find_if(devices.begin(), devices.end(),
									[&source](const AudioDeviceInfo& device) { return device.id == source.deviceId; });
		preview= deviceIt != devices.end() ? deviceIt->name
										   : locFormat("componentPanel.audioMissingDeviceFmt", source.deviceId.c_str());
	}

	bool bChanged= false;
	ImGui::SetNextItemWidth(320.f * MkGui::getUiScale());
	if (ImGui::BeginCombo(locLabel("componentPanel.audioDevice"), preview.c_str()))
	{
		if (ImGui::Selectable(locText("componentPanel.audioDefaultDevice"), source.deviceId.empty()))
		{
			bChanged= !source.deviceId.empty();
			source.deviceId.clear();
		}

		for (size_t deviceIndex= 0; deviceIndex < devices.size(); ++deviceIndex)
		{
			const AudioDeviceInfo& device= devices[deviceIndex];
			ImGui::PushID((int)deviceIndex);
			if (ImGui::Selectable(device.name.c_str(), source.deviceId == device.id))
			{
				bChanged= source.deviceId != device.id;
				source.deviceId= device.id;
			}
			ImGui::PopID();
		}

		ImGui::EndCombo();
	}

	return bChanged;
}

void GuiPanel_TakeRecorderOutputComponent::refreshDevices()
{
	m_inputDevices= AudioCapture::listDevices(eAudioStemKind::Input);
	m_loopbackDevices= AudioCapture::listDevices(eAudioStemKind::Loopback);
}

TakeRecorderOutputComponentPtr GuiPanel_TakeRecorderOutputComponent::getTakeRecorderOutputComponent() const
{
	return std::static_pointer_cast<TakeRecorderOutputComponent>(getComponent());
}
