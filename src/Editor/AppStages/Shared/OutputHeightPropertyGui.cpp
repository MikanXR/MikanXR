// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "Shared/OutputHeightPropertyGui.h"
#include "LocText.h"
#include "MkGuiDrawUtils.h"

#include <algorithm>
#include <iterator>
#include <vector>

namespace OutputHeightPropertyGui
{
// 0 keeps the source size
static constexpr int k_presetHeights[]= {0, 720, 1080, 1440, 2160};

bool drawOutputHeightProperty(MkGuiStyleConstPtr style, const std::string& fieldName, const char* labelKey,
							  int& inOutHeight)
{
	std::vector<int> heights(std::begin(k_presetHeights), std::end(k_presetHeights));
	std::vector<std::string> entries;
	for (int height : heights)
	{
		entries.push_back(height == 0 ? std::string(locText("componentPanel.outputHeightSource"))
									  : locFormat("componentPanel.outputHeightPresetFmt", height));
	}

	auto currentIt= std::find(heights.begin(), heights.end(), inOutHeight);
	int selectedIndex= static_cast<int>(currentIt - heights.begin());
	if (currentIt == heights.end())
	{
		heights.push_back(inOutHeight);
		entries.push_back(locFormat("componentPanel.outputHeightCustomFmt", inOutHeight));
	}

	if (!MkGui::drawEnumComboBoxProperty(style, fieldName, locText(labelKey), entries, selectedIndex))
		return false;

	if (selectedIndex < 0 || selectedIndex >= static_cast<int>(heights.size()) || heights[selectedIndex] == inOutHeight)
		return false;

	inOutHeight= heights[selectedIndex];
	return true;
}
} // namespace OutputHeightPropertyGui
