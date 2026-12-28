// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

// Validates the avatar track a client uploads beside a recorded take:
//   - the sidecar paths beside a capture, the client name sanitizer, and the scan for
//     every client's track beside a capture
//   - the reader against a file written byte by byte, with two avatars of different
//     layouts, and its refusal of each structural error
//   - a round trip through the client SDK's writer, reached through its C API
bool run_avatar_track_tests();
