// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

// Validates the per-connection receiver factory seam of SharedTextureReadAccessor, with a
// fake receiver and no GL context:
//   - a set factory builds the reader for any graphics API the descriptor names, UNKNOWN included
//   - the factory is asked only for the buffers the descriptor names, by their sender names
//   - a factory that gives no receiver fails initialize, with no Spout fallback
//   - dispose lets go of a factory-built reader's receivers
bool run_shared_texture_receiver_factory_tests();
