// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

// Validates which client frame a client's texture ring serves and how a publish names it:
//   - a frame index stamped on a slot serves that slot's client frame index
//   - a frame index the ring lacks serves the newest slot's, and the lookup counts no miss
//   - a free-running ring, every slot stamped -1, serves the newest slot's client frame index
//   - a ring with nothing written serves none
//   - a publish carrying a client frame index keeps it, and one without it, as an older client
//     sends, or with one below 0, takes its frame index
bool run_client_texture_frame_queue_tests();
