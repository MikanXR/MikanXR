// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#if defined _WIN32 || defined __CYGWIN__
#ifdef MIKAN_WINDOW_EXPORTS
#define MIKAN_WINDOW_CLASS __declspec(dllexport)
#define MIKAN_WINDOW_FUNC(rtype) __declspec(dllexport) rtype
#else
#define MIKAN_WINDOW_CLASS __declspec(dllimport)
#define MIKAN_WINDOW_FUNC(rtype) __declspec(dllimport) rtype
#endif
#else // Not Windows
#define MIKAN_WINDOW_CLASS __attribute__((visibility("default")))
#define MIKAN_WINDOW_FUNC(rtype) __attribute__((visibility("default"))) rtype
#endif
