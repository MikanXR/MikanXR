//-- includes -----
#include "AppStage.h"
#include "LocText.h"
#include "ModalDialog_ShotExport.h"
#include "ShotExport.h"

#include "imgui.h"
#include "MkGuiDrawUtils.h"

#include <assert.h>

//-- public methods -----
ModalDialog_ShotExport::ModalDialog_ShotExport(AppStage* appStage)
	: ModalDialog(appStage)
	, m_exporter(std::make_unique<ShotExporter>())
{
}

ModalDialog_ShotExport::~ModalDialog_ShotExport()
{
	// Cancels and joins an export in flight, which removes its working directory
	m_exporter.reset();
}

bool ModalDialog_ShotExport::startShotExport(AppStage* appStage, const ShotExportRequest& request)
{
	ModalDialog_ShotExport* dialog= appStage->pushModalDialog<ModalDialog_ShotExport>();
	if (!dialog->m_exporter->start(request))
	{
		appStage->popModalDialog();
		return false;
	}

	return true;
}

void ModalDialog_ShotExport::onGui()
{
	static const char* k_popupId= "##ShotExportModal";
	if (m_bNeedsOpen)
	{
		ImGui::OpenPopup(k_popupId);
		m_bNeedsOpen= false;
	}

	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	if (ImGui::BeginPopupModal(k_popupId, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		ImGui::TextUnformatted(locText("shotExport.title"));
		ImGui::Separator();

		if (m_exporter->isFinished())
			drawResult();
		else
			drawProgress();

		ImGui::EndPopup();
	}
}

//-- private methods -----
void ModalDialog_ShotExport::drawProgress()
{
	ImGui::TextUnformatted(locText(m_bCancelRequested ? "shotExport.cancelling" : "shotExport.exporting"));
	ImGui::ProgressBar(m_exporter->getProgress(), ImVec2(360.f * MkGui::getUiScale(), 0.f));

	ImGui::Separator();
	ImGui::BeginDisabled(m_bCancelRequested);
	if (ImGui::Button(locLabel("shotExport.cancel")))
	{
		// Only signals: the dialog stays up until the worker has removed what it wrote
		m_exporter->cancel();
		m_bCancelRequested= true;
	}
	ImGui::EndDisabled();
}

void ModalDialog_ShotExport::drawResult()
{
	switch (m_exporter->getState())
	{
	case eShotExportState::succeeded:
		ImGui::TextUnformatted(locText("shotExport.succeeded"));
		ImGui::TextUnformatted(m_exporter->getOutputDirectory().string().c_str());
		break;
	case eShotExportState::cancelled:
		ImGui::TextWrapped("%s", locText("shotExport.cancelled"));
		break;
	default:
		ImGui::TextWrapped("%s", locText("shotExport.failed"));
		ImGui::TextWrapped("%s", m_exporter->getError().c_str());
		break;
	}

	ImGui::Separator();
	if (ImGui::Button(locLabel("shotExport.close")))
		onClose();
}

void ModalDialog_ShotExport::onClose()
{
	AppStage* ownerAppStage= m_ownerAppStage;

	ImGui::CloseCurrentPopup();

	assert(ownerAppStage->getCurrentModalDialog() == this);
	ownerAppStage->popModalDialog(); // deletes 'this'
}
