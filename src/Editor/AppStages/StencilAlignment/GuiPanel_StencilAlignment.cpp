// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "StencilAlignment/GuiPanel_StencilAlignment.h"
#include "LocText.h"
#include "StencilAligner.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>

static const ImVec4 k_stencilAlignmentWarnColor(1.f, 0.7f, 0.f, 1.f);

void GuiPanel_StencilAlignment::onGui()
{
	switch (m_menuState)
	{
	case eStencilAlignmentMenuState::pendingVideoStart:
	case eStencilAlignmentMenuState::failedVideoStartStreamRequest:
	{
		ImGui::TextWrapped("%s", m_menuState == eStencilAlignmentMenuState::pendingVideoStart
									 ? locText("stencilAlignment.startingVideoStream")
									 : locText("stencilAlignment.failedVideoStart"));
		ImGui::Spacing();
		if (ImGui::Button(locLabel("common.cancel")) && OnCancelEvent)
		{
			OnCancelEvent();
		}
	}
	break;

	case eStencilAlignmentMenuState::verifyInitialCameraSetup:
	{
		ImGui::TextWrapped("%s", locText("stencilAlignment.verifyInitialCameraSetup"));
		if (m_bCaptureFailed)
		{
			ImGui::PushStyleColor(ImGuiCol_Text, k_stencilAlignmentWarnColor);
			ImGui::TextWrapped("%s", locText("stencilAlignment.captureFailed"));
			ImGui::PopStyleColor();
		}
		ImGui::Spacing();
		if (ImGui::Button(locLabel("common.ok")) && OnBeginEvent)
		{
			OnBeginEvent();
		}
		ImGui::SameLine();
		if (ImGui::Button(locLabel("common.cancel")) && OnCancelEvent)
		{
			OnCancelEvent();
		}
	}
	break;

	case eStencilAlignmentMenuState::capturePixel:
	case eStencilAlignmentMenuState::captureVertex:
	case eStencilAlignmentMenuState::traceOutline:
	case eStencilAlignmentMenuState::review:
	{
		drawCaptureStep();
		ImGui::Separator();
		drawPointList();
		ImGui::Separator();
		drawResult();
	}
	break;

	default:
		break;
	}
}

void GuiPanel_StencilAlignment::drawCaptureStep()
{
	eStencilAlignmentMenuState newState= m_menuState;

	switch (m_menuState)
	{
	case eStencilAlignmentMenuState::capturePixel:
	{
		ImGui::TextWrapped("%s", locText("stencilAlignment.capturePixel"));
		ImGui::Spacing();
		if (ImGui::Button(locLabel("stencilAlignment.done")))
		{
			newState= eStencilAlignmentMenuState::review;
		}
	}
	break;

	case eStencilAlignmentMenuState::captureVertex:
	{
		ImGui::TextWrapped("%s", locText("stencilAlignment.captureVertex"));
		ImGui::Spacing();
		if (ImGui::Button(locLabel("stencilAlignment.retakePixel")))
		{
			newState= eStencilAlignmentMenuState::capturePixel;
		}
	}
	break;

	case eStencilAlignmentMenuState::traceOutline:
	{
		ImGui::TextWrapped("%s", locText("stencilAlignment.traceOutline"));
		ImGui::Spacing();
		if (ImGui::Button(locLabel("stencilAlignment.newLine")))
		{
			m_stencilAligner->finishOutlineLine();
		}
		ImGui::SameLine();
		if (ImGui::Button(locLabel("stencilAlignment.undoPoint")))
		{
			m_stencilAligner->undoOutlinePoint();
		}
		ImGui::SameLine();
		if (ImGui::Button(locLabel("stencilAlignment.clearLines")))
		{
			m_stencilAligner->clearOutline();
		}
		ImGui::SameLine();
		if (ImGui::Button(locLabel("stencilAlignment.done")))
		{
			newState= eStencilAlignmentMenuState::review;
		}
	}
	break;

	default:
	{
		ImGui::TextWrapped("%s", locText("stencilAlignment.review"));
		ImGui::Spacing();
		if (ImGui::Button(locLabel("stencilAlignment.addPoints")))
		{
			newState= eStencilAlignmentMenuState::capturePixel;
		}
		ImGui::SameLine();
		if (ImGui::Button(locLabel("stencilAlignment.traceEdges")))
		{
			newState= eStencilAlignmentMenuState::traceOutline;
		}
	}
	break;
	}

	if (newState != m_menuState && OnChangeStateEvent)
	{
		OnChangeStateEvent(newState);
	}
}

void GuiPanel_StencilAlignment::drawPointList()
{
	bool bUpright= m_stencilAligner->getUpright();
	if (ImGui::Checkbox(locLabel("stencilAlignment.keepTilt"), &bUpright))
	{
		m_stencilAligner->setUpright(bUpright);
	}
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("%s", locText("stencilAlignment.keepTiltTooltip"));
	}

	const int pairCount= m_stencilAligner->getPairCount();
	ImGui::Text(locText("stencilAlignment.pointCountFmt"), pairCount);

	// With no spare points every error is near zero, so the worst one says nothing
	const std::vector<double>& errors= m_stencilAligner->getResult().pairErrors;
	const bool bHasErrors= (int)errors.size() == pairCount && pairCount > 0;
	const int worstIndex= bHasErrors && pairCount > m_stencilAligner->getMinPairCount()
							  ? (int)(std::max_element(errors.begin(), errors.end()) - errors.begin())
							  : -1;

	int removeIndex= -1;
	for (int i= 0; i < pairCount; ++i)
	{
		ImGui::PushID(i);
		if (ImGui::SmallButton(locLabel("stencilAlignment.removePoint")))
		{
			removeIndex= i;
		}
		ImGui::SameLine();
		if (!bHasErrors)
		{
			ImGui::Text("%d", i + 1);
		}
		else if (i == worstIndex)
		{
			ImGui::TextColored(k_stencilAlignmentWarnColor, locText("stencilAlignment.pointErrorFmt"), i + 1,
							   errors[i]);
		}
		else
		{
			ImGui::Text(locText("stencilAlignment.pointErrorFmt"), i + 1, errors[i]);
		}
		ImGui::PopID();
	}

	if (removeIndex != -1)
	{
		m_stencilAligner->removePair(removeIndex);
	}
}

void GuiPanel_StencilAlignment::drawResult()
{
	const StencilPoseResult& result= m_stencilAligner->getResult();
	const bool bFromOutline= m_stencilAligner->getLastSolve() == StencilAligner::ePoseSource::outline;

	switch (result.status)
	{
	case eStencilPoseStatus::solved:
	{
		if (m_stencilAligner->getPairCount() > 0)
		{
			ImGui::TextWrapped(locText("stencilAlignment.meanPointErrorFmt"), result.meanPairError);
		}
		if (bFromOutline)
		{
			ImGui::TextWrapped(locText("stencilAlignment.meanOutlineErrorFmt"), result.meanOutlineError);
		}
		ImGui::TextWrapped(locText("stencilAlignment.sensitivityFmt"), result.metersPerPixelError * 1000.0);
	}
	break;
	case eStencilPoseStatus::undetermined:
	case eStencilPoseStatus::noFit:
	{
		const bool bUndetermined= result.status == eStencilPoseStatus::undetermined;
		ImGui::PushStyleColor(ImGuiCol_Text, k_stencilAlignmentWarnColor);
		if (bFromOutline)
		{
			ImGui::TextWrapped("%s", bUndetermined ? locText("stencilAlignment.outlineUndetermined")
												   : locText("stencilAlignment.outlineNoFit"));
		}
		else
		{
			ImGui::TextWrapped("%s", bUndetermined ? locText("stencilAlignment.pointsUndetermined")
												   : locText("stencilAlignment.pointsNoFit"));
		}
		ImGui::PopStyleColor();
	}
	break;
	default:
	{
		ImGui::TextWrapped(locText("stencilAlignment.pointsNeededFmt"), m_stencilAligner->getMinPairCount());
	}
	break;
	}
	ImGui::Spacing();

	ImGui::BeginDisabled(!m_stencilAligner->hasOutline());
	if (ImGui::Button(locLabel("stencilAlignment.refine")))
	{
		m_stencilAligner->refineWithOutline();
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::BeginDisabled(m_stencilAligner->getPoseSource() == StencilAligner::ePoseSource::original);
	const bool bApply= ImGui::Button(locLabel("stencilAlignment.apply"));
	ImGui::EndDisabled();
	ImGui::SameLine();
	const bool bRestart= ImGui::Button(locLabel("stencilAlignment.restart"));
	ImGui::SameLine();
	const bool bCancel= ImGui::Button(locLabel("common.cancel"));

	if (bApply && OnApplyEvent)
	{
		OnApplyEvent();
	}
	else if (bRestart && OnRestartEvent)
	{
		OnRestartEvent();
	}
	else if (bCancel && OnCancelEvent)
	{
		OnCancelEvent();
	}
}
