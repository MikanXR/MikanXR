// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "MkRendererExport.h"

// The profiler's OpenGL zones, timed on the GPU by timer queries. Empty
// without MIKAN_TRACY.
//
//   MIKAN_PROFILE_GPU_CONTEXT()     once, on the thread that owns the GL context, while it is current
//   MIKAN_PROFILE_GPU_SCOPE("name") a GPU zone to the end of the scope
//   MIKAN_PROFILE_GPU_COLLECT()     once a frame after the buffer swap, reads the finished queries back
//
// The timer queries belong to the one GL context MIKAN_PROFILE_GPU_CONTEXT ran
// under, the owner. A zone or a collect reached while any other context is
// current, or in a run that never made the owner, does nothing. A process
// that has not started the profiler makes no owner.

namespace MkGpuProfiler
{
// Hands back the native GL context current on the calling thread, or null
using CurrentContextQuery= void* (*)();

// Supplied by the window layer, which is what knows how contexts are made
MIKAN_RENDERER_FUNC(void) setCurrentContextQuery(CurrentContextQuery query);
// Records the context that is current as the owner of the profiler's GPU zones
MIKAN_RENDERER_FUNC(void) bindOwnerContext();
MIKAN_RENDERER_FUNC(bool) isOwnerContextCurrent();
}; // namespace MkGpuProfiler

#ifdef MIKAN_TRACY

#include "MkGL.h"

#include "tracy/Tracy.hpp"
#include "tracy/TracyOpenGL.hpp"

#define MIKAN_PROFILE_GPU_CONTEXT()                                                                                    \
	do                                                                                                                 \
	{                                                                                                                  \
		if (TracyIsStarted)                                                                                            \
		{                                                                                                              \
			TracyGpuContext;                                                                                           \
			MkGpuProfiler::bindOwnerContext();                                                                         \
		}                                                                                                              \
	} while (false)
#define MIKAN_PROFILE_GPU_SCOPE(name)                                                                                  \
	TracyGpuNamedZone(TracyConcat(mikanProfileGpuZone, TracyLine), name, MkGpuProfiler::isOwnerContextCurrent())
#define MIKAN_PROFILE_GPU_COLLECT()                                                                                    \
	do                                                                                                                 \
	{                                                                                                                  \
		if (MkGpuProfiler::isOwnerContextCurrent())                                                                    \
		{                                                                                                              \
			TracyGpuCollect;                                                                                           \
		}                                                                                                              \
	} while (false)

#else

#define MIKAN_PROFILE_GPU_CONTEXT()
#define MIKAN_PROFILE_GPU_SCOPE(name)
#define MIKAN_PROFILE_GPU_COLLECT()

#endif
