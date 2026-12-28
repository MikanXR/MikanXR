// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "MkGuiScopedGroup.h"

#include "imgui.h"

MkGuiScopedGroup::MkGuiScopedGroup() { ImGui::BeginGroup(); }

MkGuiScopedGroup::~MkGuiScopedGroup() { ImGui::EndGroup(); }
