// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

//-- includes -----
#include "Shared/ModalDialog.h"

#include <string>
#include <functional>

class AppStage;

//-- definitions -----

class ModalDialog_Confirm : public ModalDialog
{
public:
	ModalDialog_Confirm(AppStage* ownerAppStage);
	virtual ~ModalDialog_Confirm()= default;

	using ConfirmCallback= std::function<void()>;
	// Answers whether the question still stands
	using StillOpenCallback= std::function<bool()>;
	// A question that can stop mattering before it is answered gives isStillOpen. The dialog
	// asks it each frame and, once it answers false, closes without calling either callback.
	static bool confirmQuestion(AppStage* appStage, const std::string& title, const std::string& question,
								ConfirmCallback acceptCallback= {}, ConfirmCallback rejectCallback= {},
								StillOpenCallback isStillOpen= {});

	virtual void onGui() override;

protected:
	ConfirmCallback m_acceptCallback;
	ConfirmCallback m_rejectCallback;
	StillOpenCallback m_isStillOpen;

	std::string m_title;
	std::string m_question;

	bool init(const std::string& title, const std::string& question, ConfirmCallback acceptCallback,
			  ConfirmCallback rejectCallback, StillOpenCallback isStillOpen);
	void onAcceptQuestion();
	void onRejectQuestion();
	void onQuestionExpired();
};
