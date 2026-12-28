// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

// Validates the client frame timing log (ClientFrameTimingLog):
//   - no row is kept while it is not recording
//   - event, publish and picture rows are kept in the order they were recorded, with their
//     connection, camera id and index, and times that never go backwards
//   - stopping writes a CSV whose header and rows parse back to what was recorded, and a stop
//     with no recording is refused
//   - a recording stops on its own at its row bound and keeps the rows it holds
bool run_client_frame_timing_log_tests();
