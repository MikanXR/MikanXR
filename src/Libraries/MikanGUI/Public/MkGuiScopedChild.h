// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "MkGuiExport.h"
#include "imgui.h"

class MIKAN_GUI_CLASS MkGuiScopedChild
{
public:
	MkGuiScopedChild(const char* str_id, const ImVec2& size= ImVec2(0, 0), ImGuiChildFlags childFlags= 0,
					 ImGuiWindowFlags flags= 0);
	MkGuiScopedChild(unsigned int id, const ImVec2& size= ImVec2(0, 0), ImGuiChildFlags childFlags= 0,
					 ImGuiWindowFlags flags= 0);
	~MkGuiScopedChild();

	MkGuiScopedChild(const MkGuiScopedChild&)= delete;
	MkGuiScopedChild& operator=(const MkGuiScopedChild&)= delete;

	bool isVisible() const { return m_visible; }

private:
	bool m_visible= false;
};
