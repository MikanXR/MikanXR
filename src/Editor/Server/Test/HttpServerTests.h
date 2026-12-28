// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

// Validates the HTTP message server's two route kinds over a real loopback socket:
//   - a background route answers on the connection thread, hops to the pumping
//     thread with runOnMainThread, and returns a binary body byte for byte
//   - a main-thread route still answers through the request queue
//   - dispose() releases a handler parked in runOnMainThread promptly, and the
//     hop reports failure
//   - prefix routes match longest first after exact paths, headers pass in both
//     directions, and an OPTIONS preflight answers with the CORS headers
//   - the recording upload routes refuse each bad request with its own status, place
//     an avatar track in its shot's folder, replacing one already there, and keep a
//     model already in the recording's shared folder, wherever the registry puts them
//   - one SDK upload posts every closed shot of a recording, and a failed shot stays
//     for the next upload to retry
//   - the recording registry finds shots and shared folders, and the recording and
//     scene events carry their fields
// Skips with a note when no port in its small fixed range can be bound.
bool run_http_server_tests();
