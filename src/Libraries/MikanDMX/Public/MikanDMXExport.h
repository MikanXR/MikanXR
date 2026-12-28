// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#ifndef MIKAN_DMX_CLASS
#if defined(MIKAN_DMX_EXPORTS)
#if defined _WIN32 || defined __CYGWIN__
#define MIKAN_DMX_FUNC(rval) __declspec(dllexport) rval
#define MIKAN_DMX_CLASS __declspec(dllexport)
#else // Not Windows
#if __GNUC__ >= 4
#define MIKAN_DMX_FUNC(rval) __attribute__((visibility("default"))) rval
#define MIKAN_DMX_CLASS __attribute__((visibility("default")))
#else
#define MIKAN_DMX_FUNC(rval) rval
#define MIKAN_DMX_CLASS
#endif
#endif // defined _WIN32 || defined __CYGWIN__
#else
#define MIKAN_DMX_FUNC(rval) rval
#define MIKAN_DMX_CLASS
#endif // MIKAN_DMX_EXPORTS
#endif //! defined(MIKAN_DMX_CLASS)
