// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "AppStage.h"
#include "LocText.h"
#include "MkGuiDrawUtils.h"
#include "Shared/GuiPanel_TakeRecorderOutputComponent.h"
#include "StringUtils.h"
#include "TakeRecorderOutputComponent.h"

#include "IconsForkAwesome.h"
#include "imgui.h"
#include "tinyfiledialogs.h"

#include <algorithm>
#include <string>

namespace
{
// The meter's zones, as a mixing desk colors its own
constexpr float k_meterYellowFromDb= -20.f;
constexpr float k_meterRedFromDb= -9.f;
const ImU32 k_meterGreenColor= IM_COL32(96, 200, 120, 255);
const ImU32 k_meterYellowColor= IM_COL32(232, 200, 72, 255);
const ImU32 k_meterRedColor= IM_COL32(226, 86, 86, 255);
const ImU32 k_meterMutedColor= IM_COL32(150, 150, 150, 255);
// The alpha of the scale beyond the level
constexpr int k_meterDimAlpha= 56;
// Sizes at a 96 DPI display, multiplied by the UI scale where they are used
constexpr float k_meterMinWidth= 120.f;
constexpr float k_meterTickLength= 4.f;
constexpr float k_meterLabelGap= 8.f;

// The text cut to a width, ending in an ellipsis when it does not fit
std::string fitMeterText(const std::string& text, float maxWidth)
{
	if (ImGui::CalcTextSize(text.c_str()).x <= maxWidth)
		return text;

	const char* ellipsis= "...";
	std::string cut= text;
	while (!cut.empty())
	{
		// Step back one whole UTF-8 character
		size_t last= cut.size() - 1;
		while (last > 0 && ((unsigned char)cut[last] & 0xC0) == 0x80)
			--last;
		cut.erase(last);
		if (ImGui::CalcTextSize((cut + ellipsis).c_str()).x <= maxWidth)
			break;
	}
	return cut + ellipsis;
}
} // namespace

bool GuiPanel_TakeRecorderOutputComponent::init() { return initTypedPropertyInterface<TakeRecorderOutputComponent>(); }

void GuiPanel_TakeRecorderOutputComponent::onConstruct()
{
	GuiPanel_MikanComponent::onConstruct();

	m_deviceList.requestRefresh();
}

void GuiPanel_TakeRecorderOutputComponent::onGui()
{
	GuiPanel_MikanComponent::onGui();

	m_deviceList.update();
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

	// The meters run while the panel draws them
	component->requestAudioMeters();

	ImGui::Separator();
	ImGui::TextUnformatted(locText("componentPanel.audioSources"));

	const bool bEditable= component->canEditRecordingSettings();
	if (!bEditable)
	{
		ImGui::TextUnformatted(locText("componentPanel.audioSourcesLocked"));
	}

	// Edited as a copy and written back whole, which sanitizes and dedupes the labels. Each row's mute is written
	// back with it, so a mute follows its row through a rename.
	std::vector<TakeAudioSource> sources= component->getTakeRecorderOutputDefinition()->getAudioSources();
	std::vector<bool> mutedRows;
	for (const TakeAudioSource& source : sources)
	{
		mutedRows.push_back(component->isAudioSourceMuted(source.label));
	}
	bool bChanged= false;

	for (size_t sourceIndex= 0; sourceIndex < sources.size(); ++sourceIndex)
	{
		ImGui::PushID((int)sourceIndex);
		TakeAudioSource& source= sources[sourceIndex];

		// The meter reads the stored label, which an edit in progress has not replaced yet
		TakeAudioLevel level;
		const bool bHasLevel= component->getAudioLevel(source.label, level);

		ImGui::BeginDisabled(!bEditable);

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

		if (drawMuteButton(mutedRows[sourceIndex]))
		{
			mutedRows[sourceIndex]= !mutedRows[sourceIndex];
			bChanged= true;
		}

		ImGui::EndDisabled();

		// Not dimmed while a take runs, since the levels matter most then
		ImGui::SameLine();
		drawAudioMeter(bHasLevel ? &level : nullptr, mutedRows[sourceIndex]);

		ImGui::BeginDisabled(!bEditable);
		const bool bRemoved= ImGui::Button(locLabel("componentPanel.audioRemoveSource"));
		ImGui::EndDisabled();
		if (bRemoved)
		{
			sources.erase(sources.begin() + sourceIndex);
			mutedRows.erase(mutedRows.begin() + sourceIndex);
			bChanged= true;
			ImGui::PopID();
			break;
		}

		ImGui::Separator();
		ImGui::PopID();
	}

	ImGui::BeginDisabled(!bEditable);
	if (ImGui::Button(locLabel("componentPanel.audioAddSource")))
	{
		TakeAudioSource source;
		source.kind= eAudioStemKind::Input;
		source.label= audioStemKindToString(source.kind);
		sources.push_back(source);
		mutedRows.push_back(false);
		bChanged= true;
	}
	ImGui::SameLine();
	if (ImGui::Button(locLabel("componentPanel.audioRefreshDevices")))
	{
		// The lists shown stay until the new read arrives
		m_deviceList.requestRefresh();
	}
	ImGui::EndDisabled();

	if (bChanged)
	{
		addDeferredGuiEvent(
			[this, sources, mutedRows]()
			{
				if (TakeRecorderOutputComponentPtr takeRecorder= getTakeRecorderOutputComponent())
				{
					takeRecorder->setAudioSourcesWithMutes(sources, mutedRows);
				}
			});
	}
}

bool GuiPanel_TakeRecorderOutputComponent::drawMuteButton(bool bMuted)
{
	// Both glyphs get the width of the wider one, so the meter beside the button does not move when it toggles
	const float glyphWidth=
		std::max(ImGui::CalcTextSize(ICON_FK_VOLUME_UP).x, ImGui::CalcTextSize(ICON_FK_VOLUME_OFF).x);
	const float buttonWidth= glyphWidth + 2.f * ImGui::GetStyle().FramePadding.x;

	// The id leaves the glyph out, so it is the same button in both states
	const std::string label= std::string(bMuted ? ICON_FK_VOLUME_OFF : ICON_FK_VOLUME_UP) + "###mute";
	const bool bClicked= ImGui::Button(label.c_str(), ImVec2(buttonWidth, 0.f));
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
	{
		ImGui::SetTooltip("%s",
						  locText(bMuted ? "componentPanel.audioUnmuteTooltip" : "componentPanel.audioMuteTooltip"));
	}
	return bClicked;
}

void GuiPanel_TakeRecorderOutputComponent::drawAudioMeter(const TakeAudioLevel* level, bool bMuted)
{
	const float uiScale= MkGui::getUiScale();
	const float floorDb= AudioLevelMeter::k_floorDb;
	const float ceilingDb= AudioLevelMeter::k_ceilingDb;

	const ImVec2 origin= ImGui::GetCursorScreenPos();
	const float width= std::max(ImGui::GetContentRegionAvail().x, k_meterMinWidth * uiScale);
	const float barHeight= ImGui::GetTextLineHeight();
	const float tickLength= k_meterTickLength * uiScale;
	const float textHeight= ImGui::GetTextLineHeight();
	ImDrawList* drawList= ImGui::GetWindowDrawList();

	auto toX= [&](float db)
	{ return origin.x + (std::clamp(db, floorDb, ceilingDb) - floorDb) / (ceilingDb - floorDb) * width; };
	const ImVec2 barMin= origin;
	const ImVec2 barMax(origin.x + width, origin.y + barHeight);

	// Each zone drawn dim over the whole scale, and bright up to the level
	struct MeterZone
	{
		float fromDb;
		float toDb;
		ImU32 color;
	};
	const MeterZone zones[]= {
		{floorDb, k_meterYellowFromDb, k_meterGreenColor},
		{k_meterYellowFromDb, k_meterRedFromDb, k_meterYellowColor},
		{k_meterRedFromDb, ceilingDb, k_meterRedColor},
	};
	const bool bShowsLevel= level != nullptr && level->state == eAudioLevelMonitorState::Receiving;
	const float levelDb= level != nullptr ? level->levelDb : floorDb;
	for (const MeterZone& zone : zones)
	{
		const ImU32 brightColor= bMuted ? k_meterMutedColor : zone.color;
		const ImU32 dimColor= (brightColor & ~IM_COL32_A_MASK) | IM_COL32(0, 0, 0, k_meterDimAlpha);
		drawList->AddRectFilled(ImVec2(toX(zone.fromDb), barMin.y), ImVec2(toX(zone.toDb), barMax.y), dimColor);
		if (levelDb > zone.fromDb)
		{
			drawList->AddRectFilled(ImVec2(toX(zone.fromDb), barMin.y),
									ImVec2(toX(std::min(levelDb, zone.toDb)), barMax.y), brightColor);
		}
	}

	if (level != nullptr && level->heldPeakDb > floorDb)
	{
		const float peakX= toX(level->heldPeakDb);
		const ImU32 peakColor= bMuted ? k_meterMutedColor : ImGui::GetColorU32(ImGuiCol_Text);
		drawList->AddLine(ImVec2(peakX, barMin.y), ImVec2(peakX, barMax.y), peakColor, 2.f * uiScale);
	}

	// Words over the bar when there is no level to show, cut to its width with the whole text in a tooltip
	if (!bShowsLevel)
	{
		std::string words= locText("componentPanel.audioMeterOpening");
		if (level != nullptr && level->state == eAudioLevelMonitorState::SilentStream)
		{
			words= locText("componentPanel.audioMeterNoAudio");
		}
		else if (level != nullptr && level->state == eAudioLevelMonitorState::Failed)
		{
			words= level->error.empty() ? locText("componentPanel.audioMeterFailed") : level->error;
		}

		const float padX= 4.f * uiScale;
		const std::string fitted= fitMeterText(words, width - 2.f * padX);
		drawList->AddText(ImVec2(barMin.x + padX, barMin.y), ImGui::GetColorU32(ImGuiCol_Text), fitted.c_str());
		if (fitted != words && ImGui::IsMouseHoveringRect(barMin, barMax))
		{
			ImGui::SetTooltip("%s", words.c_str());
		}
	}

	// The tick scale, its labels thinned to a step that fits the width
	const ImU32 tickColor= ImGui::GetColorU32(ImGuiCol_TextDisabled);
	const float labelWidth= ImGui::CalcTextSize("-60").x + k_meterLabelGap * uiScale;
	const int spanDb= (int)(ceilingDb - floorDb);
	int stepDb= spanDb;
	for (int candidateStepDb : {10, 20, 30, spanDb})
	{
		const int labelCount= spanDb / candidateStepDb + 1;
		if (labelCount * labelWidth <= width)
		{
			stepDb= candidateStepDb;
			break;
		}
	}
	for (int db= (int)floorDb; db <= (int)ceilingDb; db+= 10)
	{
		const float tickX= toX((float)db);
		const bool bLabeled= (db - (int)floorDb) % stepDb == 0;
		drawList->AddLine(ImVec2(tickX, barMax.y),
						  ImVec2(tickX, barMax.y + (bLabeled ? tickLength : tickLength * 0.5f)), tickColor);
		if (!bLabeled)
			continue;

		// The end labels stay inside the bar's span
		const std::string text= std::to_string(db);
		const float textWidth= ImGui::CalcTextSize(text.c_str()).x;
		const float textX= std::clamp(tickX - textWidth * 0.5f, barMin.x, barMax.x - textWidth);
		drawList->AddText(ImVec2(textX, barMax.y + tickLength), tickColor, text.c_str());
	}

	ImGui::Dummy(ImVec2(width, barHeight + tickLength + textHeight));
}

bool GuiPanel_TakeRecorderOutputComponent::drawDevicePicker(TakeAudioSource& source)
{
	const std::vector<AudioDeviceInfo>& devices= m_deviceList.getDevices(source.kind);

	// A stored device that is not plugged in stays stored, and says so. Until the first lists arrive it shows as
	// stored, since nothing says it is missing yet.
	std::string preview= locText("componentPanel.audioDefaultDevice");
	if (!source.deviceId.empty())
	{
		auto deviceIt= std::find_if(devices.begin(), devices.end(),
									[&source](const AudioDeviceInfo& device) { return device.id == source.deviceId; });
		if (deviceIt != devices.end())
		{
			preview= deviceIt->name;
		}
		else if (m_deviceList.hasLoaded())
		{
			preview= locFormat("componentPanel.audioMissingDeviceFmt", source.deviceId.c_str());
		}
		else
		{
			preview= source.deviceId;
		}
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

TakeRecorderOutputComponentPtr GuiPanel_TakeRecorderOutputComponent::getTakeRecorderOutputComponent() const
{
	return std::static_pointer_cast<TakeRecorderOutputComponent>(getComponent());
}
