#pragma once

#include "ThreadUtils.h"

// The instrumented profiler's macros. Application code uses these and never
// the profiler's own, so a build without MIKAN_TRACY includes none of its
// headers and every macro here is empty, the thread name aside.
//
//   MIKAN_PROFILE_STARTUP()                starts the profiler, once, from the program's entry point
//   MIKAN_PROFILE_SHUTDOWN()               stops it, once the program's own threads have finished
//   MIKAN_PROFILE_FUNCTION()               a zone named for the function, to the end of the scope
//   MIKAN_PROFILE_SCOPE("name")            a named zone, to the end of the scope
//   MIKAN_PROFILE_SCOPE_TEXT("name", t, n) the same, carrying n characters of text t (a file name)
//   MIKAN_PROFILE_FRAME()                  the end of a frame of the main loop
//   MIKAN_PROFILE_FRAME_NAMED("name")      the end of a frame of another loop
//   MIKAN_PROFILE_PLOT("name", value)      one sample of a plotted number
//   MIKAN_PROFILE_THREAD("name")           names the calling thread, for the debugger too
//   MIKAN_PROFILE_IS_CONNECTED()           true while a profiler viewer is connected
//
// Names are string literals: the profiler keeps the pointer. Several zones
// may share a scope. In a process that never started the profiler, or after
// it stopped, every macro records nothing.

#ifdef MIKAN_TRACY

#include "tracy/Tracy.hpp"

#define MIKAN_PROFILE_STARTUP() tracy::StartupProfiler()
#define MIKAN_PROFILE_SHUTDOWN() tracy::ShutdownProfiler()
#define MIKAN_PROFILE_ZONE_VAR TracyConcat(mikanProfileZone, TracyLine)
#define MIKAN_PROFILE_FUNCTION() ZoneNamed(MIKAN_PROFILE_ZONE_VAR, TracyIsStarted)
#define MIKAN_PROFILE_SCOPE(name) ZoneNamedN(MIKAN_PROFILE_ZONE_VAR, name, TracyIsStarted)
#define MIKAN_PROFILE_SCOPE_TEXT(name, text, length)                                                                   \
	ZoneNamedN(MIKAN_PROFILE_ZONE_VAR, name, TracyIsStarted);                                                          \
	MIKAN_PROFILE_ZONE_VAR.Text(text, length)
#define MIKAN_PROFILE_FRAME()                                                                                          \
	do                                                                                                                 \
	{                                                                                                                  \
		if (TracyIsStarted)                                                                                            \
		{                                                                                                              \
			FrameMark;                                                                                                 \
		}                                                                                                              \
	} while (false)
#define MIKAN_PROFILE_FRAME_NAMED(name)                                                                                \
	do                                                                                                                 \
	{                                                                                                                  \
		if (TracyIsStarted)                                                                                            \
		{                                                                                                              \
			FrameMarkNamed(name);                                                                                      \
		}                                                                                                              \
	} while (false)
#define MIKAN_PROFILE_PLOT(name, value)                                                                                \
	do                                                                                                                 \
	{                                                                                                                  \
		if (TracyIsStarted)                                                                                            \
		{                                                                                                              \
			TracyPlot(name, value);                                                                                    \
		}                                                                                                              \
	} while (false)
#define MIKAN_PROFILE_THREAD(name)                                                                                     \
	do                                                                                                                 \
	{                                                                                                                  \
		ThreadUtils::setCurrentThreadName(name);                                                                       \
		if (TracyIsStarted)                                                                                            \
		{                                                                                                              \
			tracy::SetThreadName(name);                                                                                \
		}                                                                                                              \
	} while (false)
#define MIKAN_PROFILE_IS_CONNECTED() (TracyIsStarted && TracyIsConnected)

#else

#define MIKAN_PROFILE_STARTUP()
#define MIKAN_PROFILE_SHUTDOWN()
#define MIKAN_PROFILE_FUNCTION()
#define MIKAN_PROFILE_SCOPE(name)
#define MIKAN_PROFILE_SCOPE_TEXT(name, text, length)
#define MIKAN_PROFILE_FRAME()
#define MIKAN_PROFILE_FRAME_NAMED(name)
#define MIKAN_PROFILE_PLOT(name, value)
#define MIKAN_PROFILE_THREAD(name) ThreadUtils::setCurrentThreadName(name)
#define MIKAN_PROFILE_IS_CONNECTED() false

#endif
