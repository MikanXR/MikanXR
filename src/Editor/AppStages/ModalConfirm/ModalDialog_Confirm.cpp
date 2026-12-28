// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

//-- includes -----
#include "AppStage.h"
#include "LocText.h"
#include "ModalDialog_Confirm.h"

#include "imgui.h"

#include <assert.h>

//-- public methods -----
ModalDialog_Confirm::ModalDialog_Confirm(AppStage* appStage)
	: ModalDialog(appStage)
{
}

bool ModalDialog_Confirm::confirmQuestion(AppStage* appStage, const std::string& title, const std::string& question,
										  ConfirmCallback acceptCallback, ConfirmCallback rejectCallback,
										  StillOpenCallback isStillOpen)
{
	ModalDialog_Confirm* confirmModal= appStage->pushModalDialog<ModalDialog_Confirm>();

	if (!confirmModal->init(title, question, acceptCallback, rejectCallback, isStillOpen))
	{
		appStage->popModalDialog();
		return false;
	}

	return true;
}

bool ModalDialog_Confirm::init(const std::string& title, const std::string& question, ConfirmCallback acceptCallback,
							   ConfirmCallback rejectCallback, StillOpenCallback isStillOpen)
{
	m_title= title;
	m_question= question;
	m_acceptCallback= acceptCallback;
	m_rejectCallback= rejectCallback;
	m_isStillOpen= isStillOpen;
	return true;
}

void ModalDialog_Confirm::onGui()
{
	static const char* k_popupId= "##ConfirmModal";

	// Only the dialog on top of the stack can leave it
	const bool bExpired= m_isStillOpen && !m_isStillOpen() && m_ownerAppStage->getCurrentModalDialog() == this;

	if (bExpired && m_bNeedsOpen)
	{
		onQuestionExpired();
		return;
	}

	if (m_bNeedsOpen)
	{
		ImGui::OpenPopup(k_popupId);
		m_bNeedsOpen= false;
	}

	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	if (ImGui::BeginPopupModal(k_popupId, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		ImGui::TextUnformatted(m_title.c_str());
		ImGui::Separator();
		ImGui::TextUnformatted(m_question.c_str());
		ImGui::Spacing();

		if (bExpired)
		{
			ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
			onQuestionExpired();
			return;
		}

		bool accepted= false, rejected= false;
		if (ImGui::Button(locLabel("modals.yes")))
		{
			ImGui::CloseCurrentPopup();
			accepted= true;
		}
		ImGui::SameLine();
		if (ImGui::Button(locLabel("modals.no")))
		{
			ImGui::CloseCurrentPopup();
			rejected= true;
		}
		ImGui::EndPopup();

		if (accepted)
			onAcceptQuestion();
		else if (rejected)
			onRejectQuestion();
	}
}

void ModalDialog_Confirm::onAcceptQuestion()
{
	ConfirmCallback callback= std::move(m_acceptCallback);
	AppStage* ownerAppStage= m_ownerAppStage;

	assert(ownerAppStage->getCurrentModalDialog() == this);
	ownerAppStage->popModalDialog(); // deletes 'this'

	if (callback)
		callback();
}

void ModalDialog_Confirm::onRejectQuestion()
{
	ConfirmCallback callback= std::move(m_rejectCallback);
	AppStage* ownerAppStage= m_ownerAppStage;

	assert(ownerAppStage->getCurrentModalDialog() == this);
	ownerAppStage->popModalDialog(); // deletes 'this'

	if (callback)
		callback();
}

void ModalDialog_Confirm::onQuestionExpired()
{
	m_ownerAppStage->popModalDialog(); // deletes 'this'
}
