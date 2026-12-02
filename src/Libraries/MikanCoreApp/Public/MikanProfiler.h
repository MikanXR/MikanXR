#pragma once

// The profiler zone the shared capture backends open around each camera sample.
// The plugins that compile them link no profiler, so the zone compiles to nothing.
#define MIKAN_PROFILE_SCOPE(name)
