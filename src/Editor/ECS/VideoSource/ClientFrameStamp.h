// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include <cstdint>
#include <string>
#include <vector>

// Which picture of one client a composite took: the client's id and the client frame
// index of the publish its slot holds, -1 when the client had no picture yet
struct ClientFrameStamp
{
	std::string clientId;
	int64_t clientFrameIndex= -1;
};

using ClientFrameStampList= std::vector<ClientFrameStamp>;
