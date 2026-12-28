// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "MikanProfilerGpu.h"

namespace MkGpuProfiler
{
static CurrentContextQuery s_currentContextQuery= nullptr;
static void* s_ownerContext= nullptr;

void setCurrentContextQuery(CurrentContextQuery query)
{
	s_currentContextQuery= query;
	if (query == nullptr)
	{
		s_ownerContext= nullptr;
	}
}

void bindOwnerContext() { s_ownerContext= s_currentContextQuery != nullptr ? s_currentContextQuery() : nullptr; }

bool isOwnerContextCurrent()
{
	// A context is current on one thread at a time, so this also holds the zone to the owner's thread
	return s_ownerContext != nullptr && s_currentContextQuery() == s_ownerContext;
}
}; // namespace MkGpuProfiler
