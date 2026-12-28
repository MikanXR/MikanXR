// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#include "AppStage.h"
#include "ModalDialog.h"

ModalDialog::ModalDialog(class AppStage* ownerAppStage)
	: m_ownerAppStage(ownerAppStage)
{
}

ModalDialog::~ModalDialog() {}
