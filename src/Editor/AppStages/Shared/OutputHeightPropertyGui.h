// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "IMkGuiStyle.h"

#include <string>

namespace OutputHeightPropertyGui
{
// The row of an output's picture height: a combo of the source size and the common
// heights. A stored height that is none of them, which a client, a script or a project file
// can set, is listed as its own entry while it is the current one.
//
// Returns true when the user picked another height, which is written to inOutHeight.
bool drawOutputHeightProperty(MkGuiStyleConstPtr style, const std::string& fieldName, const char* labelKey,
							  int& inOutHeight);
} // namespace OutputHeightPropertyGui
